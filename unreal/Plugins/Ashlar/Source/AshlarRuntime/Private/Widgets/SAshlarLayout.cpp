#include "Widgets/SAshlarLayout.h"

#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarPaint.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

namespace AshlarLayout
{
	/** Click target with hover tracking and a hand cursor. */
	class SClickable : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SClickable) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
			SLATE_EVENT(FSimpleDelegate, OnClicked)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			OnClicked = InArgs._OnClicked;
			ChildSlot[InArgs._Content.Widget];
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() == EKeys::LeftMouseButton && IsHovered())
			{
				OnClicked.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			return FCursorReply::Cursor(EMouseCursor::Hand);
		}

	private:
		FSimpleDelegate OnClicked;
	};

	/** 40px fades in the surface color at scrollable edges (carousel.scss masks). */
	class SEdgeFade : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SEdgeFade) {}
			SLATE_ATTRIBUTE(bool, Left)
			SLATE_ATTRIBUTE(bool, Right)
			SLATE_ARGUMENT(FAshlarColorToken, Color)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Left = InArgs._Left;
			Right = InArgs._Right;
			Color = InArgs._Color;
			SetVisibility(EVisibility::HitTestInvisible);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 LayerId, const FWidgetStyle& Style, bool) const override
		{
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			const FLinearColor Edge = FAshlarStyle::Color(Color) * Style.GetColorAndOpacityTint();
			const FLinearColor Clear = AshlarPaint::WithAlpha(Edge, 0.f);
			const float Fade = 40.f;
			if (Left.Get())
			{
				AshlarPaint::Triangles(Out, LayerId, Geometry, { { 0.f, 0.f }, { 0.f, Size.Y }, { Fade, 0.f }, { Fade, Size.Y } }, { Edge, Edge, Clear, Clear }, { 0, 1, 2, 1, 3, 2 });
			}
			if (Right.Get())
			{
				AshlarPaint::Triangles(Out, LayerId, Geometry, { { Size.X - Fade, 0.f }, { Size.X - Fade, Size.Y }, { Size.X, 0.f }, { Size.X, Size.Y } }, { Clear, Clear, Edge, Edge }, { 0, 1, 2, 1, 3, 2 });
			}
			return LayerId;
		}

	private:
		TAttribute<bool> Left;
		TAttribute<bool> Right;
		FAshlarColorToken Color = &FAshlarPalette::Foreground;
	};

	static double Now()
	{
		return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
	}
}

// ---------------------------------------------------------------------------------------------
// Tabs

void SAshlarTabs::Construct(const FArguments& InArgs)
{
	OnTabChanged = InArgs._OnTabChanged;

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(Strip, SHorizontalBox)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, AshlarTokens::SpaceL, 0.f, 0.f)
		[
			SAssignNew(Switcher, SWidgetSwitcher)
		]
	];

	for (const FAshlarTabItem& Tab : InArgs._Tabs)
	{
		SetTab(Tab.Id, Tab.Label, Tab.Content);
	}
	SetActiveTab(InArgs._ActiveTab.IsEmpty() && Tabs.Num() > 0 ? Tabs[0].Item.Id : InArgs._ActiveTab);
}

int32 SAshlarTabs::IndexOf(const FString& Id) const
{
	return Tabs.IndexOfByPredicate([&Id](const FEntry& E) { return E.Item.Id == Id; });
}

