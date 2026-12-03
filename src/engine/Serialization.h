// ChromaForge - versioned chain serialization
#pragma once

#include "Effect.h"
#include "Json.h"
#include "Registry.h"
#include <string>

namespace cf {

std::string serializeChain(const Chain& chain, const EffectRegistry& registry, int indent = -1);
bool deserializeChain(const std::string& text, const EffectRegistry& registry, Chain& out,
                      std::string& error);

std::string serializeEffect(const EffectInstance& inst, const EffectDefinition& def, int indent = -1);
bool deserializeEffect(const Json& json, const EffectRegistry& registry, EffectInstance& out,
                       std::string& error);

} // namespace cf
