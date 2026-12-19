// Calendar and DatePicker (calendar.scss, datePicker.scss): single day or range selection,
// painted as one leaf widget so a month redraw costs nothing.
#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"

class SMenuAnchor;

enum class EAshlarDateMode : uint8
{
	Single,
	Range,
};

struct FAshlarDateSelection
{
	TOptional<FDateTime> Start;
	/** Range mode only. */
	TOptional<FDateTime> End;

	bool operator==(const FAshlarDateSelection& Other) const { return Start == Other.Start && End == Other.End; }
	bool IsEmpty() const { return !Start.IsSet(); }
};

DECLARE_DELEGATE_OneParam(FOnAshlarDateChanged, const FAshlarDateSelection& /*Selection*/);

class ASHLARRUNTIME_API SAshlarCalendar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCalendar) : _Mode(EAshlarDateMode::Single) {}
		SLATE_ARGUMENT(EAshlarDateMode, Mode)
		SLATE_ARGUMENT(FAshlarDateSelection, Selection)
		/** Defaults to the local date. */
		SLATE_ARGUMENT(TOptional<FDateTime>, Today)
		SLATE_EVENT(FOnAshlarDateChanged, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMode(EAshlarDateMode InMode);
	void SetSelection(const FAshlarDateSelection& InSelection);
	const FAshlarDateSelection& GetSelection() const { return Selection; }
	void ShowMonth(int32 Year, int32 Month);

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

	static FString FormatDate(const FDateTime& Date);
	static FString FormatSelection(const FAshlarDateSelection& Selection, EAshlarDateMode Mode);

private:
	enum class EHit : uint8 { None, Prev, Next, Day };
	EHit HitTest(const FVector2f& Local, int32& OutDay) const;
	FDateTime CellDate(int32 Cell) const;
	void Pick(const FDateTime& Date);

	EAshlarDateMode Mode = EAshlarDateMode::Single;
	FAshlarDateSelection Selection;
	FDateTime Today;
	int32 ShownYear = 2026;
	int32 ShownMonth = 1;
	int32 HoverCell = INDEX_NONE;
	EHit HoverHit = EHit::None;
	FOnAshlarDateChanged OnChanged;
};

class ASHLARRUNTIME_API SAshlarDatePicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarDatePicker) : _Mode(EAshlarDateMode::Single) {}
		SLATE_ARGUMENT(EAshlarDateMode, Mode)
		SLATE_ARGUMENT(FAshlarDateSelection, Selection)
		SLATE_ARGUMENT(FText, Placeholder)
		SLATE_EVENT(FOnAshlarDateChanged, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMode(EAshlarDateMode InMode);
	void SetSelection(const FAshlarDateSelection& InSelection);
	void SetPlaceholder(const FText& InPlaceholder) { Placeholder = InPlaceholder; }
	const FAshlarDateSelection& GetSelection() const;
	bool IsOpen() const;
	void SetOpen(bool bOpen);

private:
	void HandleCalendarChanged(const FAshlarDateSelection& InSelection);

	EAshlarDateMode Mode = EAshlarDateMode::Single;
	FText Placeholder;
	TSharedPtr<SAshlarCalendar> Calendar;
	TSharedPtr<SMenuAnchor> Anchor;
	FOnAshlarDateChanged OnChanged;
};
