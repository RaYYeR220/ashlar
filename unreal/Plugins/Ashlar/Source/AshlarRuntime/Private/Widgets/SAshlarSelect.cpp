#include "Widgets/SAshlarSelect.h"

#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarPaint.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMenuAnchor.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SAshlarSurface.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SBoxPanel.h"

namespace AshlarSelect
{
	static constexpr float MenuOpenSeconds = 0.18f;

	/** One row of the menu: 32px tall, highlight on hover, check mark when selected. */
	class SMenuItem : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMenuItem) {}
			SLATE_ARGUMENT(FText, Label)
			SLATE_ATTRIBUTE(bool, Selected)
			SLATE_ARGUMENT(bool, First)
			SLATE_ARGUMENT(bool, Last)
			SLATE_EVENT(FSimpleDelegate, OnPicked)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Selected = InArgs._Selected;
			OnPicked = InArgs._OnPicked;
			bFirst = InArgs._First;
			bLast = InArgs._Last;

			ChildSlot
			.Padding(AshlarTokens::SpaceML, 0.f, AshlarTokens::SpaceS, 0.f)
			[
				SNew(SBox)
				.HeightOverride(32.f)
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(InArgs._Label)
						.Font(FAshlarStyle::Font(EAshlarText::Body))
						.ColorAndOpacity_Lambda([this]()
						{
							return FSlateColor(FAshlarStyle::Color(Selected.Get() || IsHovered() ? &FAshlarPalette::TextNeutralPrimary : &FAshlarPalette::TextNeutralSecondary));
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
					[
						SNew(SAshlarIcon)
						.Icon(EAshlarIcon::Check)
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
						.Visibility_Lambda([this]() { return Selected.Get() ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
					]
				]
			];
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() == EKeys::LeftMouseButton && IsHovered())
			{
				OnPicked.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return FCursorReply::Cursor(EMouseCursor::Hand);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling,
			FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			if (IsHovered() || Selected.Get())
			{
				// First and last rows follow the menu's rounded corners (10px inner radius).
				const float Top = bFirst ? AshlarTokens::RadiusL : 0.f;
				const float Bottom = bLast ? AshlarTokens::RadiusL : 0.f;
				AshlarPaint::RoundedBox(Out, LayerId, Geometry, FVector2f::ZeroVector, FVector2f(Geometry.GetLocalSize()),
					FAshlarStyle::Color(&FAshlarPalette::Highlight), FVector4f(Top, Top, Bottom, Bottom));
			}
			return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, LayerId + 1, Style, bParentEnabled);
		}

	private:
		TAttribute<bool> Selected;
		FSimpleDelegate OnPicked;
		bool bFirst = false;
		bool bLast = false;
	};
}

void SAshlarSelect::Construct(const FArguments& InArgs)
{
	Options = InArgs._Options;
	Value = InArgs._Value;
	Placeholder = InArgs._Placeholder;
	Size = InArgs._Size;
	OnSelectionChanged = InArgs._OnSelectionChanged;

	const TSharedRef<SWidget> Menu =
		SNew(SBox)
		.Padding(FMargin(0.f, 2.f, 0.f, 0.f))
		[
			SAssignNew(MenuSurface, SAshlarSurface)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::PopoverBackground))
			.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
			.Radius(AshlarTokens::Radius2xl)
			.Shadow(EAshlarShadow::Popover)
			.Padding(FMargin(0.f, AshlarTokens::Space2xs))
			.RenderTransformPivot(FVector2D(0.5f, 0.f))
			[
				SNew(SBox)
				.MaxDesiredHeight(372.f)
				.MinDesiredWidth_Lambda([this]() { return static_cast<float>(GetTickSpaceGeometry().GetLocalSize().X); })
				[
					SNew(SScrollBox)
					.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
					+ SScrollBox::Slot()
					.Padding(AshlarTokens::Space2xs, 0.f)
					[
						SAssignNew(MenuList, SVerticalBox)
					]
				]
			]
		];

	ChildSlot
	[
		SAssignNew(Anchor, SMenuAnchor)
		.Method(EPopupMethod::UseCurrentWindow)
		.ShowMenuBackground(false)
		.Placement(MenuPlacement_ComboBox)
		.OnMenuOpenChanged(this, &SAshlarSelect::HandleMenuOpenChanged)
		.MenuContent(Menu)
		[
			SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
			.ContentPadding(FMargin(0.f))
			.OnClicked_Lambda([this]() { SetOpen(!IsOpen()); return FReply::Handled(); })
			[
				SNew(SAshlarFieldFrame)
				.Kind(EAshlarFieldKind::Select)
				.Radius_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Radius; })
				.Padding_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Padding; })
				.MinHeight_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Height; })
				.Open_Lambda([this]() { return IsOpen(); })
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(this, &SAshlarSelect::GetDisplayText)
						.ColorAndOpacity(this, &SAshlarSelect::GetDisplayColor)
						.Font_Lambda([this]() { return FAshlarStyle::Font(Size == EAshlarControlSize::Small ? EAshlarText::BodySm : EAshlarText::Body); })
						.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
					[
						SNew(SAshlarIcon)
						.Icon(EAshlarIcon::ChevronDown)
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
						.RenderTransformPivot(FVector2D(0.5f, 0.5f))
						.RenderTransform_Lambda([this]() -> TOptional<FSlateRenderTransform>
						{
							const float T = OpenTime < 0.0 ? 0.f : FMath::Clamp(static_cast<float>((FSlateApplication::Get().GetCurrentTime() - OpenTime) / 0.2), 0.f, 1.f);
							const float Angle = IsOpen() ? PI * AshlarPaint::EaseStandard(T) : 0.f;
							return FSlateRenderTransform(FQuat2f(Angle));
						})
					]
				]
			]
		]
	];

	RebuildMenu();
}

