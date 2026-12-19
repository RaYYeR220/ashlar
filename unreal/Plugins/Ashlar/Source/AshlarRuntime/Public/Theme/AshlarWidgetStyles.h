// Style tables: react-ui component SCSS expressed as functions of the palette. Painted
// widgets resolve their colors here on every paint, so a theme switch is just a repaint.
#pragma once

#include "CoreMinimal.h"
#include "Layout/Margin.h"
#include "Theme/AshlarStyle.h"

enum class EAshlarControlState : uint8
{
	Normal,
	Hovered,
	Pressed,
	Disabled,
};

enum class EAshlarButtonVariant : uint8
{
	Primary,
	Secondary,
	Tertiary,
};

enum class EAshlarButtonSize : uint8
{
	ExtraSmall,
	Small,
	Medium,
	Large,
};

enum class EAshlarControlSize : uint8
{
	Small,
	Medium,
	Large,
};

/** Status colors shared by tags, callouts and alerts. */
enum class EAshlarTone : uint8
{
	Neutral,
	Info,
	Success,
	Warning,
	Danger,
};

/** Container treatment used by groups, accordions, cards and carousels. */
enum class EAshlarSurfaceVariant : uint8
{
	Clear,
	Card,
	Sunk,
};

struct FAshlarButtonColors
{
	FLinearColor Background;
	FLinearColor Border;
	FLinearColor Text;
	bool bShadow = false;
};

struct FAshlarButtonMetrics
{
	float Height;
	float Radius;
	FMargin Padding;
	EAshlarText Text;
};

struct FAshlarFieldMetrics
{
	float Height;
	float Radius;
	FMargin Padding;
};

struct FAshlarToneColors
{
	FLinearColor Background;
	FLinearColor Text;
	FLinearColor Accent;
};

namespace AshlarWidgetStyles
{
	ASHLARRUNTIME_API FAshlarButtonColors ButtonColors(const FAshlarPalette& P, EAshlarButtonVariant Variant, bool bDestructive, EAshlarControlState State);
	ASHLARRUNTIME_API FAshlarButtonMetrics ButtonMetrics(EAshlarButtonSize Size);
	ASHLARRUNTIME_API FName ButtonStyleName(EAshlarButtonVariant Variant, bool bDestructive, EAshlarButtonSize Size);

	/** Input and select heights, radii and padding (input.scss / select.scss). */
	ASHLARRUNTIME_API FAshlarFieldMetrics FieldMetrics(EAshlarControlSize Size);

	/** Tag background/text and callout accent per tone (tag.scss, callout.scss). */
	ASHLARRUNTIME_API FAshlarToneColors ToneColors(const FAshlarPalette& P, EAshlarTone Tone);

	/** Gallery and chat container chrome per variant. */
	ASHLARRUNTIME_API void SurfaceColors(const FAshlarPalette& P, EAshlarSurfaceVariant Variant, FLinearColor& OutFill, FLinearColor& OutBorder);
}
