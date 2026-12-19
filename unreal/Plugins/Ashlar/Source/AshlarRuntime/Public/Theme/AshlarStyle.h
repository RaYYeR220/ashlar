// The Ashlar look: OpenUI's react-ui design tokens translated into Slate styles.
//
// Two complete style sets are built from the generated token palettes (light and dark) and
// stay registered for the lifetime of the module. One of them is active. Widgets resolve
// colors and brushes through attributes, so switching the theme repaints everything in place
// without recreating a single widget (and without losing focus, caret or scroll state).
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Misc/Attribute.h"
#include "Styling/SlateColor.h"
#include "Theme/AshlarTokens.generated.h"

class FSlateStyleSet;
class ISlateStyle;
struct FSlateBrush;
struct FTextBlockStyle;

using FAshlarPalette = AshlarTokens::FPalette;

/** Pointer to a palette entry, e.g. &FAshlarPalette::TextNeutralPrimary. */
using FAshlarColorToken = FColor FAshlarPalette::*;

enum class EAshlarTheme : uint8
{
	Light,
	Dark,
};

/**
 * The surface colors of a theme, replaceable so the renderer can sit on a host's own surfaces
 * (the Unreal Editor's panel greys) instead of OpenUI's. Everything else keeps the tokens.
 */
struct FAshlarSurfaces
{
	/** The canvas behind everything (--openui-background). */
	FColor Background;
	/** Cards, inputs and raised surfaces (--openui-foreground). */
	FColor Foreground;
	/** Menus, tooltips and popovers (--openui-popover-background). */
	FColor Popover;
};

/** Named text styles, one per OpenUI typography token (--openui-text-*). */
enum class EAshlarText : uint8
{
	BodyXs,
	BodyXsHeavy,
	BodySm,
	BodySmHeavy,
	Body,
	BodyHeavy,
	BodyLg,
	BodyLgHeavy,
	HeadingXs,
	HeadingSm,
	HeadingMd,
	HeadingLg,
	HeadingXl,
	LabelXs,
	LabelXsHeavy,
	LabelSm,
	LabelSmHeavy,
	Label,
	LabelHeavy,
	LabelLg,
	LabelLgHeavy,
	NumbersXs,
	NumbersSm,
	NumbersSmHeavy,
	Numbers,
	NumbersHeadingSm,
	NumbersHeadingMd,
	CodeSm,
	Code,
	Count,
};

/** Font weights shipped with the plugin (Inter static faces). */
enum class EAshlarWeight : uint8
{
	Regular,
	Medium,
	SemiBold,
	Bold,
};

class ASHLARRUNTIME_API FAshlarStyle
{
public:
	static void Initialize();
	static void Shutdown();
	static bool IsInitialized();

	/** Style set of the active theme. Every key exists in both themes. */
	static const ISlateStyle& Get();
	static const ISlateStyle& Get(EAshlarTheme Theme);
	static FName GetStyleSetName();

	static EAshlarTheme GetTheme();
	static void SetTheme(EAshlarTheme Theme);
	static void ToggleTheme();

	/** Fires after the active theme changed, for widgets that hold styles by pointer. */
	static FSimpleMulticastDelegate& OnThemeChanged();

	/**
	 * Replaces the surface colors of Theme (unset restores OpenUI's) and rebuilds its style set.
	 * Styles already handed out stay valid; widgets that hold them by pointer refresh through
	 * OnThemeChanged, which fires when Theme is the active one.
	 */
	static void SetSurfaces(EAshlarTheme Theme, const TOptional<FAshlarSurfaces>& Surfaces);

	// Colors -------------------------------------------------------------------------------

	static const FAshlarPalette& Palette();
	static const FAshlarPalette& Palette(EAshlarTheme Theme);

	/** Token resolved against the active theme, as a linear color for drawing. */
	static FLinearColor Color(FAshlarColorToken Token);

	/** Token that follows the active theme each time it is read. */
	static TAttribute<FSlateColor> ColorAttr(FAshlarColorToken Token);
	static TAttribute<FLinearColor> LinearColorAttr(FAshlarColorToken Token);

	/** sRGB token to the linear color Slate expects. */
	static FLinearColor ToLinear(const FColor& Token);

	// Typography ---------------------------------------------------------------------------

	static FSlateFontInfo Font(EAshlarText Style);
	static FSlateFontInfo Font(EAshlarWeight Weight, float SizePx, bool bMonospace = false);
	static const AshlarTokens::FTextToken& TextToken(EAshlarText Style);

	/** Line height multiplier for STextBlock::LineHeightPercentage, derived from the CSS line height. */
	static float LineHeightPercentage(EAshlarText Style);

	/** Text block style with the default text color of the active theme. */
	static const FTextBlockStyle& Text(EAshlarText Style);
	static FName TextStyleName(EAshlarText Style);

	/** CSS px to Slate font size (Slate sizes are points at 96 DPI). */
	static constexpr float PxToFontSize(float Px) { return Px * 0.75f; }

	// Brushes ------------------------------------------------------------------------------

	static const FSlateBrush* Brush(FName Name);
	static TAttribute<const FSlateBrush*> BrushAttr(FName Name);

	/** Path of a file in Plugins/Ashlar/Resources. */
	static FString ResourcePath(const FString& RelativePath);

private:
	static TSharedRef<FSlateStyleSet> Create(EAshlarTheme Theme);
};
