#include "Serialization.h"
#include <algorithm>
#include <cmath>

namespace cf {

static Json vec4Json(const Vec4& c) {
    Json a = Json::makeArray();
    a.push(Json::number(c.r)); a.push(Json::number(c.g)); a.push(Json::number(c.b)); a.push(Json::number(c.a));
    return a;
}
static Vec4 readVec4(const Json& j, Vec4 fallback) {
    if (!j.isArray() || j.size() < 3) return fallback;
    Vec4 c;
    c.r = nanGuard(float(j.at(0).asNumber(fallback.r)));
    c.g = nanGuard(float(j.at(1).asNumber(fallback.g)));
    c.b = nanGuard(float(j.at(2).asNumber(fallback.b)));
    c.a = j.size() > 3 ? nanGuard(float(j.at(3).asNumber(fallback.a))) : fallback.a;
    return c;
}
static Json vec2Json(const Vec2& p) {
    Json a = Json::makeArray();
    a.push(Json::number(p.x)); a.push(Json::number(p.y));
    return a;
}
static Vec2 readVec2(const Json& j, Vec2 fallback) {
    if (!j.isArray() || j.size() < 2) return fallback;
    return {nanGuard(float(j.at(0).asNumber(fallback.x))), nanGuard(float(j.at(1).asNumber(fallback.y)))};
}
static float readFloat(const Json& j, float fallback, float lo, float hi) {
    float v = float(j.asNumber(fallback));
    if (!std::isfinite(v)) v = fallback;
    return clampf(v, lo, hi);
}
static int readInt(const Json& j, int fallback, int lo, int hi) {
    int v = j.asInt(fallback);
    return std::max(lo, std::min(hi, v));
}

static Json serializeMask(const MaskSettings& m) {
    Json j = Json::makeObject();
    j.set("enabled", Json::boolean(m.enabled));
    j.set("lumaLow", Json::number(m.lumaLow));
    j.set("lumaHigh", Json::number(m.lumaHigh));
    j.set("lumaFeather", Json::number(m.lumaFeather));
    j.set("invert", Json::boolean(m.invert));
    j.set("radialEnabled", Json::boolean(m.radialEnabled));
    j.set("radialCenter", vec2Json(m.radialCenter));
    j.set("radialRadius", Json::number(m.radialRadius));
    j.set("radialFeather", Json::number(m.radialFeather));
    j.set("radialInvert", Json::boolean(m.radialInvert));
    j.set("linearEnabled", Json::boolean(m.linearEnabled));
    j.set("linearStart", vec2Json(m.linearStart));
    j.set("linearEnd", vec2Json(m.linearEnd));
    j.set("linearFeather", Json::number(m.linearFeather));
    j.set("linearInvert", Json::boolean(m.linearInvert));
    return j;
}

static MaskSettings deserializeMask(const Json& j) {
    MaskSettings m;
    m.enabled = j["enabled"].asBool(false);
    m.lumaLow = readFloat(j["lumaLow"], 0.0f, 0.0f, 2.0f);
    m.lumaHigh = readFloat(j["lumaHigh"], 1.0f, 0.0f, 2.0f);
    m.lumaFeather = readFloat(j["lumaFeather"], 0.15f, 0.0f, 1.0f);
    m.invert = j["invert"].asBool(false);
    m.radialEnabled = j["radialEnabled"].asBool(false);
    m.radialCenter = readVec2(j["radialCenter"], {0.5f, 0.5f});
    m.radialRadius = readFloat(j["radialRadius"], 0.45f, 0.001f, 3.0f);
    m.radialFeather = readFloat(j["radialFeather"], 0.25f, 0.0f, 2.0f);
    m.radialInvert = j["radialInvert"].asBool(false);
    m.linearEnabled = j["linearEnabled"].asBool(false);
    m.linearStart = readVec2(j["linearStart"], {0.5f, 0.0f});
    m.linearEnd = readVec2(j["linearEnd"], {0.5f, 1.0f});
    m.linearFeather = readFloat(j["linearFeather"], 0.25f, 0.0f, 2.0f);
    m.linearInvert = j["linearInvert"].asBool(false);
    return m;
}

static Json serializeParam(const ParamDef& def, const ParamValue& v) {
    switch (def.type) {
        case ParamType::Float: return Json::number(v.f);
        case ParamType::Int:
        case ParamType::Choice:
        case ParamType::Seed: return Json::number(v.i);
        case ParamType::Bool: return Json::boolean(v.b);
        case ParamType::Color:
        case ParamType::ColorWheel: return vec4Json(v.color);
        case ParamType::Point: return vec2Json(v.point);
        case ParamType::Curve: {
            Json a = Json::makeArray();
            for (const auto& p : v.curve) {
                Json o = Json::makeObject();
                o.set("x", Json::number(p.x));
                o.set("y", Json::number(p.y));
                a.push(o);
            }
            return a;
        }
        case ParamType::Gradient: {
            Json a = Json::makeArray();
            for (const auto& s : v.gradient) {
                Json o = Json::makeObject();
                o.set("p", Json::number(s.position));
                o.set("c", vec4Json(s.color));
                a.push(o);
            }
            return a;
        }
        case ParamType::Text: return Json::string(v.text);
        case ParamType::Info: break;
    }
    return Json();
}

static ParamValue deserializeParam(const ParamDef& def, const Json& j) {
    ParamValue v = ParamValue::fromDef(def);
    switch (def.type) {
        case ParamType::Float:
            v.f = readFloat(j, def.defValue, def.minValue, def.maxValue);
            break;
        case ParamType::Int:
        case ParamType::Seed:
            v.i = readInt(j, def.defInt, int(def.minValue), int(def.maxValue));
            break;
        case ParamType::Choice: {
            int maxIdx = std::max(0, int(def.choices.size()) - 1);
            v.i = std::max(0, std::min(maxIdx, j.asInt(def.defInt)));
            break;
        }
        case ParamType::Bool:
            v.b = j.asBool(def.defBool);
            break;
        case ParamType::Color:
        case ParamType::ColorWheel:
            v.color = readVec4(j, def.defColor);
            break;
        case ParamType::Point:
            v.point = readVec2(j, def.defPoint);
            break;
        case ParamType::Curve: {
            std::vector<CurvePoint> pts;
            if (j.isArray()) {
                for (size_t i = 0; i < j.size() && i < 64; ++i) {
                    const Json& o = j.at(i);
                    if (!o.isObject()) continue;
                    float x = clampf(float(o["x"].asNumber(0.0)), 0.0f, 1.0f);
                    float y = clampf(float(o["y"].asNumber(0.0)), -1.0f, 2.0f);
                    pts.push_back({x, y});
                }
            }
            if (pts.size() < 2) pts = def.defCurve;
            std::sort(pts.begin(), pts.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.x < b.x; });
            v.curve = std::move(pts);
            break;
        }
        case ParamType::Gradient: {
            std::vector<GradientStop> stops;
            if (j.isArray()) {
                for (size_t i = 0; i < j.size() && i < 32; ++i) {
                    const Json& o = j.at(i);
                    if (!o.isObject()) continue;
                    stops.push_back({clampf(float(o["p"].asNumber(0.0)), 0.0f, 1.0f),
                                     readVec4(o["c"], Vec4{1, 1, 1, 1})});
                }
            }
            if (stops.size() < 2) stops = def.defGradient;
            std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) {
                return a.position < b.position;
            });
            v.gradient = std::move(stops);
            break;
        }
        case ParamType::Text: v.text = j.asString(def.defText); break;
        case ParamType::Info: break;
    }
    return v;
}

