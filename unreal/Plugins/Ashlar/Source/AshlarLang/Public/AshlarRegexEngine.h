// The `pattern` validation rule, backed by ICU through FRegexPattern / FRegexMatcher. The core
// ships a std::regex engine for standalone builds; it needs exceptions, so Unreal uses this.
#pragma once

#include "CoreMinimal.h"

#include <ashlar/validation.h>

class ASHLARLANG_API FAshlarRegexEngine final : public ashlar::RegexEngine
{
public:
	/**
	 * True when `Pattern` matches somewhere in `Text` (ECMAScript `RegExp.prototype.test`
	 * without flags). `bOk` is false for a pattern ICU cannot compile, which the core treats as
	 * passing, like an uncompilable pattern in the reference.
	 */
	virtual bool search(std::string_view Pattern, std::string_view Text, bool& bOk) override;
};
