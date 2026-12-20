#include "Widgets/SAshlarChoiceGroup.h"

#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarPaint.h"
#include "Widgets/AshlarText.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"

namespace AshlarChoice
{
	/** The box, dot or switch drawn next to each label. */
	class SIndicator : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SIndicator) {}
			SLATE_ARGUMENT(EAshlarChoiceKind, Kind)
			SLATE_ATTRIBUTE(bool, Checked)
			SLATE_ATTRIBUTE(bool, Hovered)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Kind = InArgs._Kind;
			Checked = InArgs._Checked;
			Hovered = InArgs._Hovered;
			LastChecked = Checked.Get();
			SwitchT = LastChecked ? 1.f : 0.f;
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return Kind == EAshlarChoiceKind::Switch ? FVector2D(30.f, 18.f) : FVector2D(16.f, 16.f);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling,
			FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			const FAshlarPalette& P = FAshlarStyle::Palette();
			const float Opacity = Style.GetColorAndOpacityTint().A * (ShouldBeEnabled(bParentEnabled) ? 1.f : 0.5f);
			auto L = [Opacity](const FColor& C) { return AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(C), Opacity); };
			const bool bChecked = Checked.Get();
			const bool bHover = Hovered.Get();

			switch (Kind)
			{
			case EAshlarChoiceKind::CheckBox:
			{
				// 16px box, radius-xs, 1px border-interactive; checked: accent fill + white check.
				if (bChecked)
				{
					AshlarPaint::RoundedBox(Out, LayerId, Geometry, FVector2f::ZeroVector, FVector2f(16.f), L(P.InteractiveAccentDefault), AshlarTokens::RadiusXs);
					AshlarPaint::Icon(Out, LayerId + 1, Geometry, FVector2f(2.f), 12.f, EAshlarIcon::Check, L(P.TextAccentPrimary), 3.f);
				}
				else
				{
					AshlarPaint::RoundedBox(Out, LayerId, Geometry, FVector2f::ZeroVector, FVector2f(16.f),
						bHover ? L(P.Sunk) : FLinearColor::Transparent, AshlarTokens::RadiusXs, L(P.BorderInteractive), 1.f);
				}
				break;
			}
			case EAshlarChoiceKind::Radio:
			{
				const FVector2f Center(8.f, 8.f);
				if (bChecked)
				{
					AshlarPaint::Circle(Out, LayerId, Geometry, Center, 8.f, L(P.InteractiveAccentDefault), L(P.BorderAccent), 1.f);
					AshlarPaint::Circle(Out, LayerId + 1, Geometry, Center, 3.f, L(P.Foreground));
				}
				else
				{
					AshlarPaint::Circle(Out, LayerId, Geometry, Center, 8.f, L(P.Foreground), L(P.BorderInteractive), 1.f);
					if (bHover)
					{
						AshlarPaint::Circle(Out, LayerId + 1, Geometry, Center, 3.f, L(P.BorderInteractive));
					}
				}
				break;
			}
			case EAshlarChoiceKind::Switch:
			{
				// Track: radius-full, sunk + border-default; checked: accent + border-accent. Thumb
				// is a 10px foreground circle sliding 12px with cubic-bezier(.4,0,.2,1) over 150 ms.
				const double Now = FSlateApplication::Get().GetCurrentTime();
				if (bChecked != LastChecked)
				{
					LastChecked = bChecked;
					AnimStart = Now;
					AnimFrom = SwitchT;
				}
				const float Target = bChecked ? 1.f : 0.f;
				const float Progress = AnimStart < 0.0 ? 1.f : FMath::Clamp(static_cast<float>((Now - AnimStart) / 0.15), 0.f, 1.f);
				SwitchT = FMath::Lerp(AnimFrom, Target, AshlarPaint::EaseStandard(Progress));

				const FVector2f TrackSize(30.f, 18.f);
				const FLinearColor Off = L(P.HighlightStrong);
				const FLinearColor On = L(P.InteractiveAccentDefault);
				AshlarPaint::RoundedBox(Out, LayerId, Geometry, FVector2f::ZeroVector, TrackSize, FMath::Lerp(Off, On, SwitchT), 9.f,
					bChecked ? L(P.BorderAccent) : L(bHover ? P.BorderInteractive : P.BorderDefault), 1.f);
				const FVector2f ThumbCenter(9.f + 12.f * SwitchT, 9.f);
				AshlarPaint::ShadowSmall(Out, LayerId + 1, Geometry, ThumbCenter - FVector2f(6.f), FVector2f(12.f), 6.f);
				AshlarPaint::Circle(Out, LayerId + 2, Geometry, ThumbCenter, 6.f, bChecked ? L(P.TextAccentPrimary) : L(P.Foreground));
				break;
			}
			}
			return LayerId + 2;
		}

	private:
		EAshlarChoiceKind Kind = EAshlarChoiceKind::CheckBox;
		TAttribute<bool> Checked;
		TAttribute<bool> Hovered;
		mutable bool LastChecked = false;
		mutable double AnimStart = -1.0;
		mutable float AnimFrom = 0.f;
		mutable float SwitchT = 0.f;
	};

	/** Clickable row: indicator, label, optional description. */
	class SRow : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SRow) {}
			SLATE_ARGUMENT(EAshlarChoiceKind, Kind)
			SLATE_ARGUMENT(FAshlarChoiceItem, Item)
			SLATE_ATTRIBUTE(bool, Checked)
			SLATE_EVENT(FSimpleDelegate, OnToggled)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			OnToggled = InArgs._OnToggled;
			SetEnabled(!InArgs._Item.bDisabled);

			ChildSlot
			.Padding(0.f, 2.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Top)
				.Padding(0.f, 3.f, AshlarTokens::SpaceS, 0.f)
				[
					SNew(SIndicator)
					.Kind(InArgs._Kind)
					.Checked(InArgs._Checked)
					.Hovered_Lambda([this]() { return IsHovered(); })
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(Label, SAshlarWrapTextBlock)
						.Text(InArgs._Item.Label)
						.Font(FAshlarStyle::Font(EAshlarText::Body))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
						.AutoWrapText(true)
						// An item with only a description lines it up with its control.
						.Visibility_Lambda([this]() { return Label->GetText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SAssignNew(Description, SAshlarWrapTextBlock)
						.Text(InArgs._Item.Description)
						.Font(FAshlarStyle::Font(EAshlarText::BodySm))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
						.AutoWrapText(true)
						.Visibility_Lambda([this]() { return Description->GetText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
					]
				]
			];
		}

		void Update(const FAshlarChoiceItem& Item)
		{
			Label->SetText(Item.Label);
			Description->SetText(Item.Description);
			SetEnabled(!Item.bDisabled);
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() == EKeys::LeftMouseButton && IsHovered() && IsEnabled())
			{
				OnToggled.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return FCursorReply::Cursor(IsEnabled() ? EMouseCursor::Hand : EMouseCursor::Default);
		}

	private:
		TSharedPtr<STextBlock> Label;
		TSharedPtr<STextBlock> Description;
		FSimpleDelegate OnToggled;
	};
}