std::string serializeEffect(const EffectInstance& inst, const EffectDefinition& def, int indent) {
    Json j = Json::makeObject();
    j.set("def", Json::string(inst.defId));
    j.set("defVersion", Json::number(inst.defVersion));
    j.set("instance", Json::string(inst.instanceId));
    j.set("enabled", Json::boolean(inst.enabled));
    j.set("mix", Json::number(inst.mix));
    j.set("blend", Json::number(int(inst.blend)));
    j.set("mask", serializeMask(inst.mask));

    Json params = Json::makeObject();
    for (const auto& p : def.params) {
        if (p.type == ParamType::Info) continue;
        auto it = inst.params.values().find(p.id);
        if (it == inst.params.values().end()) continue;
        params.set(p.id, serializeParam(p, it->second));
    }
    j.set("params", std::move(params));
    return j.dump(indent);
}

bool deserializeEffect(const Json& j, const EffectRegistry& registry, EffectInstance& out,
                       std::string& error) {
    if (!j.isObject()) { error = "effect is not an object"; return false; }
    std::string defId = j["def"].asString();
    const EffectDefinition* def = registry.find(defId);
    if (!def) {
        out.defId = defId;
        out.instanceId = j["instance"].asString();
        out.enabled = false;
        out.unavailableJson = j.dump(-1);
        return true;
    }

    out = registry.makeInstance(defId, j["instance"].asString());
    out.defVersion = readInt(j["defVersion"], def->version, 1, 1000000);
    out.enabled = j["enabled"].asBool(true);
    out.mix = readFloat(j["mix"], 1.0f, 0.0f, 2.0f);
    out.blend = BlendMode(readInt(j["blend"], 0, 0, int(blendModeNames().size()) - 1));
    out.mask = deserializeMask(j["mask"]);

    const Json& params = j["params"];
    if (params.isObject()) {
        for (const auto& p : def->params) {
            if (p.type == ParamType::Info) continue;
            const Json& pv = params[p.id];
            if (pv.isNull()) continue;
            out.params[p.id] = deserializeParam(p, pv);
        }
    }
    if (defId == "cf.three_strip" && out.defVersion < 3) {
        float old = float(params["strength"].asNumber(0.0));
        if (out.defVersion < 2) old *= -10.0f;
        out.params["amount"].f = clampf(old, -10.0f, 10.0f);
        out.params["strength"].f = 1.0f;
        out.defVersion = 3;
    }
    return true;
}

