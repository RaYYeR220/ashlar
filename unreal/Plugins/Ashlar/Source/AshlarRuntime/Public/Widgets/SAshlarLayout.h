// Layout primitives: Tabs (tabs.scss), Accordion (accordion.scss), Steps (steps.scss),
// Carousel (carousel.scss) and Modal (modal.scss). Each keeps its children alive across
// property updates: labels and content are replaced in place, keyed by a stable id.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarButton;
class SBox;
class SHorizontalBox;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWidgetSwitcher;

// ---------------------------------------------------------------------------------------------
// Tabs

struct FAshlarTabItem
{
	FString Id;
	FText Label;
	TSharedPtr<SWidget> Content;
};

DECLARE_DELEGATE_OneParam(FOnAshlarTabChanged, const FString& /*Id*/);

class ASHLARRUNTIME_API SAshlarTabs : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarTabs) {}
		SLATE_ARGUMENT(TArray<FAshlarTabItem>, Tabs)
		SLATE_ARGUMENT(FString, ActiveTab)
		SLATE_EVENT(FOnAshlarTabChanged, OnTabChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Adds a tab, or updates label and content of an existing id in place. */
	void SetTab(const FString& Id, const FText& Label, const TSharedPtr<SWidget>& Content);
	void RemoveTab(const FString& Id);
	void SetActiveTab(const FString& Id);
	const FString& GetActiveTab() const { return ActiveTab; }
	int32 Num() const { return Tabs.Num(); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	struct FEntry
	{
		FAshlarTabItem Item;
		TSharedPtr<SWidget> Trigger;
		TSharedPtr<STextBlock> LabelText;
		TSharedPtr<SBox> Body;
	};

	TSharedRef<SWidget> MakeTrigger(FEntry& Entry);
	int32 IndexOf(const FString& Id) const;

	TArray<FEntry> Tabs;
	FString ActiveTab;
	TSharedPtr<SHorizontalBox> Strip;
	TSharedPtr<SWidgetSwitcher> Switcher;
	FOnAshlarTabChanged OnTabChanged;

	// Indicator animation (0.25 s, cubic-bezier(.4,0,.2,1)).
	mutable FVector2f IndicatorFrom = FVector2f::ZeroVector;
	mutable FVector2f IndicatorTo = FVector2f::ZeroVector;
	mutable FVector2f IndicatorNow = FVector2f::ZeroVector;
	mutable double IndicatorStart = -1.0;
	mutable bool bIndicatorPlaced = false;
};

// ---------------------------------------------------------------------------------------------
// Accordion

struct FAshlarAccordionItem
{
	FString Id;
	FText Title;
	TSharedPtr<SWidget> Content;
};

/** The user opened or closed an item (not fired for SetOpen). */
DECLARE_DELEGATE_TwoParams(FOnAshlarAccordionToggled, const FString& /*Id*/, bool /*bOpen*/);

class ASHLARRUNTIME_API SAshlarAccordion : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarAccordion) : _Variant(EAshlarSurfaceVariant::Clear), _AllowMultiple(false) {}
		SLATE_ARGUMENT(TArray<FAshlarAccordionItem>, Items)
		SLATE_ARGUMENT(TArray<FString>, Open)
		SLATE_ARGUMENT(EAshlarSurfaceVariant, Variant)
		SLATE_ARGUMENT(bool, AllowMultiple)
		SLATE_EVENT(FOnAshlarAccordionToggled, OnToggled)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Adds an item, or updates title and content of an existing id in place. */
	void SetItem(const FString& Id, const FText& Title, const TSharedPtr<SWidget>& Content);
	void SetOpen(const FString& Id, bool bOpen);
	bool IsOpen(const FString& Id) const { return OpenIds.Contains(Id); }
	void RemoveItem(const FString& Id);
	int32 Num() const { return Entries.Num(); }

private:
	struct FEntry
	{
		FAshlarAccordionItem Item;
		TSharedPtr<STextBlock> TitleText;
		TSharedPtr<SBox> Body;
		TSharedPtr<class SAshlarCollapsible> Collapsible;
		TSharedPtr<SWidget> Row;
		TSharedPtr<SWidget> Divider;
	};

	void AddEntry(const FAshlarAccordionItem& Item);

	TArray<FEntry> Entries;
	TSet<FString> OpenIds;
	EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Clear;
	bool bAllowMultiple = false;
	TSharedPtr<SVerticalBox> List;
	FOnAshlarAccordionToggled OnToggled;
};

// ---------------------------------------------------------------------------------------------
// Steps

struct FAshlarStepItem
{
	FText Title;
	FText Details;
};

class ASHLARRUNTIME_API SAshlarSteps : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSteps) {}
		SLATE_ARGUMENT(TArray<FAshlarStepItem>, Steps)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Updates texts in place; appends or trims rows when the count changes. */
	void SetSteps(const TArray<FAshlarStepItem>& InSteps);

private:
	TSharedPtr<SVerticalBox> List;
	TArray<TSharedPtr<class SAshlarStepRow>> Rows;
};

// ---------------------------------------------------------------------------------------------
// Carousel

class ASHLARRUNTIME_API SAshlarCarousel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCarousel) : _FadeColor(&FAshlarPalette::Foreground), _CardWidth(280.f), _Variant(EAshlarSurfaceVariant::Card) {}
		SLATE_ARGUMENT(TArray<TSharedRef<SWidget>>, Items)
		/** Surface the carousel sits on; the edge fades blend into it. */
		SLATE_ARGUMENT(FAshlarColorToken, FadeColor)
		SLATE_ARGUMENT(float, CardWidth)
		SLATE_ARGUMENT(EAshlarSurfaceVariant, Variant)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void AddItem(const TSharedRef<SWidget>& Content);
	void ClearItems();
	int32 Num() const { return Count; }
	void SetVariant(EAshlarSurfaceVariant InVariant) { Variant = InVariant; }
	/** Smoothly scrolls one card left (-1) or right (+1). */
	void ScrollBy(int32 Direction);

private:
	EActiveTimerReturnType AnimateScroll(double, float);
	bool CanScroll(int32 Direction) const;

	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SHorizontalBox> Track;
	float CardWidth = 280.f;
	EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Card;
	FAshlarColorToken FadeColor = &FAshlarPalette::Foreground;
	int32 Count = 0;
	float ScrollFrom = 0.f;
	float ScrollTo = 0.f;
	double ScrollStart = -1.0;
};

// ---------------------------------------------------------------------------------------------
// Modal

enum class EAshlarModalSize : uint8
{
	Small,
	Medium,
	Large,
};

class ASHLARRUNTIME_API SAshlarModal : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarModal) : _Size(EAshlarModalSize::Medium), _Open(true) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_ARGUMENT(EAshlarModalSize, Size)
		SLATE_ARGUMENT(bool, Open)
		SLATE_EVENT(FSimpleDelegate, OnClosed)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Opens or closes with the fade/slide from modal.scss; collapsed when closed. */
	void SetOpen(bool bOpen);
	bool IsOpen() const { return bIsOpen; }
	void SetTitle(TAttribute<FText> InTitle);
	void SetContent(const TSharedRef<SWidget>& InContent);
	void SetSize(EAshlarModalSize InSize);

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	float Progress() const;
	void Close();

	bool bIsOpen = true;
	double ToggleTime = -1.0;
	EAshlarModalSize Size = EAshlarModalSize::Medium;
	TSharedPtr<SBox> PanelBox;
	TSharedPtr<SBox> Body;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<SWidget> Panel;
	FSimpleDelegate OnClosed;
};
