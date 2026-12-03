// ChromaForge - effect registry
#pragma once

#include "Effect.h"
#include <map>
#include <memory>

namespace cf {

class EffectRegistry {
public:
    void add(EffectDefinition def);
    const EffectDefinition* find(const std::string& id) const;
    const std::vector<EffectDefinition>& all() const { return effects_; }
    const std::vector<std::string>& categories() const { return categories_; }

    EffectInstance makeInstance(const std::string& id, const std::string& instanceId = {}) const;

private:
    std::vector<EffectDefinition> effects_;
    std::map<std::string, size_t> index_;
    std::vector<std::string> categories_;
};

// Builds the registry with all 44 effects.
EffectRegistry createDefaultRegistry();
std::unique_ptr<EffectRegistry> createDefaultRegistryPtr();

} // namespace cf
