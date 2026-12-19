#pragma once

// The built-in functions of language.md, section 3.4 (all but the lazy @Each).

#include <ashlar/value.h>

#include <string_view>

namespace ashlar::detail {

/// `v[key]` as JavaScript reads an own property: object fields, array indexes and `length`,
/// string characters and `length`. Null when there is none.
Value propertyOf(const Value& v, std::string_view key);

/// Runs @Count, @Sum, @Sort, ... on arguments keyed by parameter name.
Value callBuiltinFunction(std::string_view name, const Object& args);

}  // namespace ashlar::detail