std::string serializeChain(const Chain& chain, const EffectRegistry& registry, int indent) {
    Json root = Json::makeObject();
    root.set("format", Json::string("ChromaForge"));
    root.set("version", Json::number(1));
    root.set("globalMix", Json::number(chain.globalMix));
    root.set("bypass", Json::boolean(chain.bypass));
    Json fx = Json::makeArray();
    for (const auto& inst : chain.effects) {
        const EffectDefinition* def = registry.find(inst.defId);
        if (!def) {
            Json saved;
            std::string err;
            if (!inst.unavailableJson.empty() && Json::parse(inst.unavailableJson, saved, err)) fx.push(std::move(saved));
            continue;
        }
        // Reuse the effect JSON builder without round-tripping through a string.
        std::string s = serializeEffect(inst, *def, -1);
        Json ej;
        std::string err;
        if (Json::parse(s, ej, err)) fx.push(std::move(ej));
    }
    root.set("effects", std::move(fx));
    return root.dump(indent);
}

bool deserializeChain(const std::string& text, const EffectRegistry& registry, Chain& out,
                      std::string& error) {
    error.clear();
    Json root;
    if (!Json::parse(text, root, error)) return false;
    if (!root.isObject()) { error = "root is not an object"; return false; }
    std::string format = root["format"].asString();
    if (format != "ChromaForge") { error = "not a ChromaForge document"; return false; }
    int version = root["version"].asInt(0);
    if (version < 1 || version > 1) { error = "unsupported format version"; return false; }

    Chain chain;
    chain.globalMix = readFloat(root["globalMix"], 1.0f, 0.0f, 1.0f);
    chain.bypass = root["bypass"].asBool(false);
    const Json& fx = root["effects"];
    if (!fx.isArray()) { error = "effects is not an array"; return false; }
    if (fx.size() > 512) { error = "too many effects"; return false; }
    for (size_t i = 0; i < fx.size(); ++i) {
        EffectInstance inst;
        std::string e;
        if (!deserializeEffect(fx.at(i), registry, inst, e)) {
            // Tolerate unknown/removed effects instead of discarding the whole look.
            continue;
        }
        chain.effects.push_back(std::move(inst));
    }
    out = std::move(chain);
    return true;
}

} // namespace cf