TSharedRef<SWidget> SAshlarTabs::MakeTrigger(FEntry& Entry)
{
	const FString Id = Entry.Item.Id;
	TSharedPtr<AshlarLayout::SClickable> Clickable;
	SAssignNew(Clickable, AshlarLayout::SClickable)
	.OnClicked(FSimpleDelegate::CreateSPLambda(this, [this, Id]() { SetActiveTab(Id); }))
	[
		SNew(SBox)
		.Padding(0.f, AshlarTokens::SpaceS)
		[
			SAssignNew(Entry.LabelText, STextBlock)
			.Text(Entry.Item.Label)
			.Font_Lambda([this, Id]() { return FAshlarStyle::Font(ActiveTab == Id ? EAshlarText::LabelHeavy : EAshlarText::Label); })
		]
	];
	const TWeakPtr<AshlarLayout::SClickable> Weak = Clickable;
	Entry.LabelText->SetColorAndOpacity(TAttribute<FSlateColor>::CreateSPLambda(this, [this, Id, Weak]()
	{
		const TSharedPtr<AshlarLayout::SClickable> Pinned = Weak.Pin();
		const bool bHot = ActiveTab == Id || (Pinned.IsValid() && Pinned->IsHovered());
		return FSlateColor(FAshlarStyle::Color(bHot ? &FAshlarPalette::TextNeutralPrimary : &FAshlarPalette::TextNeutralSecondary));
	}));
	return Clickable.ToSharedRef();
}

void SAshlarTabs::SetTab(const FString& Id, const FText& Label, const TSharedPtr<SWidget>& Content)
{
	const int32 Existing = IndexOf(Id);
	if (Existing != INDEX_NONE)
	{
		FEntry& Entry = Tabs[Existing];
		if (!Entry.Item.Label.EqualTo(Label))
		{
			Entry.Item.Label = Label;
			Entry.LabelText->SetText(Label);
		}
		if (Content.IsValid() && Content != Entry.Item.Content)
		{
			Entry.Item.Content = Content;
			Entry.Body->SetContent(Content.ToSharedRef());
		}
		return;
	}

	FEntry& Entry = Tabs.AddDefaulted_GetRef();
	Entry.Item = { Id, Label, Content };
	Entry.Trigger = MakeTrigger(Entry);
	SAssignNew(Entry.Body, SBox)[Content.IsValid() ? Content.ToSharedRef() : SNullWidget::NullWidget];

	Strip->AddSlot()
	.AutoWidth()
	.Padding(Tabs.Num() == 1 ? 0.f : AshlarTokens::SpaceL, 0.f, 0.f, 0.f)
	[
		Entry.Trigger.ToSharedRef()
	];
	Switcher->AddSlot()[Entry.Body.ToSharedRef()];
	if (ActiveTab.IsEmpty())
	{
		SetActiveTab(Id);
	}
}

void SAshlarTabs::RemoveTab(const FString& Id)
{
	const int32 Index = IndexOf(Id);
	if (Index == INDEX_NONE)
	{
		return;
	}
	Strip->RemoveSlot(Tabs[Index].Trigger.ToSharedRef());
	Switcher->RemoveSlot(Tabs[Index].Body.ToSharedRef());
	Tabs.RemoveAt(Index);
	if (ActiveTab == Id)
	{
		ActiveTab.Reset();
		SetActiveTab(Tabs.Num() > 0 ? Tabs[0].Item.Id : FString());
	}
}

void SAshlarTabs::SetActiveTab(const FString& Id)
{
	const int32 Index = IndexOf(Id);
	if (Index == INDEX_NONE || ActiveTab == Id)
	{
		return;
	}
	const bool bFirst = ActiveTab.IsEmpty();
	ActiveTab = Id;
	Switcher->SetActiveWidget(Tabs[Index].Body.ToSharedRef());
	IndicatorFrom = IndicatorNow;
	IndicatorStart = bFirst ? -1.0 : AshlarLayout::Now();
	if (!bFirst)
	{
		OnTabChanged.ExecuteIfBound(Id);
	}
}

