// The grid of react-ui's card blocks (CardBlockLayout with smallCardBlock / mediumCardBlock
// scss): rows of up to two or three equal-width cards, every card in a row as tall as the
// tallest, and container breakpoints by the grid's own width: at 768px or less the cards flow
// in two columns (an odd last card spans both), at 480px or less in one.
#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "SlotBase.h"
#include "Widgets/SPanel.h"

namespace AshlarCardGrid
{
	/** react-ui container breakpoints: 48rem and 30rem. */
	inline constexpr float TwoColumnWidth = 768.f;
	inline constexpr float OneColumnWidth = 480.f;

	/** react-ui getRowConfiguration: cards per row, never ending on a lonely card when it can be avoided. */
	ASHLARRUNTIME_API TArray<int32> RowConfiguration(int32 Count, int32 MaxPerRow);

	/** One placed cell: its row, first column and the number of columns it spans out of Columns. */
	struct FCell
	{
		int32 Row = 0;
		int32 Column = 0;
		int32 Span = 1;
		int32 Columns = 1;
	};

	/** Where each of Count cards goes in a grid Width px wide. */
	ASHLARRUNTIME_API TArray<FCell> Layout(int32 Count, int32 MaxPerRow, float Width);
}

class ASHLARRUNTIME_API SAshlarCardGrid : public SPanel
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
	};

	SLATE_BEGIN_ARGS(SAshlarCardGrid) : _MaxPerRow(3), _Gap(12.f)
	{
		_Visibility = EVisibility::SelfHitTestInvisible;
	}
		SLATE_ARGUMENT(int32, MaxPerRow)
		SLATE_ARGUMENT(float, Gap)
	SLATE_END_ARGS()

	SAshlarCardGrid();
	void Construct(const FArguments& InArgs);

	/** Replaces the cards; slots of widgets already present in the same order are kept. */
	void SetItems(TConstArrayView<TSharedRef<SWidget>> Items);
	void SetMaxPerRow(int32 InMaxPerRow);
	void SetGap(float InGap);

	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual FChildren* GetChildren() override { return &Children; }

private:
	/** Cell boxes for a grid Width px wide, and the total height. */
	void Place(float Width, TArray<FVector2f>& OutPositions, TArray<FVector2f>& OutSizes, float& OutHeight) const;

	TPanelChildren<FSlot> Children;
	int32 MaxPerRow = 3;
	float Gap = 12.f;
	/** Width of the last arrangement: the breakpoints and row heights depend on it. */
	mutable float LastWidth = 0.f;
};
