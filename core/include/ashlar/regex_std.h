#pragma once

// The default `pattern` engine for standalone builds: std::regex with ECMAScript grammar.
// It lives outside the core library because std::regex reports bad patterns by throwing;
// hosts that build without exceptions supply their own RegexEngine instead.

#include <ashlar/export.h>
#include <ashlar/validation.h>

namespace ashlar {

class ASHLAR_API StdRegexEngine final : public RegexEngine {
public:
    bool search(std::string_view pattern, std::string_view text, bool& ok) override;
};

}  // namespace ashlar