int32 SAshlarTabs::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	// Child rects in paint space (tick-space geometry is in desktop coordinates).
	FArrangedChildren Root(EVisibility::Visible);
	ArrangeChildren(AllottedGeometry, Root);
	if (Root.Num() == 0)
	{
		return Layer;
	}
	FArrangedChildren Column(EVisibility::Visible);
	Root[0].Widget->ArrangeChildren(Root[0].Geometry, Column);
	const FArrangedWidget* StripArranged = Column.GetInternalArray().FindByPredicate([this](const FArrangedWidget& W) { return W.Widget == Strip; });
	if (!StripArranged)
	{
		return Layer;
	}
	const FGeometry& StripGeometry = StripArranged->Geometry;
	const float StripBottom = static_cast<float>(AllottedGeometry.AbsoluteToLocal(StripGeometry.LocalToAbsolute(FVector2D(0.0, StripGeometry.GetLocalSize().Y))).Y);
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;

	// Full-width hairline under the list.
	AshlarPaint::Rect(OutDrawElements, Layer + 1, AllottedGeometry, FVector2f(0.f, StripBottom - 1.f), FVector2f(AllottedGeometry.GetLocalSize().X, 1.f),
		AshlarPaint::WithAlpha(FAshlarStyle::Color(&FAshlarPalette::BorderDefault), Opacity));

	const int32 Active = IndexOf(ActiveTab);
	FArrangedChildren Triggers(EVisibility::Visible);
	Strip->ArrangeChildren(StripGeometry, Triggers);
	const FArrangedWidget* TriggerArranged = Active == INDEX_NONE ? nullptr
		: Triggers.GetInternalArray().FindByPredicate([this, Active](const FArrangedWidget& W) { return W.Widget == Tabs[Active].Trigger; });
	if (TriggerArranged)
	{
		const FGeometry& TriggerGeometry = TriggerArranged->Geometry;
		const FVector2f Left = FVector2f(AllottedGeometry.AbsoluteToLocal(TriggerGeometry.GetAbsolutePosition()));
		const FVector2f Target(Left.X, static_cast<float>(TriggerGeometry.GetLocalSize().X));
		if (Target != IndicatorTo)
		{
			if (!bIndicatorPlaced)
			{
				IndicatorFrom = Target;
				bIndicatorPlaced = Target.Y > 0.f;
			}
			IndicatorTo = Target;
		}
		const float T = IndicatorStart < 0.0 ? 1.f : FMath::Clamp(static_cast<float>((AshlarLayout::Now() - IndicatorStart) / 0.25), 0.f, 1.f);
		IndicatorNow = FMath::Lerp(IndicatorFrom, IndicatorTo, AshlarPaint::EaseStandard(T));
		AshlarPaint::Rect(OutDrawElements, Layer + 2, AllottedGeometry, FVector2f(IndicatorNow.X, StripBottom - 1.5f), FVector2f(IndicatorNow.Y, 1.5f),
			AshlarPaint::WithAlpha(FAshlarStyle::Color(&FAshlarPalette::BorderInteractiveSelected), Opacity));
	}
	return Layer + 2;
}

// ---------------------------------------------------------------------------------------------
// Accordion

/** Reveals its child by animating the desired height (300 ms, cubic-bezier(.87,0,.13,1)). */
class SAshlarCollapsible : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCollapsible) : _Expanded(false) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(bool, Expanded)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		bExpanded = InArgs._Expanded;
		SetClipping(EWidgetClipping::ClipToBounds);
		ChildSlot[InArgs._Content.Widget];
	}

	void SetExpanded(bool bInExpanded)
	{
		if (bExpanded != bInExpanded)
		{
			From = Amount();
			bExpanded = bInExpanded;
			Start = AshlarLayout::Now();
		}
	}

	bool IsExpanded() const { return bExpanded; }

	float Amount() const
	{
		const float Target = bExpanded ? 1.f : 0.f;
		if (Start < 0.0)
		{
			return Target;
		}
		const float T = FMath::Clamp(static_cast<float>((AshlarLayout::Now() - Start) / 0.3), 0.f, 1.f);
		return FMath::Lerp(From, Target, AshlarPaint::CubicBezier(0.87f, 0.f, 0.13f, 1.f, T));
	}

	virtual FVector2D ComputeDesiredSize(float Scale) const override
	{
		const FVector2D Child = SCompoundWidget::ComputeDesiredSize(Scale);
		return FVector2D(Child.X, Child.Y * Amount());
	}

	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override
	{
		// Lay the child out at full height and let clipping reveal it.
		const FVector2D Child = ChildSlot.GetWidget()->GetDesiredSize();
		ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(ChildSlot.GetWidget(), FVector2D(AllottedGeometry.GetLocalSize().X, Child.Y), FSlateLayoutTransform()));
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
		if (Start >= 0.0 && InCurrentTime - Start < 0.35)
		{
			Invalidate(EInvalidateWidgetReason::Layout);
		}
	}

