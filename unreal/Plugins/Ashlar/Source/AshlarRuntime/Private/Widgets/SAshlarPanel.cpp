#include "Widgets/SAshlarSurface.h"

#include "Theme/AshlarPaint.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

// ---------------------------------------------------------------------------------------------
// SAshlarSurface

void SAshlarSurface::Construct(const FArguments& InArgs)
{
	Fill = InArgs._Fill;
	Border = InArgs._Border;
	BorderWidth = InArgs._BorderWidth;
	Radius = InArgs._Radius;
	Shadow = InArgs._Shadow;

	ChildSlot
	.Padding(InArgs._Padding)
	.HAlign(InArgs._HAlign)
	.VAlign(InArgs._VAlign)
	[
		InArgs._Content.Widget
	];
}

void SAshlarSurface::SetContent(const TSharedRef<SWidget>& InContent)
{
	ChildSlot[InContent];
}

void SAshlarSurface::SetPadding(TAttribute<FMargin> InPadding)
{
	ChildSlot.Padding(MoveTemp(InPadding));
}

int32 SAshlarSurface::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const float R = Radius.Get();
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;

	if (Shadow == EAshlarShadow::Small)
	{
		AshlarPaint::ShadowSmall(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, R);
	}
	else if (Shadow == EAshlarShadow::Popover)
	{
		AshlarPaint::ShadowPopover(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, R);
	}

	AshlarPaint::RoundedBox(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f::ZeroVector, Size,
		AshlarPaint::WithAlpha(Fill.Get(), Opacity), R, AshlarPaint::WithAlpha(Border.Get(), Opacity), BorderWidth.Get());

	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 2, InWidgetStyle, bParentEnabled);
}

// ---------------------------------------------------------------------------------------------
// SAshlarCard

void SAshlarCard::Construct(const FArguments& InArgs)
{
	Variant = InArgs._Variant;


	ChildSlot
	[
		SNew(SAshlarSurface)
		.Fill_Lambda([this]()
		{
			FLinearColor F, B;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, F, B);
			return F;
		})
		.Border_Lambda([this]()
		{
			FLinearColor F, B;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, F, B);
			return B;
		})
		.Radius(AshlarTokens::Radius3xl)
		.Padding(InArgs._Padding)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(TitleText, STextBlock)
				.Text(InArgs._Title)
				.Font(FAshlarStyle::Font(EAshlarText::HeadingSm))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
				.Visibility_Lambda([this]() { return TitleText.IsValid() && !TitleText->GetText().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, AshlarTokens::SpaceXs, 0.f, 0.f)
			[
				SAssignNew(SubtitleText, STextBlock)
				.Text(InArgs._Subtitle)
				.Font(FAshlarStyle::Font(EAshlarText::BodySm))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
				.AutoWrapText(true)
				.Visibility_Lambda([this]() { return SubtitleText.IsValid() && !SubtitleText->GetText().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(TAttribute<FMargin>::CreateLambda([this]()
			{
				const bool bHeader = (TitleText.IsValid() && !TitleText->GetText().IsEmpty()) || (SubtitleText.IsValid() && !SubtitleText->GetText().IsEmpty());
				return FMargin(0.f, bHeader ? AshlarTokens::SpaceML : 0.f, 0.f, 0.f);
			}))
			[
				SAssignNew(Body, SBox)
				[
					InArgs._Content.Widget
				]
			]
		]
	];
}

void SAshlarCard::SetTitle(TAttribute<FText> InTitle)
{
	TitleText->SetText(MoveTemp(InTitle));
}

void SAshlarCard::SetSubtitle(TAttribute<FText> InSubtitle)
{
	SubtitleText->SetText(MoveTemp(InSubtitle));
}

void SAshlarCard::SetContent(const TSharedRef<SWidget>& InContent)
{
	Body->SetContent(InContent);
}

// ---------------------------------------------------------------------------------------------
// SAshlarSeparator

void SAshlarSeparator::Construct(const FArguments& InArgs)
{
	Orientation = InArgs._Orientation;
	Thickness = InArgs._Thickness;
}

void SAshlarSeparator::SetOrientation(EOrientation InOrientation)
{
	Orientation = InOrientation;
	Invalidate(EInvalidateWidgetReason::Layout);
}

FVector2D SAshlarSeparator::ComputeDesiredSize(float) const
{
	return Orientation == Orient_Horizontal ? FVector2D(1.f, Thickness) : FVector2D(Thickness, 1.f);
}

int32 SAshlarSeparator::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const FVector2f Line = Orientation == Orient_Horizontal ? FVector2f(Size.X, Thickness) : FVector2f(Thickness, Size.Y);
	const FVector2f Pos = Orientation == Orient_Horizontal ? FVector2f(0.f, FMath::FloorToFloat((Size.Y - Thickness) * 0.5f)) : FVector2f(FMath::FloorToFloat((Size.X - Thickness) * 0.5f), 0.f);
	AshlarPaint::Rect(OutDrawElements, LayerId, AllottedGeometry, Pos, Line,
		FAshlarStyle::Color(&FAshlarPalette::BorderDefault) * InWidgetStyle.GetColorAndOpacityTint());
	return LayerId;
}
