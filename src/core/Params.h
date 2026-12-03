// ChromaForge - parameter model
#pragma once

#include "CFMath.h"
#include <map>
#include <string>
#include <vector>

namespace cf {

enum class ParamType {
    Float,
    Int,
    Bool,
    Choice,
    Color,
    ColorWheel,
    Point,
    Curve,
    Gradient,
    Text,
    Seed,
    Info
};

struct CurvePoint {
    float x = 0.0f;
    float y = 0.0f;
    CurvePoint() = default;
    CurvePoint(float x_, float y_) : x(x_), y(y_) {}
};

struct GradientStop {
    float position = 0.0f;
    Vec4 color{0, 0, 0, 1};
    GradientStop() = default;
    GradientStop(float p, const Vec4& c) : position(p), color(c) {}
};

struct ParamDef {
    std::string id;
    std::string label;
    std::string group;
    std::string tooltip;
    ParamType type = ParamType::Float;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float defValue = 0.0f;
    float step = 0.001f;
    bool logarithmic = false;
    int defInt = 0;
    bool defBool = false;
    Vec4 defColor{1, 1, 1, 1};
    Vec2 defPoint{0.5f, 0.5f};
    std::vector<std::string> choices;
    std::vector<CurvePoint> defCurve;
    std::vector<GradientStop> defGradient;
    std::string defText;
    bool advanced = false;
    // Optional colour chip next to a slider label, so sliders that belong to a
    // colour (channel, hue band, white balance) can be identified at a glance.
    bool hasSwatch = false;
    Vec4 swatchColor{1, 1, 1, 1};

    ParamDef() = default;
    static ParamDef floatParam(std::string id, std::string label, float mn, float mx, float def,
                               std::string group = {}, std::string tooltip = {}, float step = 0.001f) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Float;
        p.minValue = mn; p.maxValue = mx; p.defValue = def; p.step = step;
        p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef intParam(std::string id, std::string label, int mn, int mx, int def,
                             std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Int;
        p.minValue = float(mn); p.maxValue = float(mx); p.defInt = def;
        p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef boolParam(std::string id, std::string label, bool def,
                              std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Bool;
        p.defBool = def; p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef choice(std::string id, std::string label, std::vector<std::string> items, int def,
                           std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Choice;
        p.choices = std::move(items); p.defInt = def;
        p.minValue = 0.0f;
        p.maxValue = float(p.choices.empty() ? 0 : p.choices.size() - 1);
        p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef color(std::string id, std::string label, Vec4 def,
                          std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Color;
        p.defColor = def; p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef wheel(std::string id, std::string label, Vec4 def,
                          std::string group = {}, std::string tooltip = {}) {
        ParamDef p = color(std::move(id), std::move(label), def, std::move(group), std::move(tooltip));
        p.type = ParamType::ColorWheel;
        return p;
    }
    static ParamDef point(std::string id, std::string label, Vec2 def,
                          std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Point;
        p.defPoint = def; p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef curve(std::string id, std::string label, std::vector<CurvePoint> def,
                          std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Curve;
        p.defCurve = std::move(def); p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef gradient(std::string id, std::string label, std::vector<GradientStop> def,
                             std::string group = {}, std::string tooltip = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.type = ParamType::Gradient;
        p.defGradient = std::move(def); p.group = std::move(group); p.tooltip = std::move(tooltip);
        return p;
    }
    static ParamDef text(std::string id, std::string label, std::string def = {}, std::string group = {}) {
        ParamDef p; p.id=std::move(id); p.label=std::move(label); p.type=ParamType::Text;
        p.defText=std::move(def); p.group=std::move(group); return p;
    }
    static ParamDef seed(std::string id, std::string label, int def,
                         std::string group = {}, std::string tooltip = {}) {
        ParamDef p = intParam(std::move(id), std::move(label), 0, 99999, def, std::move(group), std::move(tooltip));
        p.type = ParamType::Seed;
        return p;
    }
    // Marks a slider as belonging to a colour and gives it a label chip.
    static ParamDef tinted(ParamDef p, Vec4 chip) {
        p.hasSwatch = true;
        p.swatchColor = chip;
        return p;
    }
    static ParamDef info(std::string id, std::string label, std::string group = {}) {
        ParamDef p;
        p.id = std::move(id); p.label = std::move(label); p.group = std::move(group);
        p.type = ParamType::Info;
        return p;
    }
};

struct ParamValue {
    float f = 0.0f;
    int i = 0;
    bool b = false;
    Vec4 color{1, 1, 1, 1};
    Vec2 point{0.5f, 0.5f};
    std::vector<CurvePoint> curve;
    std::vector<GradientStop> gradient;
    std::string text;

    static ParamValue fromDef(const ParamDef& d) {
        ParamValue v;
        v.f = d.defValue;
        v.i = d.defInt;
        v.b = d.defBool;
        v.color = d.defColor;
        v.point = d.defPoint;
        v.curve = d.defCurve;
        v.gradient = d.defGradient;
        v.text = d.defText;
        return v;
    }
};

class ParamSet {
public:
    void reset(const std::vector<ParamDef>& defs) {
        values_.clear();
        for (const auto& d : defs) values_[d.id] = ParamValue::fromDef(d);
    }

    bool has(const std::string& id) const { return values_.find(id) != values_.end(); }
    ParamValue& operator[](const std::string& id) { return values_[id]; }
    const ParamValue& at(const std::string& id) const {
        static ParamValue empty;
        auto it = values_.find(id);
        return it == values_.end() ? empty : it->second;
    }

    float f(const std::string& id, float fallback = 0.0f) const {
        auto it = values_.find(id);
        return it == values_.end() ? fallback : it->second.f;
    }
    int i(const std::string& id, int fallback = 0) const {
        auto it = values_.find(id);
        return it == values_.end() ? fallback : it->second.i;
    }
    bool b(const std::string& id, bool fallback = false) const {
        auto it = values_.find(id);
        return it == values_.end() ? fallback : it->second.b;
    }
    Vec4 color(const std::string& id, Vec4 fallback = {1, 1, 1, 1}) const {
        auto it = values_.find(id);
        return it == values_.end() ? fallback : it->second.color;
    }
    Vec2 point(const std::string& id, Vec2 fallback = {0.5f, 0.5f}) const {
        auto it = values_.find(id);
        return it == values_.end() ? fallback : it->second.point;
    }
    const std::vector<CurvePoint>& curve(const std::string& id) const {
        static std::vector<CurvePoint> empty;
        auto it = values_.find(id);
        return it == values_.end() ? empty : it->second.curve;
    }
    const std::vector<GradientStop>& gradient(const std::string& id) const {
        static std::vector<GradientStop> empty;
        auto it = values_.find(id);
        return it == values_.end() ? empty : it->second.gradient;
    }

    std::map<std::string, ParamValue>& values() { return values_; }
    const std::map<std::string, ParamValue>& values() const { return values_; }

private:
    std::map<std::string, ParamValue> values_;
};

} // namespace cf