private:
	bool bExpanded = false;
	float From = 0.f;
	double Start = -1.0;
};

void SAshlarAccordion::Construct(const FArguments& InArgs)
{
	Variant = InArgs._Variant;
	bAllowMultiple = InArgs._AllowMultiple;
	OpenIds = TSet<FString>(InArgs._Open);
	OnToggled = InArgs._OnToggled;

	ChildSlot
	[
		SNew(SAshlarPanel)
		.Fill_Lambda([this]()
		{
			return Variant == EAshlarSurfaceVariant::Sunk ? FAshlarStyle::Color(&FAshlarPalette::HighlightSubtle) : FLinearColor::Transparent;
		})
		.Border_Lambda([this]()
		{
			return Variant == EAshlarSurfaceVariant::Clear ? FLinearColor::Transparent : FAshlarStyle::Color(&FAshlarPalette::BorderDefault);
		})
		.Radius(AshlarTokens::Radius2xl)
		.Padding_Lambda([this]() { return Variant == EAshlarSurfaceVariant::Clear ? FMargin(0.f) : FMargin(14.f, 14.f, 14.f, 0.f); })
		[
			SAssignNew(List, SVerticalBox)
		]
	];

	for (const FAshlarAccordionItem& Item : InArgs._Items)
	{
		AddEntry(Item);
	}
}

void SAshlarAccordion::AddEntry(const FAshlarAccordionItem& Item)
{
	FEntry& Entry = Entries.AddDefaulted_GetRef();
	Entry.Item = Item;
	const FString Id = Item.Id;
	const bool bFirst = Entries.Num() == 1;

	TSharedPtr<SAshlarIcon> Chevron;
	TSharedPtr<AshlarLayout::SClickable> Trigger;
	const TSharedRef<SWidget> Row =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(Trigger, AshlarLayout::SClickable)
			.OnClicked(FSimpleDelegate::CreateSPLambda(this, [this, Id]()
			{
				const bool bOpen = !IsOpen(Id);
				SetOpen(Id, bOpen);
				OnToggled.ExecuteIfBound(Id, bOpen);
			}))
			[
				SNew(SBox)
				.Padding(0.f, bFirst && Variant == EAshlarSurfaceVariant::Clear ? 0.f : AshlarTokens::SpaceL, 0.f, AshlarTokens::SpaceL)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SAssignNew(Entry.TitleText, STextBlock)
						.Text(Item.Title)
						.Font(FAshlarStyle::Font(EAshlarText::Body))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SAssignNew(Chevron, SAshlarIcon)
						.Icon(EAshlarIcon::ChevronDown)
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
						.RenderTransformPivot(FVector2D(0.5f, 0.5f))
					]
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(Entry.Collapsible, SAshlarCollapsible)
			.Expanded(OpenIds.Contains(Id))
			[
				SAssignNew(Entry.Body, SBox)
				.Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceL)
				[
					Item.Content.IsValid() ? Item.Content.ToSharedRef() : SNullWidget::NullWidget
				]
			]
		];

	const TWeakPtr<SAshlarCollapsible> WeakCollapsible = Entry.Collapsible;
	Chevron->SetRenderTransform(TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([WeakCollapsible]() -> TOptional<FSlateRenderTransform>
	{
		const TSharedPtr<SAshlarCollapsible> Pinned = WeakCollapsible.Pin();
		return FSlateRenderTransform(FQuat2f(PI * (Pinned.IsValid() ? Pinned->Amount() : 0.f)));
	}));

	// Divider between items (border-bottom on every item but the last).
	if (Entries.Num() > 1)
	{
		Entry.Divider = SNew(SAshlarSeparator);
		List->AddSlot().AutoHeight()[Entry.Divider.ToSharedRef()];
	}
	Entry.Row = Row;
	List->AddSlot().AutoHeight()[Row];
}

