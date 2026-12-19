#pragma once

// Level 2 of the conformance fixtures: interactions.json replayed against a mounted Runtime.

#include <ashlar/library.h>

#include <memory>
#include <string>
#include <vector>

namespace interactions {

/// Mounts `program`, replays the interactions file and returns the differences from its
/// `expected` block (empty when the case passes).
std::vector<std::string> run(const std::string& program, const std::string& interactionsPath,
                             const std::shared_ptr<ashlar::Library>& library);

}  // namespace interactions
