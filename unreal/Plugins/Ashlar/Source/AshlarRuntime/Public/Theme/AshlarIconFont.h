// Lucide icons (ISC license, see Resources/Fonts/Lucide-LICENSE.txt) as a glyph font: every
// icon name react-ui can ask for, drawn as text so it takes any size and color.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

namespace AshlarIconFont
{
	/**
	 * Code point of a Lucide icon. Accepts the kebab-case name ("trending-up") and the
	 * PascalCase, camelCase, snake_case or spaced forms ("TrendingUp", "trendingUp").
	 */
	ASHLARRUNTIME_API TOptional<uint32> Find(const FString& Name);

	/**
	 * Resolves a name like react-ui's icon lookup: the exact name, its kebab-case form, the same
	 * words in another order ("check-circle" -> "circle-check"), shorter prefixes
	 * ("arrow-up-right-x" -> "arrow-up-right"), then the category's fallback icon, then
	 * "circle-dot".
	 */
	ASHLARRUNTIME_API FString Resolve(const FString& Name, const FString& Category = FString());

	/** The glyph for a name, or a neutral placeholder glyph for a name Lucide does not have. */
	ASHLARRUNTIME_API FString Glyph(const FString& Name);

	/** The icon font at a CSS pixel size. */
	ASHLARRUNTIME_API FSlateFontInfo Font(float SizePx);

	/** Icons available. */
	ASHLARRUNTIME_API int32 Num();

	/** "TrendingUp" -> "trending-up". */
	ASHLARRUNTIME_API FString Normalize(const FString& Name);
}