void SAshlarAccordion::RemoveItem(const FString& Id)
{
	const int32 Index = Entries.IndexOfByPredicate([&Id](const FEntry& E) { return E.Item.Id == Id; });
	if (Index == INDEX_NONE)
	{
		return;
	}
	if (Entries[Index].Divider.IsValid())
	{
		List->RemoveSlot(Entries[Index].Divider.ToSharedRef());
	}
	else if (Entries.IsValidIndex(Index + 1) && Entries[Index + 1].Divider.IsValid())
	{
		// The first item has no divider; the next one becomes first.
		List->RemoveSlot(Entries[Index + 1].Divider.ToSharedRef());
		Entries[Index + 1].Divider.Reset();
	}
	List->RemoveSlot(Entries[Index].Row.ToSharedRef());
	OpenIds.Remove(Id);
	Entries.RemoveAt(Index);
}

void SAshlarAccordion::SetItem(const FString& Id, const FText& Title, const TSharedPtr<SWidget>& Content)
{
	FEntry* Entry = Entries.FindByPredicate([&Id](const FEntry& E) { return E.Item.Id == Id; });
	if (!Entry)
	{
		AddEntry({ Id, Title, Content });
		return;
	}
	if (!Entry->Item.Title.EqualTo(Title))
	{
		Entry->Item.Title = Title;
		Entry->TitleText->SetText(Title);
	}
	if (Content.IsValid() && Content != Entry->Item.Content)
	{
		Entry->Item.Content = Content;
		Entry->Body->SetContent(Content.ToSharedRef());
	}
}

void SAshlarAccordion::SetOpen(const FString& Id, bool bOpen)
{
	if (bOpen && !bAllowMultiple)
	{
		for (FEntry& Entry : Entries)
		{
			if (Entry.Item.Id != Id)
			{
				OpenIds.Remove(Entry.Item.Id);
				Entry.Collapsible->SetExpanded(false);
			}
		}
	}
	bOpen ? (void)OpenIds.Add(Id) : (void)OpenIds.Remove(Id);
	for (FEntry& Entry : Entries)
	{
		if (Entry.Item.Id == Id)
		{
			Entry.Collapsible->SetExpanded(bOpen);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Steps

/** One step: numbered bubble, connector to the next step, title and details. */
class SAshlarStepRow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarStepRow) {}
		SLATE_ARGUMENT(int32, Number)
		SLATE_ARGUMENT(FAshlarStepItem, Step)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		ChildSlot
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Top)
			[
				SNew(SBox)
				.WidthOverride(24.f)
				.HeightOverride(24.f)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 0.f, 0.f)
				[
					SAssignNew(NumberText, STextBlock)
					.Text(FText::AsNumber(InArgs._Number))
					.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.Padding(AshlarTokens::SpaceM, 2.f, 0.f, 0.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(TitleText, SAshlarWrapTextBlock)
					.Text(InArgs._Step.Title)
					.Font(FAshlarStyle::Font(EAshlarText::BodyHeavy))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 2.f, 0.f, 0.f)
				[
					SAssignNew(DetailsText, SAshlarWrapTextBlock)
					.Text(InArgs._Step.Details)
					.Font(FAshlarStyle::Font(EAshlarText::Body))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					.AutoWrapText(true)
					.LineHeightPercentage(FAshlarStyle::LineHeightPercentage(EAshlarText::Body))
					.ApplyLineHeightToBottomLine(false)
					.Visibility_Lambda([this]() { return DetailsText->GetText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
				]
			]
		];
	}

	void Update(int32 Number, const FAshlarStepItem& Step)
	{
		NumberText->SetText(FText::AsNumber(Number));
		TitleText->SetText(Step.Title);
		DetailsText->SetText(Step.Details);
	}

	void SetLast(bool bInLast) { bLast = bInLast; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling,
		FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const float Opacity = Style.GetColorAndOpacityTint().A;
		auto L = [Opacity](const FColor& C) { return AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(C), Opacity); };
		const FAshlarPalette& P = FAshlarStyle::Palette();
		if (!bLast)
		{
			// Connector from under the bubble down through the gap to the next bubble.
			AshlarPaint::Rect(Out, LayerId, Geometry, FVector2f(11.5f, 28.f), FVector2f(1.f, Geometry.GetLocalSize().Y + AshlarTokens::SpaceL - 32.f), L(P.BorderInteractive));
		}
		AshlarPaint::Circle(Out, LayerId, Geometry, FVector2f(12.f, 12.f), 12.f, L(P.Elevated), L(P.BorderDefault), 1.f);
		return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, LayerId + 1, Style, bParentEnabled);
	}

