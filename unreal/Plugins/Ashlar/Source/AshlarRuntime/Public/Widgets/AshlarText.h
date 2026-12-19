// Text and icon leaf widgets bound to the theme.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

class SToolTip;

/**
 * STextBlock that reports its one-line (max-content) width as its desired width even while it
 * wraps, the way CSS sizes text in flex and grid layouts. A plain auto-wrapping STextBlock asks
 * for the width it was last wrapped at, so once a layout squeezed it, it never asks for more and
 * stays wrapped early. The desired height is still that of the text wrapped at its width.
 */
class ASHLARRUNTIME_API SAshlarTextBlock : public STextBlock
{
public:
	SLATE_BEGIN_ARGS(SAshlarTextBlock) : _Style(EAshlarText::Body), _Wrap(false) {}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(EAshlarText, Style)
		SLATE_ATTRIBUTE(FSlateColor, ColorAndOpacity)
		SLATE_ARGUMENT(bool, Wrap)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	EAshlarText Style = EAshlarText::Body;
	bool bWrap = false;
	mutable FString MeasuredText;
	mutable float MeasuredWidth = 0.f;
};

namespace Ashlar
{
	/**
	 * A text block in one of the OpenUI type styles, colored by a palette token that follows
	 * the theme. bWrap enables auto wrapping with the token's line height.
	 */
	ASHLARRUNTIME_API TSharedRef<STextBlock> Text(const TAttribute<FText>& InText, EAshlarText Style = EAshlarText::Body,
		FAshlarColorToken Color = &FAshlarPalette::TextNeutralPrimary, bool bWrap = false);

	/**
	 * One line of text that ends in an ellipsis when its box is narrower than the text, and then
	 * shows the full text in a tooltip.
	 */
	ASHLARRUNTIME_API TSharedRef<STextBlock> FittedText(const TAttribute<FText>& InText, EAshlarText Style = EAshlarText::BodySm,
		FAshlarColorToken Color = &FAshlarPalette::TextNeutralPrimary);

	/** A tooltip in the Ashlar look (react-ui's tooltip content); it only opens while its text is not empty. */
	ASHLARRUNTIME_API TSharedRef<SToolTip> Tooltip(const TAttribute<FText>& InText);

	/** Text that takes its color from the parent's foreground (buttons, tabs). */
	ASHLARRUNTIME_API TSharedRef<STextBlock> ForegroundText(const TAttribute<FText>& InText, EAshlarText Style);

	/** A Lucide icon by name (any case style), drawn from the icon font; unknown names get a placeholder glyph. */
	ASHLARRUNTIME_API TSharedRef<STextBlock> Glyph(const FString& IconName, float SizePx,
		const TAttribute<FSlateColor>& Color = FSlateColor::UseForeground());
}

/** Vector icon from the Lucide subset in AshlarPaint. */
class ASHLARRUNTIME_API SAshlarIcon : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarIcon)
		: _Icon(EAshlarIcon::None)
		, _Size(16.f)
		, _StrokeWidth(2.f)
		, _Color(FSlateColor::UseForeground())
	{}
		SLATE_ATTRIBUTE(EAshlarIcon, Icon)
		SLATE_ARGUMENT(float, Size)
		SLATE_ARGUMENT(float, StrokeWidth)
		SLATE_ATTRIBUTE(FSlateColor, Color)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetIcon(TAttribute<EAshlarIcon> InIcon) { Icon = MoveTemp(InIcon); Invalidate(EInvalidateWidgetReason::Paint); }
	void SetColor(TAttribute<FSlateColor> InColor) { Color = MoveTemp(InColor); Invalidate(EInvalidateWidgetReason::Paint); }

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Size, Size); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TAttribute<EAshlarIcon> Icon;
	TAttribute<FSlateColor> Color;
	float Size = 16.f;
	float StrokeWidth = 2.f;
};
