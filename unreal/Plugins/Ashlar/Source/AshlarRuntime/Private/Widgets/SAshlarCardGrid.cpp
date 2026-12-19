#include "Widgets/SAshlarCardGrid.h"

#include "Layout/ArrangedChildren.h"

namespace AshlarCardGrid
{
	TArray<int32> RowConfiguration(int32 Count, int32 MaxPerRow)
	{
		TArray<int32> Rows;
		if (Count <= 0)
		{
			return Rows;
		}
		if (Count == 1)
		{
			Rows.Add(1);
			return Rows;
		}
		if (MaxPerRow <= 2)
		{
			for (int32 Left = Count; Left > 0; Left -= 2)
			{
				Rows.Add(FMath::Min(2, Left));
			}
			return Rows;
		}
		if (Count % 3 == 0)
		{
			Rows.Init(3, Count / 3);
		}
		else if (Count % 3 == 2)
		{
			Rows.Init(3, Count / 3);
			Rows.Insert(2, FMath::DivideAndRoundUp(Rows.Num(), 2));
		}
		else
		{
			Rows.Init(3, (Count - 4) / 3);
			Rows.Add(2);
			Rows.Add(2);
		}
		return Rows;
	}

	TArray<FCell> Layout(int32 Count, int32 MaxPerRow, float Width)
	{
		TArray<FCell> Cells;
		if (Width > TwoColumnWidth)
		{
			int32 Row = 0;
			for (const int32 InRow : RowConfiguration(Count, MaxPerRow))
			{
				for (int32 Column = 0; Column < InRow; ++Column)
				{
					Cells.Add({ Row, Column, 1, InRow });
				}
				++Row;
			}
			return Cells;
		}
		const int32 Columns = Width > OneColumnWidth ? 2 : 1;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const bool bLastOdd = Columns == 2 && Index == Count - 1 && Count % 2 == 1;
			Cells.Add({ Index / Columns, Index % Columns, bLastOdd ? 2 : 1, Columns });
		}
		return Cells;
	}
}

SAshlarCardGrid::SAshlarCardGrid()
	: Children(this)
{
	SetCanTick(false);
	bCanSupportFocus = false;
}

void SAshlarCardGrid::Construct(const FArguments& InArgs)
{
	MaxPerRow = InArgs._MaxPerRow;
	Gap = InArgs._Gap;
}

void SAshlarCardGrid::SetItems(TConstArrayView<TSharedRef<SWidget>> Items)
{
	int32 Keep = 0;
	while (Keep < Items.Num() && Keep < Children.Num() && Children[Keep].GetWidget() == Items[Keep])
	{
		++Keep;
	}
	while (Children.Num() > Keep)
	{
		Children.RemoveAt(Children.Num() - 1);
	}
	for (int32 Index = Keep; Index < Items.Num(); ++Index)
	{
		FSlot::FSlotArguments Arguments(MakeUnique<FSlot>());
		Arguments[Items[Index]];
		Children.AddSlot(MoveTemp(Arguments));
	}
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder);
}

void SAshlarCardGrid::SetMaxPerRow(int32 InMaxPerRow)
{
	if (MaxPerRow != InMaxPerRow)
	{
		MaxPerRow = InMaxPerRow;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarCardGrid::SetGap(float InGap)
{
	if (Gap != InGap)
	{
		Gap = InGap;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarCardGrid::Place(float Width, TArray<FVector2f>& OutPositions, TArray<FVector2f>& OutSizes, float& OutHeight) const
{
	const TArray<AshlarCardGrid::FCell> Cells = AshlarCardGrid::Layout(Children.Num(), MaxPerRow, Width);

	// Rows stretch: every card in a row is as tall as the tallest (align-items: stretch).
	TArray<float> RowHeights;
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		const AshlarCardGrid::FCell& Cell = Cells[Index];
		if (RowHeights.Num() <= Cell.Row)
		{
			RowHeights.SetNumZeroed(Cell.Row + 1);
		}
		RowHeights[Cell.Row] = FMath::Max(RowHeights[Cell.Row], static_cast<float>(Children[Index].GetWidget()->GetDesiredSize().Y));
	}
	TArray<float> RowTops;
	float Y = 0.f;
	for (int32 Row = 0; Row < RowHeights.Num(); ++Row)
	{
		RowTops.Add(Y);
		Y += RowHeights[Row] + (Row + 1 < RowHeights.Num() ? Gap : 0.f);
	}
	OutHeight = Y;

	OutPositions.Reset();
	OutSizes.Reset();
	for (const AshlarCardGrid::FCell& Cell : Cells)
	{
		const float ColumnWidth = FMath::Max(0.f, (Width - Gap * (Cell.Columns - 1)) / Cell.Columns);
		OutPositions.Add(FVector2f(Cell.Column * (ColumnWidth + Gap), RowTops[Cell.Row]));
		OutSizes.Add(FVector2f(ColumnWidth * Cell.Span + Gap * (Cell.Span - 1), RowHeights[Cell.Row]));
	}
}

FVector2D SAshlarCardGrid::ComputeDesiredSize(float) const
{
	float Widest = 0.f;
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		Widest = FMath::Max(Widest, static_cast<float>(Children[Index].GetWidget()->GetDesiredSize().X));
	}
	TArray<FVector2f> Positions, Sizes;
	float Height = 0.f;
	// Before the first arrangement the width is unknown: assume the full row layout.
	Place(LastWidth > 0.f ? LastWidth : AshlarCardGrid::TwoColumnWidth + 1.f, Positions, Sizes, Height);
	return FVector2D(Widest, Height);
}

void SAshlarCardGrid::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	LastWidth = AllottedGeometry.GetLocalSize().X;
	TArray<FVector2f> Positions, Sizes;
	float Height = 0.f;
	Place(LastWidth, Positions, Sizes, Height);
	for (int32 Index = 0; Index < Children.Num() && Index < Positions.Num(); ++Index)
	{
		ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(Children[Index].GetWidget(), Positions[Index], Sizes[Index]));
	}
}