private:
	TSharedPtr<STextBlock> NumberText;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<STextBlock> DetailsText;
	bool bLast = false;
};

void SAshlarSteps::Construct(const FArguments& InArgs)
{
	ChildSlot[SAssignNew(List, SVerticalBox)];
	SetSteps(InArgs._Steps);
}

void SAshlarSteps::SetSteps(const TArray<FAshlarStepItem>& InSteps)
{
	while (Rows.Num() > InSteps.Num())
	{
		List->RemoveSlot(Rows.Last().ToSharedRef());
		Rows.Pop();
	}
	for (int32 Index = 0; Index < InSteps.Num(); ++Index)
	{
		if (Rows.IsValidIndex(Index))
		{
			Rows[Index]->Update(Index + 1, InSteps[Index]);
		}
		else
		{
			TSharedRef<SAshlarStepRow> Row = SNew(SAshlarStepRow).Number(Index + 1).Step(InSteps[Index]);
			List->AddSlot().AutoHeight().Padding(0.f, Index == 0 ? 0.f : AshlarTokens::SpaceL, 0.f, 0.f)[Row];
			Rows.Add(Row);
		}
	}
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		Rows[Index]->SetLast(Index == Rows.Num() - 1);
	}
}

// ---------------------------------------------------------------------------------------------
// Carousel

void SAshlarCarousel::Construct(const FArguments& InArgs)
{
	CardWidth = InArgs._CardWidth;
	Variant = InArgs._Variant;
	FadeColor = InArgs._FadeColor ? InArgs._FadeColor : &FAshlarPalette::Foreground;

	auto NavButton = [this](int32 Direction)
	{
		// Secondary icon button on a solid foreground chip so it reads over images.
		return SNew(SAshlarPanel)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
			.Radius(AshlarTokens::RadiusS + 1.f)
			.Shadow(EAshlarShadow::Small)
			.Visibility_Lambda([this, Direction]() { return CanScroll(Direction) ? EVisibility::Visible : EVisibility::Hidden; })
			[
				SNew(SAshlarButton)
				.Variant(EAshlarButtonVariant::Secondary)
				.Size(EAshlarButtonSize::Small)
				.IconOnly(true)
				.Icon(Direction < 0 ? EAshlarIcon::ChevronLeft : EAshlarIcon::ChevronRight)
				.Text(Direction < 0 ? INVTEXT("Previous") : INVTEXT("Next"))
				.OnClicked(FSimpleDelegate::CreateSPLambda(this, [this, Direction]() { ScrollBy(Direction); }))
			];
	};

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SAssignNew(Scroll, SScrollBox)
			.Orientation(Orient_Horizontal)
			.ScrollBarVisibility(EVisibility::Collapsed)
			.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
			+ SScrollBox::Slot()
			[
				SAssignNew(Track, SHorizontalBox)
			]
		]
		+ SOverlay::Slot()
		[
			SNew(AshlarLayout::SEdgeFade)
			.Left_Lambda([this]() { return CanScroll(-1); })
			.Right_Lambda([this]() { return CanScroll(1); })
			.Color(FadeColor)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f)
		[
			NavButton(-1)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f)
		[
			NavButton(1)
		]
	];

	for (const TSharedRef<SWidget>& Item : InArgs._Items)
	{
		AddItem(Item);
	}
}

