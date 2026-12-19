// A flexbox panel: the layout of OpenUI's Stack, Card and Buttons (direction, gap, align,
// justify, wrap). Items can grow (CSS `flex: 1`, basis 0; `flex: auto` in a wrapping row) or
// keep their desired size; in a row that does not fit, items shrink in proportion to their size,
// as CSS flex-shrink does, except content that cannot wrap (icons, buttons, tags).
//
// SetItems keeps every slot whose widget is unchanged, so children keep their state, focus and
// caret when siblings arrive while a stream is running.
#pragma once

#include "CoreMinimal.h"
#include "Layout/Children.h"
#include "SlotBase.h"
#include "Widgets/SPanel.h"

enum class EAshlarFlexDirection : uint8
{
	Column,
	Row,
};

/** Cross-axis placement (CSS align-items). Baseline is laid out as Start. */
enum class EAshlarFlexAlign : uint8
{
	Stretch,
	Start,
	Center,
	End,
	Baseline,
};

/** Main-axis distribution of free space (CSS justify-content). */
enum class EAshlarFlexJustify : uint8
{
	Start,
	Center,
	End,
	Between,
	Around,
	Evenly,
};

struct FAshlarFlexItem
{
	TSharedRef<SWidget> Widget;
	/** 0 keeps the desired size; > 0 shares free main-axis space (CSS flex-grow with basis 0). */
	float Grow = 0.f;
	/**
	 * Whether the item gives up width when a row is too narrow. Items whose content cannot wrap
	 * (icons, buttons, tags) keep theirs, as their CSS min-content width would.
	 */
	bool bShrink = true;
};

class ASHLARRUNTIME_API SAshlarFlex : public SPanel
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

		float Grow = 0.f;
		bool bShrink = true;
	};

	SLATE_BEGIN_ARGS(SAshlarFlex)
		: _Direction(EAshlarFlexDirection::Column)
		, _Gap(12.f)
		, _Align(EAshlarFlexAlign::Stretch)
		, _Justify(EAshlarFlexJustify::Start)
		, _Wrap(false)
	{
		_Visibility = EVisibility::SelfHitTestInvisible;
	}
		SLATE_ARGUMENT(EAshlarFlexDirection, Direction)
		SLATE_ARGUMENT(float, Gap)
		SLATE_ARGUMENT(EAshlarFlexAlign, Align)
		SLATE_ARGUMENT(EAshlarFlexJustify, Justify)
		SLATE_ARGUMENT(bool, Wrap)
	SLATE_END_ARGS()

	SAshlarFlex();
	void Construct(const FArguments& InArgs);

	void SetDirection(EAshlarFlexDirection InDirection);
	void SetGap(float InGap);
	void SetAlign(EAshlarFlexAlign InAlign);
	void SetJustify(EAshlarFlexJustify InJustify);
	void SetWrap(bool bInWrap);

	/** Replaces the items; slots of widgets already present in the same order are kept. */
	void SetItems(TConstArrayView<FAshlarFlexItem> Items);
	int32 NumItems() const { return Children.Num(); }
	TSharedRef<SWidget> GetItem(int32 Index) const { return Children[Index].GetWidget(); }

	virtual void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual FChildren* GetChildren() override { return &Children; }

private:
	struct FLine
	{
		int32 First = 0;
		int32 Count = 0;
		float Main = 0.f;
		float Cross = 0.f;
	};

	void BuildLines(float Width, TArray<int32>& OutVisible, TArray<FLine>& OutLines) const;
	void ArrangeColumn(const FGeometry& AllottedGeometry, const TArray<int32>& Visible, FArrangedChildren& Arranged) const;
	void ArrangeRow(const FGeometry& AllottedGeometry, const TArray<int32>& Visible, const FLine& Line, float CrossOffset,
		float LineCross, FArrangedChildren& Arranged) const;

	TPanelChildren<FSlot> Children;
	EAshlarFlexDirection Direction = EAshlarFlexDirection::Column;
	float Gap = 12.f;
	EAshlarFlexAlign Align = EAshlarFlexAlign::Stretch;
	EAshlarFlexJustify Justify = EAshlarFlexJustify::Start;
	bool bWrap = false;
	/** Width of the last arrangement, so a wrapping row can report how tall it is. */
	mutable float LastWidth = 0.f;
};
