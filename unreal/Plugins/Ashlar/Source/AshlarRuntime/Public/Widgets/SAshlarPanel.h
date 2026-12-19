// Painted containers: SAshlarSurface (rounded fill, hairline border, optional soft shadow),
// SAshlarCard (react-ui Card + CardHeader) and SAshlarSeparator.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

class SBox;
class STextBlock;
class SVerticalBox;

enum class EAshlarShadow : uint8
{
	None,
	/** --openui-shadow-s */
	Small,
	/** Menus, popovers and dialogs. */
	Popover,
};

class ASHLARRUNTIME_API SAshlarSurface : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSurface)
		: _Fill(FLinearColor::Transparent)
		, _Border(FLinearColor::Transparent)
		, _BorderWidth(1.f)
		, _Radius(AshlarTokens::RadiusM)
		, _Shadow(EAshlarShadow::None)
		, _Padding(FMargin(0.f))
		, _HAlign(HAlign_Fill)
		, _VAlign(VAlign_Fill)
	{}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ATTRIBUTE(FLinearColor, Fill)
		SLATE_ATTRIBUTE(FLinearColor, Border)
		SLATE_ATTRIBUTE(float, BorderWidth)
		SLATE_ATTRIBUTE(float, Radius)
		SLATE_ARGUMENT(EAshlarShadow, Shadow)
		SLATE_ATTRIBUTE(FMargin, Padding)
		SLATE_ARGUMENT(EHorizontalAlignment, HAlign)
		SLATE_ARGUMENT(EVerticalAlignment, VAlign)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetContent(const TSharedRef<SWidget>& InContent);
	void SetFill(TAttribute<FLinearColor> InFill) { Fill = MoveTemp(InFill); }
	void SetBorder(TAttribute<FLinearColor> InBorder) { Border = MoveTemp(InBorder); }
	void SetRadius(TAttribute<float> InRadius) { Radius = MoveTemp(InRadius); }
	void SetShadow(EAshlarShadow InShadow) { Shadow = InShadow; }
	void SetPadding(TAttribute<FMargin> InPadding);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TAttribute<FLinearColor> Fill;
	TAttribute<FLinearColor> Border;
	TAttribute<float> BorderWidth;
	TAttribute<float> Radius;
	EAshlarShadow Shadow = EAshlarShadow::None;
};

/** Card with optional header (title, subtitle) and a vertical body. */
class ASHLARRUNTIME_API SAshlarCard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCard)
		: _Variant(EAshlarSurfaceVariant::Card)
		, _Padding(FMargin(AshlarTokens::SpaceL))
	{}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_ATTRIBUTE(FText, Subtitle)
		SLATE_ARGUMENT(EAshlarSurfaceVariant, Variant)
		SLATE_ARGUMENT(FMargin, Padding)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetTitle(TAttribute<FText> InTitle);
	void SetSubtitle(TAttribute<FText> InSubtitle);
	void SetVariant(EAshlarSurfaceVariant InVariant) { Variant = InVariant; }
	void SetContent(const TSharedRef<SWidget>& InContent);

private:
	EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Card;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<STextBlock> SubtitleText;
	TSharedPtr<SBox> Body;
};

/** 1px border-default rule, horizontal or vertical (separator.scss). */
class ASHLARRUNTIME_API SAshlarSeparator : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSeparator) : _Orientation(Orient_Horizontal), _Thickness(1.f) {}
		SLATE_ARGUMENT(EOrientation, Orientation)
		SLATE_ARGUMENT(float, Thickness)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetOrientation(EOrientation InOrientation);

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	EOrientation Orientation = Orient_Horizontal;
	float Thickness = 1.f;
};
