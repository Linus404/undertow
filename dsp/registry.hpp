#pragma once
#include "layered.hpp"
#include <memory>
namespace dub {
// Single registration point. New engines implement Engine and publish
// their topology through topology.hpp.
inline std::unique_ptr<Engine> makeEngine() { return std::make_unique<Layered>(); }
} // namespace dub
