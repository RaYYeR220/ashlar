// OpenUI Lang in Unreal: the portable core (core/include/ashlar, compiled into this module by
// AshlarLang.Build.cs) and the small bridge it needs from the engine.
//
// The core speaks UTF-8 std::string; Slate speaks UTF-16 FString. Convert at the boundary
// with the helpers below, once per prop, not per frame.
#pragma once

#include "CoreMinimal.h"
#include "Containers/StringConv.h"

#include <string>
#include <string_view>

namespace AshlarLang
{
	/** OpenUI Lang specification version the core implements. */
	inline constexpr const TCHAR* SpecVersion = TEXT("1.0");

	inline FString ToFString(std::string_view Utf8)
	{
		const FUTF8ToTCHAR Converted(Utf8.data(), static_cast<int32>(Utf8.size()));
		return FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	}

	inline std::string ToUtf8(FStringView Text)
	{
		const FTCHARToUTF8 Converted(Text.GetData(), Text.Len());
		return std::string(Converted.Get(), static_cast<size_t>(Converted.Length()));
	}
}