void SAshlarSelect::RebuildMenu()
{
	MenuList->ClearChildren();
	for (int32 Index = 0; Index < Options.Num(); ++Index)
	{
		const FString OptionValue = Options[Index].Value;
		MenuList->AddSlot()
		.AutoHeight()
		[
			SNew(AshlarSelect::SMenuItem)
			.Label(Options[Index].Label)
			.First(Index == 0)
			.Last(Index == Options.Num() - 1)
			.Selected_Lambda([this, OptionValue]() { return Value == OptionValue; })
			.OnPicked(FSimpleDelegate::CreateSPLambda(this, [this, OptionValue]() { Select(OptionValue); }))
		];
	}
}

void SAshlarSelect::SetOptions(const TArray<FAshlarSelectOption>& InOptions)
{
	if (Options != InOptions)
	{
		Options = InOptions;
		RebuildMenu();
	}
}

void SAshlarSelect::SetValue(const FString& InValue)
{
	Value = InValue;
}

void SAshlarSelect::SetSize(EAshlarControlSize InSize)
{
	Size = InSize;
	Invalidate(EInvalidateWidgetReason::Layout);
}

bool SAshlarSelect::IsOpen() const
{
	return Anchor.IsValid() && Anchor->IsOpen();
}

void SAshlarSelect::SetOpen(bool bOpen, bool bFocusMenu)
{
	if (Anchor.IsValid() && Anchor->IsOpen() != bOpen)
	{
		Anchor->SetIsOpen(bOpen, bFocusMenu);
	}
}

void SAshlarSelect::HandleMenuOpenChanged(bool bOpen)
{
	OpenTime = bOpen ? FSlateApplication::Get().GetCurrentTime() : -1.0;
	if (bOpen)
	{
		AnimateMenu(0.0, 0.f);
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAshlarSelect::AnimateMenu));
	}
}

EActiveTimerReturnType SAshlarSelect::AnimateMenu(double, float)
{
	// Menu entrance: fade in and scale from 95% over 180 ms (_menu.scss).
	const float T = OpenTime < 0.0 ? 1.f : static_cast<float>((FSlateApplication::Get().GetCurrentTime() - OpenTime) / AshlarSelect::MenuOpenSeconds);
	const float Eased = AshlarPaint::EaseOutCubic(T);
	MenuSurface->SetRenderOpacity(Eased);
	MenuSurface->SetRenderTransform(FSlateRenderTransform(FScale2f(FMath::Lerp(0.95f, 1.f, Eased))));
	return T >= 1.f ? EActiveTimerReturnType::Stop : EActiveTimerReturnType::Continue;
}

void SAshlarSelect::Select(const FString& InValue)
{
	SetOpen(false);
	if (Value != InValue)
	{
		Value = InValue;
		OnSelectionChanged.ExecuteIfBound(Value);
	}
}

FText SAshlarSelect::GetDisplayText() const
{
	const FAshlarSelectOption* Selected = Options.FindByPredicate([this](const FAshlarSelectOption& O) { return O.Value == Value; });
	return Selected ? Selected->Label : Placeholder;
}

FSlateColor SAshlarSelect::GetDisplayColor() const
{
	const bool bHasValue = Options.ContainsByPredicate([this](const FAshlarSelectOption& O) { return O.Value == Value; });
	return FAshlarStyle::Color(bHasValue ? &FAshlarPalette::TextNeutralPrimary : &FAshlarPalette::TextNeutralSecondary);
}
