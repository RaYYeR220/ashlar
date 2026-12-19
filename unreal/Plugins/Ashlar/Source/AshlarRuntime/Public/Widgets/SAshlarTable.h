// Data table (react-ui Table): a header row over striped body rows with content-aware column
// widths. Numbers are right-aligned and never cut; text columns share the free space and end in
// an ellipsis (full text on hover) down to a minimum width; element columns (tags, buttons) are
// as wide as their content. When the columns' minimum widths do not fit, the table scrolls
// sideways with react-ui's scroll buttons instead of squeezing further.
#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "SlotBase.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SPanel.h"

class SScrollBox;

enum class EAshlarTableColumn : uint8
{
	/** Shares the free space; cut with an ellipsis down to its minimum width. */
	Text,
	/** Right-aligned and never cut. */
	Number,
	/** Element cells (tags, buttons): as wide as their content, never cut. */
	Content,
};

/** How much room a column wants, padding included. */
struct FAshlarTableColumnSize
{
	/** Its widest cell or header on one line. */
	float Natural = 0.f;
	/** The narrowest it may get. */
	float Min = 0.f;
	/** Takes a share of the free space and gives it back first when space is short. */
	bool bFlexible = false;
};

namespace AshlarTable
{
	/** A text column is not cut below this (or below its header, if that is wider). */
	inline constexpr float MinTextColumnWidth = 120.f;

	ASHLARRUNTIME_API FAshlarTableColumnSize MeasureColumn(EAshlarTableColumn Kind, float HeaderWidth, float WidestCell, float HorizontalPadding);

	/**
	 * Widths for `Available` px. When every column fits at its natural width the free space goes
	 * to the text columns (to all columns when there are none); when only the minimums fit, text
	 * columns shrink toward their minimum in proportion to what they would lose; otherwise every
	 * column is at its minimum and the sum is wider than `Available` (the table scrolls).
	 */
	ASHLARRUNTIME_API TArray<float> ColumnWidths(TConstArrayView<FAshlarTableColumnSize> Columns, float Available);
}

/** The grid: cells placed in columns sized by AshlarTable::ColumnWidths, with striped rows. */
class ASHLARRUNTIME_API SAshlarTableGrid : public SPanel
{
public:
	class FSlot : public TSlotBase<FSlot>
	{
	public:
		SLATE_SLOT_BEGIN_ARGS(FSlot, TSlotBase<FSlot>)
		SLATE_SLOT_END_ARGS()

		void Construct(const FChildren& SlotOwner, FSlotArguments&& InArgs)
		{
			TSlotBase<FSlot>::Construct(SlotOwner, MoveTemp(InArgs));
		}

		int32 Row = 0;
		int32 Column = 0;
	};

	SLATE_BEGIN_ARGS(SAshlarTableGrid) {}
	SLATE_END_ARGS()

	SAshlarTableGrid();
	void Construct(const FArguments& InArgs);

	/** Replaces the table. `Cells` are row-major and row 0 is the header; `Kinds` has one entry per column. */
	void SetTable(TConstArrayView<EAshlarTableColumn> InKinds, int32 InRows, TConstArrayView<TSharedRef<SWidget>> Cells);
	/** Radius of the frame the grid sits in, so the last row's stripe follows its corners. */
	void SetCornerRadius(float InRadius) { CornerRadius = InRadius; }

	int32 NumColumns() const { return Kinds.Num(); }
	/** Column sizes measured from the cells' desired sizes. */
	TArray<FAshlarTableColumnSize> MeasureColumns() const;
	/** Left edge of each column as last arranged. */
	TArray<float> GetColumnOffsets() const;

	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual FChildren* GetChildren() override { return &Children; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** Cell padding (react-ui: space-m on every side). */
	static constexpr float Padding = 12.f;

private:
	TArray<float> RowHeights() const;

	TPanelChildren<FSlot> Children;
	TArray<EAshlarTableColumn> Kinds;
	int32 NumRows = 0;
	float CornerRadius = 0.f;
	mutable TArray<float> LastWidths;
};

/** The grid in a sideways scroller, with buttons to step a column left or right when it overflows. */
class ASHLARRUNTIME_API SAshlarTable : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarTable) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetTable(TConstArrayView<EAshlarTableColumn> Kinds, int32 Rows, TConstArrayView<TSharedRef<SWidget>> Cells);
	void SetCornerRadius(float Radius) { Grid->SetCornerRadius(Radius); }

	/** Scrolls one column toward Direction (-1 left, 1 right). */
	void ScrollColumns(int32 Direction);
	bool CanScroll(int32 Direction) const;

	TSharedRef<SAshlarTableGrid> GetGrid() const { return Grid.ToSharedRef(); }

private:
	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SAshlarTableGrid> Grid;
};
