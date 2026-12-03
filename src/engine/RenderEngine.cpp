#include "RenderEngine.h"
#include "Blend.h"
#include "EffectUtils.h"
#include "../core/Image.h"
#include <chrono>
#include <cstdio>

namespace cf {

bool RenderEngine::render(Image& io, const Chain& chain, const RenderContext& ctx, RenderStats* stats) {
    auto t0 = std::chrono::high_resolution_clock::now();
    RenderStats local;
    local.width = io.width;
    local.height = io.height;
    local.format = io.format;
    local.usedGpu = false;

    if (io.empty()) {
        if (stats) *stats = local;
        return true;
    }
    if (chain.bypass || chain.effects.empty()) {
        if (stats) *stats = local;
        return true;
    }

    Image original;
    const PixelFormat outputFormat = io.format;
    try {
        // Preserve the host input for error recovery and retain HDR/negative
        // intermediate values until the complete effect chain has finished.
        original = io;
        if (io.format != PixelFormat::F32) io = io.toFormat(PixelFormat::F32);
        // Color operations work on straight alpha; optical effects re-premultiply
        // internally where needed.
        io.unpremultiply();
        Image originalStraight = io;

        for (const auto& inst : chain.effects) {
            if (!inst.enabled) continue;
            const EffectDefinition* def = registry_.find(inst.defId);
            if (!def || !def->apply) continue;

            const bool masked = !inst.mask.identity();
            const float mixAmount = saturate(inst.mix);
            const bool fullBlend = mixAmount >= 0.9999f && !masked &&
                                   inst.blend == BlendMode::Normal;
            if (fullBlend) {
                // No copy: the effect can work on the chain buffer directly.
                def->apply(io, inst.params, ctx);
                local.effectsRendered++;
                continue;
            }

            Image work = io;
            def->apply(work, inst.params, ctx);
            local.effectsRendered++;

            const float invW = io.width > 0 ? 1.0f / float(io.width) : 0.0f;
            const float invH = io.height > 0 ? 1.0f / float(io.height) : 0.0f;
            const float aspect = io.height > 0 ? float(io.width) / float(io.height) : 1.0f;

            for (int y = 0; y < io.height; ++y) {
                for (int x = 0; x < io.width; ++x) {
                    Vec4 base = io.get(x, y);
                    Vec4 layer = work.get(x, y);
                    float cov = 1.0f;
                    if (masked) {
                        float u = (x + 0.5f) * invW;
                        float v = (y + 0.5f) * invH;
                        cov = evaluateMask(inst.mask, u, v, base.luminance(), aspect, ctx.pixelAspect);
                    }
                    cov *= mixAmount;
                    io.set(x, y, blendPixel(base, layer, inst.blend, cov));
                }
            }
        }

        if (chain.globalMix < 0.9999f) {
            float g = saturate(chain.globalMix);
            io.forEach([&](Vec4& c, int x, int y) {
                c = mix(originalStraight.get(x, y), c, g);
            });
        }

        io.premultiply();
        io.forEach([](Vec4& c, int, int) { c = safeColor(c); });
        if (outputFormat != PixelFormat::F32) io = io.toFormat(outputFormat);
    } catch (...) {
        io = original;
        local.fellBackToCpu = true;
        if (stats) {
            local.elapsedMs = std::chrono::duration<double, std::milli>(
                std::chrono::high_resolution_clock::now() - t0).count();
            *stats = local;
        }
        return false;
    }

    local.elapsedMs = std::chrono::duration<double, std::milli>(
        std::chrono::high_resolution_clock::now() - t0).count();
    if (stats) *stats = local;
    return true;
}

bool RenderEngine::preview(const Image& input, Image& output, const Chain& chain,
                           const RenderContext& ctx, RenderStats* stats) {
    output = input.toFormat(PixelFormat::F32);
    return render(output, chain, ctx, stats);
}

} // namespace cf
