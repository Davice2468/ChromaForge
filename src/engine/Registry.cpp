#include "Registry.h"
#include "Effects.h"
#include <stdexcept>

namespace cf {

void EffectRegistry::add(EffectDefinition def) {
    if (def.id.empty()) throw std::runtime_error("effect id must not be empty");
    if (index_.count(def.id)) throw std::runtime_error("duplicate effect id: " + def.id);
    index_[def.id] = effects_.size();
    if (std::find(categories_.begin(), categories_.end(), def.category) == categories_.end())
        categories_.push_back(def.category);
    effects_.push_back(std::move(def));
}

const EffectDefinition* EffectRegistry::find(const std::string& id) const {
    auto it = index_.find(id);
    if (it == index_.end()) return nullptr;
    return &effects_[it->second];
}

static uint32_t nextInstanceSeed() {
    static uint32_t counter = 0;
    return ++counter;
}

EffectInstance EffectRegistry::makeInstance(const std::string& id, const std::string& instanceId) const {
    const EffectDefinition* def = find(id);
    if (!def) throw std::runtime_error("unknown effect: " + id);
    EffectInstance inst;
    inst.defId = id;
    inst.enabled = true;
    inst.mix = 1.0f;
    inst.blend = BlendMode::Normal;
    inst.params.reset(def->params);
    inst.defVersion = def->version;
    if (!instanceId.empty()) {
        inst.instanceId = instanceId;
    } else {
        static uint32_t counter = 1;
        char buf[64];
        snprintf(buf, sizeof(buf), "fx_%08x_%u", nextInstanceSeed(), counter++);
        inst.instanceId = buf;
    }
    return inst;
}

EffectRegistry createDefaultRegistry() {
    EffectRegistry r;
    registerColorEffects(r);
    registerContrastEffects(r);
    registerLightEffects(r);
    registerFilmEffects(r);
    return r;
}

std::unique_ptr<EffectRegistry> createDefaultRegistryPtr() {
    return std::make_unique<EffectRegistry>(createDefaultRegistry());
}

} // namespace cf
