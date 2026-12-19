// Text and icon leaf widgets bound to the theme.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace Ashlar
{
	/**
	 * A text block in one of the OpenUI type styles, colored by a palette token that follows
	 * the theme. bWrap enables auto wrapping with the token's line height.
	 */
	ASHLARRUNTIME_API TSharedRef<STextBlock> Text(const TAttribute<FText>& InText, EAshlarText Style = EAshlarText::Body,
		FAshlarColorToken Color = &FAshlarPalette::TextNeutralPrimary, bool bWrap = false);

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
