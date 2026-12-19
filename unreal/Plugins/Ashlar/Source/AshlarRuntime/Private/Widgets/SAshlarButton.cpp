#include "Widgets/SAshlarButton.h"

#include "Styling/SlateTypes.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

void SAshlarButton::Construct(const FArguments& InArgs)
{
	Variant = InArgs._Variant;
	Size = InArgs._Size;
	bDestructive = InArgs._Destructive;
	bIconOnly = InArgs._IconOnly;
	bCircle = InArgs._Circle;
	Icon = InArgs._Icon;
	TrailingIcon = InArgs._TrailingIcon;
	OnClicked = InArgs._OnClicked;

	const FAshlarButtonMetrics Metrics = AshlarWidgetStyles::ButtonMetrics(Size);

	ChildSlot
	[
		SAssignNew(SizeBox, SBox)
		.MinDesiredHeight(Metrics.Height)
		.MinDesiredWidth(bIconOnly ? Metrics.Height : 0.f)
		.MaxDesiredWidth(bIconOnly ? Metrics.Height : FOptionalSize())
		[
			SAssignNew(Button, SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnClicked(this, &SAshlarButton::HandleClicked)
			.ToolTipText(bIconOnly ? InArgs._Text : TAttribute<FText>())
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(CustomIcon, SBox)
					.Visibility(EVisibility::Collapsed)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(LeadingIcon, SAshlarIcon)
					.Icon_Lambda([this]() { return Icon; })
					.Visibility_Lambda([this]() { return Icon == EAshlarIcon::None ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
					.Size(16.f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(Icon == EAshlarIcon::None || bIconOnly ? 0.f : AshlarTokens::SpaceXs, 0.f, TrailingIcon == EAshlarIcon::None || bIconOnly ? 0.f : AshlarTokens::SpaceXs, 0.f); }))
				[
					SAssignNew(Label, STextBlock)
					.Text(InArgs._Text)
					.Font(FAshlarStyle::Font(Metrics.Text))
					.ColorAndOpacity(FSlateColor::UseForeground())
					.Visibility_Lambda([this]() { return bIconOnly ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(TrailingIconWidget, SAshlarIcon)
					.Icon_Lambda([this]() { return TrailingIcon; })
					.Visibility_Lambda([this]() { return TrailingIcon == EAshlarIcon::None ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
					.Size(16.f)
				]
			]
		]
	];

	ApplyStyle();
	FAshlarStyle::OnThemeChanged().AddSP(this, &SAshlarButton::ApplyStyle);
}

void SAshlarButton::ApplyStyle()
{
	const FAshlarButtonMetrics Metrics = AshlarWidgetStyles::ButtonMetrics(Size);
	const FButtonStyle& Style = FAshlarStyle::Get().GetWidgetStyle<FButtonStyle>(AshlarWidgetStyles::ButtonStyleName(Variant, bDestructive, Size));
	if (bCircle)
	{
		CircleStyle = Style;
		for (FSlateBrush* Brush : { &CircleStyle.Normal, &CircleStyle.Hovered, &CircleStyle.Pressed, &CircleStyle.Disabled })
		{
			Brush->OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		}
		Button->SetButtonStyle(&CircleStyle);
	}
	else
	{
		Button->SetButtonStyle(&Style);
	}
	if (bIconOnly)
	{
		Button->SetContentPadding(FMargin(0.f));
	}
	SizeBox->SetMinDesiredHeight(Metrics.Height);
	SizeBox->SetMinDesiredWidth(bIconOnly ? Metrics.Height : 0.f);
	SizeBox->SetMaxDesiredWidth(bIconOnly ? FOptionalSize(Metrics.Height) : FOptionalSize());
	Label->SetFont(FAshlarStyle::Font(Metrics.Text));
}

void SAshlarButton::SetText(TAttribute<FText> InText)
{
	Label->SetText(MoveTemp(InText));
}

void SAshlarButton::SetVariant(EAshlarButtonVariant InVariant)
{
	if (Variant != InVariant)
	{
		Variant = InVariant;
		ApplyStyle();
	}
}

void SAshlarButton::SetSize(EAshlarButtonSize InSize)
{
	if (Size != InSize)
	{
		Size = InSize;
		ApplyStyle();
	}
}

void SAshlarButton::SetDestructive(bool bInDestructive)
{
	if (bDestructive != bInDestructive)
	{
		bDestructive = bInDestructive;
		ApplyStyle();
	}
}

void SAshlarButton::SetCircle(bool bInCircle)
{
	if (bCircle != bInCircle)
	{
		bCircle = bInCircle;
		ApplyStyle();
	}
}

void SAshlarButton::SetIcon(EAshlarIcon InIcon)
{
	Icon = InIcon;
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAshlarButton::SetTrailingIcon(EAshlarIcon InIcon)
{
	TrailingIcon = InIcon;
	Invalidate(EInvalidateWidgetReason::Layout);
}

FReply SAshlarButton::HandleClicked()
{
	OnClicked.ExecuteIfBound();
	return FReply::Handled();
}

int32 SAshlarButton::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// --openui-shadow-m under resting primary and secondary buttons (button.scss).
	const bool bEnabled = ShouldBeEnabled(bParentEnabled);
	const EAshlarControlState State = !bEnabled ? EAshlarControlState::Disabled
		: Button->IsPressed() ? EAshlarControlState::Pressed
		: Button->IsHovered() ? EAshlarControlState::Hovered
		: EAshlarControlState::Normal;
	const FAshlarButtonColors Colors = AshlarWidgetStyles::ButtonColors(FAshlarStyle::Palette(), Variant, bDestructive, State);
	if (Colors.bShadow && !bDestructive)
	{
		const FVector2f Size2 = FVector2f(Button->GetTickSpaceGeometry().GetLocalSize());
		const float Radius = bCircle ? Size2.Y * 0.5f : AshlarWidgetStyles::ButtonMetrics(Size).Radius;
		const float Boost = FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? 3.f : 1.f;
		AshlarPaint::Shadow(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size2, Radius, { 4.f, 6.f, -2.f, FLinearColor(0, 0, 0, 0.025f * Boost) });
		AshlarPaint::Shadow(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size2, Radius, { 2.f, 2.f, -2.f, FLinearColor(0, 0, 0, 0.05f * Boost) });
	}
	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled);
}

void SAshlarButton::SetCustomIcon(const TSharedPtr<SWidget>& InIcon)
{
	CustomIcon->SetContent(InIcon.IsValid() ? InIcon.ToSharedRef() : SNullWidget::NullWidget);
	CustomIcon->SetVisibility(InIcon.IsValid() ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
}
