#pragma once

// Preparing source text (language.md, section 1.2): fence extraction, comment stripping,
// trimming.

#include <string>
#include <string_view>

namespace ashlar::detail {

/// The program inside markdown code fences, or the input when no fence holds one.
std::string stripFences(std::string_view input);

/// Removes `//` and `#` comments outside strings (strings may span lines).
std::string stripComments(std::string_view input);

/// trim -> stripFences -> stripComments -> trim.
std::string preprocess(std::string_view input);

/// `^\s*\$?[A-Za-z_]\w*\s*=(?!=)`: the text starts a statement.
bool startsStatement(std::string_view text);

}  // namespace ashlar::detail
