// ChromaForge - render engine
#pragma once

#include "Effect.h"
#include "Registry.h"

namespace cf {

class RenderEngine {
public:
    explicit RenderEngine(const EffectRegistry& registry) : registry_(registry) {}

    // Renders the chain into `io` in place. Never throws to the caller.
    bool render(Image& io, const Chain& chain, const RenderContext& ctx, RenderStats* stats = nullptr);

    // Convenience for the editor: input may be any format, output is F32.
    bool preview(const Image& input, Image& output, const Chain& chain, const RenderContext& ctx,
                 RenderStats* stats = nullptr);

    const EffectRegistry& registry() const { return registry_; }

private:
    const EffectRegistry& registry_;
};

} // namespace cf