void SAshlarChoiceGroup::Construct(const FArguments& InArgs)
{
	Kind = InArgs._Kind;
	Variant = InArgs._Variant;
	Items = InArgs._Items;
	Selected = InArgs._Selected;
	OnChanged = InArgs._OnChanged;
	if (Kind == EAshlarChoiceKind::Radio && Selected.Num() > 1)
	{
		Selected.SetNum(1);
	}

	ChildSlot
	[
		SNew(SAshlarPanel)
		.Fill_Lambda([this]()
		{
			FLinearColor F, B;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, F, B);
			return Variant == EAshlarSurfaceVariant::Sunk ? FAshlarStyle::Color(&FAshlarPalette::Sunk) : (Variant == EAshlarSurfaceVariant::Card ? FLinearColor::Transparent : F);
		})
		.Border_Lambda([this]()
		{
			FLinearColor F, B;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, F, B);
			return B;
		})
		.Radius(AshlarTokens::RadiusXl)
		.Padding_Lambda([this]() { return Variant == EAshlarSurfaceVariant::Clear ? FMargin(0.f) : FMargin(AshlarTokens::SpaceM); })
		[
			SAssignNew(Rows, SVerticalBox)
		]
	];

	RebuildRows();
}

void SAshlarChoiceGroup::RebuildRows()
{
	Rows->ClearChildren();
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		const FString Value = Items[Index].Value;
		Rows->AddSlot()
		.AutoHeight()
		.Padding(0.f, Index == 0 ? 0.f : AshlarTokens::SpaceXs, 0.f, 0.f)
		[
			SNew(AshlarChoice::SRow)
			.Kind(Kind)
			.Item(Items[Index])
			.Checked_Lambda([this, Value]() { return Selected.Contains(Value); })
			.OnToggled(FSimpleDelegate::CreateSPLambda(this, [this, Value]() { Toggle(Value); }))
		];
	}
}

void SAshlarChoiceGroup::SetItems(const TArray<FAshlarChoiceItem>& InItems)
{
	if (Items == InItems)
	{
		return;
	}
	bool bSameShape = Items.Num() == InItems.Num();
	for (int32 Index = 0; bSameShape && Index < Items.Num(); ++Index)
	{
		bSameShape = Items[Index].Value == InItems[Index].Value;
	}
	Items = InItems;
	if (!bSameShape)
	{
		RebuildRows();
		return;
	}
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		StaticCastSharedRef<AshlarChoice::SRow>(Rows->GetChildren()->GetChildAt(Index))->Update(Items[Index]);
	}
}

void SAshlarChoiceGroup::SetSelected(const TArray<FString>& InSelected)
{
	Selected = InSelected;
	if (Kind == EAshlarChoiceKind::Radio && Selected.Num() > 1)
	{
		Selected.SetNum(1);
	}
}

void SAshlarChoiceGroup::Toggle(const FString& Value)
{
	if (Kind == EAshlarChoiceKind::Radio)
	{
		if (Selected.Num() == 1 && Selected[0] == Value)
		{
			return;
		}
		Selected = { Value };
	}
	else if (Selected.Contains(Value))
	{
		Selected.Remove(Value);
	}
	else
	{
		Selected.Add(Value);
	}
	OnChanged.ExecuteIfBound(Selected);
}
