// Drawing helpers shared by the custom-painted widgets: rounded boxes with hairline
// borders, CSS-like soft shadows, anti-aliased strokes, text, and the small line icon set
// (a subset of Lucide, the icon family react-ui uses) drawn as vectors so it stays crisp.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Geometry.h"

class FSlateWindowElementList;

enum class EAshlarIcon : uint8
{
	None,
	ChevronDown,
	ChevronUp,
	ChevronLeft,
	ChevronRight,
	Check,
	Close,
	Copy,
	Calendar,
	Info,
	AlertTriangle,
	CircleCheck,
	CircleX,
	Image,
	Plus,
	Minus,
	Sun,
	Moon,
	ExternalLink,
};

/** One CSS box-shadow layer. */
struct FAshlarShadow
{
	float OffsetY = 0.f;
	float Blur = 0.f;
	float Spread = 0.f;
	FLinearColor Color = FLinearColor::Transparent;
};

namespace AshlarPaint
{
	/** Corner radii: top-left, top-right, bottom-right, bottom-left. */
	ASHLARRUNTIME_API void RoundedBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, const FLinearColor& Fill, const FVector4f& Radii,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	ASHLARRUNTIME_API void RoundedBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, const FLinearColor& Fill, float Radius,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	ASHLARRUNTIME_API void Circle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float Radius, const FLinearColor& Fill,
		const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f);

	ASHLARRUNTIME_API void Rect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, const FLinearColor& Fill);

	/** Approximates a blurred box-shadow with stacked translucent rounded boxes. */
	ASHLARRUNTIME_API void Shadow(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, float Radius, const FAshlarShadow& Shadow);

	/** --openui-shadow-s / -m as layered shadows for the active theme. */
	ASHLARRUNTIME_API void ShadowSmall(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, float Radius);
	ASHLARRUNTIME_API void ShadowPopover(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FVector2f& Size, float Radius);

	/** Filled triangles in local space (one color per vertex). Edges are not anti-aliased. */
	ASHLARRUNTIME_API void Triangles(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const TArray<FVector2f>& Points, const TArray<FLinearColor>& Colors, const TArray<uint32>& Indices);

	/** Filled ring sector between two radii; angles in radians, 0 = 12 o'clock, clockwise. */
	ASHLARRUNTIME_API void AnnularSector(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float InnerRadius, float OuterRadius, float StartAngle, float EndAngle, const FLinearColor& Color, bool bSmoothEdges = true);

	/** Point on a circle using the same angle convention as AnnularSector. */
	inline FVector2f PolarPoint(const FVector2f& Center, float Radius, float Angle)
	{
		return Center + FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius;
	}

	ASHLARRUNTIME_API void Polyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness);

	/** Dashed straight line (dash, gap in px). */
	ASHLARRUNTIME_API void DashedLine(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& From, const FVector2f& To, const FLinearColor& Color, float Thickness, float Dash, float Gap);

	ASHLARRUNTIME_API void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Color);

	ASHLARRUNTIME_API FVector2f MeasureText(const FString& Text, const FSlateFontInfo& Font);

	/**
	 * Text that fits MaxWidth on one line: unchanged when it fits, otherwise trimmed and ended
	 * with an ellipsis (react-ui's truncateToWidth). Empty when not even the ellipsis fits.
	 */
	ASHLARRUNTIME_API FString FitText(const FString& Text, const FSlateFontInfo& Font, float MaxWidth);

	/**
	 * Wraps at spaces into lines no wider than MaxWidth (a word longer than a line breaks
	 * mid-word), keeping at most MaxLines; the last kept line ends with an ellipsis when text
	 * was left over (react-ui's wrapLabelLines).
	 */
	ASHLARRUNTIME_API TArray<FString> WrapText(const FString& Text, const FSlateFontInfo& Font, float MaxWidth, int32 MaxLines);

	/** Lucide-style icon in a Size x Size box. Stroke width is in icon units of a 24px grid. */
	ASHLARRUNTIME_API void Icon(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Position, float Size, EAshlarIcon Icon, const FLinearColor& Color, float StrokeWidth = 2.f);

	/** Cubic ease-out, the curve used for build-in animations. */
	inline float EaseOutCubic(float T)
	{
		const float U = 1.f - FMath::Clamp(T, 0.f, 1.f);
		return 1.f - U * U * U;
	}

	/** CSS cubic-bezier(X1, Y1, X2, Y2) evaluated at time T in [0, 1]. */
	ASHLARRUNTIME_API float CubicBezier(float X1, float Y1, float X2, float Y2, float T);

	/** cubic-bezier(.4, 0, .2, 1), react-ui's standard transition curve. */
	inline float EaseStandard(float T)
	{
		return CubicBezier(0.4f, 0.f, 0.2f, 1.f, T);
	}

	inline FLinearColor WithAlpha(FLinearColor Color, float Alpha)
	{
		Color.A *= Alpha;
		return Color;
	}
}
