#pragma once

// Incremental editing (language.md, section 7): merging an edit-mode patch into a program.

#include <ashlar/export.h>

#include <string>
#include <string_view>

namespace ashlar {

/// Merges `patch` into `program` by statement name: a patch statement replaces the original
/// or is appended, `name = null` deletes, and statements `rootId` no longer reaches are
/// removed (state declarations always stay; nothing is removed without a `rootId` statement).
/// Both texts are split with the parser's own statement boundaries. Only the fenced part of a
/// patch with prose around a fence is merged.
ASHLAR_API std::string mergeStatements(std::string_view program, std::string_view patch, std::string_view rootId = "root");

}  // namespace ashlar