void SAshlarCarousel::AddItem(const TSharedRef<SWidget>& Content)
{
	Track->AddSlot()
	.AutoWidth()
	.Padding(Count == 0 ? 0.f : AshlarTokens::SpaceM, 0.f, 0.f, 0.f)
	[
		SNew(SBox)
		.WidthOverride(CardWidth)
		[
			SNew(SAshlarPanel)
			.Fill_Lambda([this]() { return FAshlarStyle::Color(Variant == EAshlarSurfaceVariant::Sunk ? &FAshlarPalette::HighlightSubtle : &FAshlarPalette::Foreground); })
			.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
			.Radius(AshlarTokens::Radius2xl)
			.Padding(AshlarTokens::SpaceM)
			[
				Content
			]
		]
	];
	++Count;
}

void SAshlarCarousel::ClearItems()
{
	Track->ClearChildren();
	Count = 0;
}

bool SAshlarCarousel::CanScroll(int32 Direction) const
{
	if (!Scroll.IsValid())
	{
		return false;
	}
	const float Offset = Scroll->GetScrollOffset();
	const float Viewport = static_cast<float>(Scroll->GetTickSpaceGeometry().GetLocalSize().X);
	const float Content = static_cast<float>(Track->GetDesiredSize().X);
	return Direction < 0 ? Offset > 1.f : Offset + Viewport < Content - 1.f;
}

void SAshlarCarousel::ScrollBy(int32 Direction)
{
	ScrollFrom = Scroll->GetScrollOffset();
	const float Step = CardWidth + AshlarTokens::SpaceM;
	const float MaxOffset = FMath::Max(0.f, static_cast<float>(Track->GetDesiredSize().X - Scroll->GetTickSpaceGeometry().GetLocalSize().X));
	ScrollTo = FMath::Clamp(FMath::RoundToFloat((ScrollFrom + Direction * Step) / Step) * Step, 0.f, MaxOffset);
	ScrollStart = AshlarLayout::Now();
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAshlarCarousel::AnimateScroll));
}

EActiveTimerReturnType SAshlarCarousel::AnimateScroll(double, float)
{
	const float T = FMath::Clamp(static_cast<float>((AshlarLayout::Now() - ScrollStart) / 0.35), 0.f, 1.f);
	Scroll->SetScrollOffset(FMath::Lerp(ScrollFrom, ScrollTo, AshlarPaint::EaseStandard(T)));
	return T >= 1.f ? EActiveTimerReturnType::Stop : EActiveTimerReturnType::Continue;
}

// ---------------------------------------------------------------------------------------------
// Modal

namespace AshlarModal
{
	static float Width(EAshlarModalSize Size)
	{
		switch (Size)
		{
		case EAshlarModalSize::Small: return 400.f;
		case EAshlarModalSize::Large: return 720.f;
		default: return 560.f;
		}
	}
}

void SAshlarModal::Construct(const FArguments& InArgs)
{
	bIsOpen = InArgs._Open;
	Size = InArgs._Size;
	OnClosed = InArgs._OnClosed;

	TSharedPtr<AshlarLayout::SClickable> CloseButton;
	SAssignNew(Panel, SAshlarPanel)
	.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
	.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
	.Radius(12.f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(AshlarTokens::SpaceM)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(TitleText, STextBlock)
				.Text(InArgs._Title)
				.Font(FAshlarStyle::Font(EAshlarText::BodyHeavy))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SAssignNew(CloseButton, AshlarLayout::SClickable)
				.OnClicked(FSimpleDelegate::CreateSP(this, &SAshlarModal::Close))
				[
					SNew(SBox)
					.WidthOverride(28.f)
					.HeightOverride(28.f)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SAshlarIcon)
						.Icon(EAshlarIcon::Close)
						.Size(18.f)
						.StrokeWidth(1.75f)
						.Color_Lambda([this]() { return FSlateColor(FAshlarStyle::Color(&FAshlarPalette::TextNeutralSecondary)); })
					]
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SAshlarSeparator)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(Body, SBox)
			.Padding(AshlarTokens::SpaceM)
			[
				InArgs._Content.Widget
			]
		]
	];

	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	.Padding(AshlarTokens::SpaceXl)
	[
		SAssignNew(PanelBox, SBox)
		.WidthOverride(AshlarModal::Width(Size))
		[
			Panel.ToSharedRef()
		]
	];

	SetVisibility(TAttribute<EVisibility>::CreateLambda([this]()
	{
		return bIsOpen || Progress() > 0.f ? EVisibility::Visible : EVisibility::Collapsed;
	}));
	Panel->SetRenderTransform(TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([this]() -> TOptional<FSlateRenderTransform>
	{
		return FSlateRenderTransform(FVector2f(0.f, 12.f * (1.f - Progress())));
	}));
}

