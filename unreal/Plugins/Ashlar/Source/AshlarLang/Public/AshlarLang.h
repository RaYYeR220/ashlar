// Entry point for the OpenUI Lang core. The portable C++ sources land in this module;
// until then it only exposes the module handle and the language version it targets.
#pragma once

#include "CoreMinimal.h"

namespace AshlarLang
{
	/** OpenUI Lang specification version this module implements. */
	inline constexpr const TCHAR* SpecVersion = TEXT("1.0");
}