float SAshlarModal::Progress() const
{
	const float Target = bIsOpen ? 1.f : 0.f;
	if (ToggleTime < 0.0)
	{
		return Target;
	}
	const float T = FMath::Clamp(static_cast<float>((AshlarLayout::Now() - ToggleTime) / 0.15), 0.f, 1.f);
	const float Eased = AshlarPaint::EaseOutCubic(T);
	return bIsOpen ? Eased : 1.f - Eased;
}

void SAshlarModal::SetOpen(bool bOpen)
{
	if (bIsOpen != bOpen)
	{
		bIsOpen = bOpen;
		ToggleTime = AshlarLayout::Now();
	}
}

void SAshlarModal::Close()
{
	SetOpen(false);
	OnClosed.ExecuteIfBound();
}

void SAshlarModal::SetTitle(TAttribute<FText> InTitle)
{
	TitleText->SetText(MoveTemp(InTitle));
}

void SAshlarModal::SetContent(const TSharedRef<SWidget>& InContent)
{
	Body->SetContent(InContent);
}

void SAshlarModal::SetSize(EAshlarModalSize InSize)
{
	Size = InSize;
	PanelBox->SetWidthOverride(AshlarModal::Width(Size));
}

FReply SAshlarModal::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Clicks on the overlay (outside the panel) dismiss; the overlay always eats the click.
	const FGeometry& PanelGeometry = Panel->GetTickSpaceGeometry();
	if (!PanelGeometry.IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
	{
		Close();
	}
	return FReply::Handled();
}

FReply SAshlarModal::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		Close();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

int32 SAshlarModal::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const float P = Progress();
	FLinearColor Overlay = FAshlarStyle::Color(&FAshlarPalette::Overlay);
	Overlay.A *= P * InWidgetStyle.GetColorAndOpacityTint().A;
	AshlarPaint::Rect(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, FVector2f(AllottedGeometry.GetLocalSize()), Overlay);

	// Panel shadow (0 16px 48px rgba(0,0,0,.2)) under the panel's current rect.
	FArrangedChildren Arranged(EVisibility::Visible);
	ArrangeChildren(AllottedGeometry, Arranged);
	if (Arranged.Num() > 0)
	{
		const FGeometry& PanelGeometry = Arranged[0].Geometry;
		const FVector2f PanelPos = FVector2f(AllottedGeometry.AbsoluteToLocal(PanelGeometry.GetAbsolutePosition())) + FVector2f(0.f, 12.f * (1.f - P));
		const FVector2f PanelSize = FVector2f(PanelGeometry.GetLocalSize());
		AshlarPaint::Shadow(OutDrawElements, LayerId + 1, AllottedGeometry, PanelPos, PanelSize, 12.f, { 16.f, 48.f, 0.f, FLinearColor(0.f, 0.f, 0.f, 0.2f * P) });
	}

	FWidgetStyle Faded = InWidgetStyle;
	Faded.BlendColorAndOpacityTint(FLinearColor(1.f, 1.f, 1.f, P));
	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 2, Faded, bParentEnabled);
}
