#include "Widgets/SAshlarFlex.h"

#include "Layout/ArrangedChildren.h"

namespace
{
	/** Where the first item starts and the extra space after each item, for free space `Free`. */
	void Distribute(EAshlarFlexJustify Justify, float Free, int32 Count, float& OutStart, float& OutBetween)
	{
		OutStart = 0.f;
		OutBetween = 0.f;
		if (Free <= 0.f || Count <= 0)
		{
			return;
		}
		switch (Justify)
		{
		case EAshlarFlexJustify::Start:
			break;
		case EAshlarFlexJustify::Center:
			OutStart = Free * 0.5f;
			break;
		case EAshlarFlexJustify::End:
			OutStart = Free;
			break;
		case EAshlarFlexJustify::Between:
			OutBetween = Count > 1 ? Free / static_cast<float>(Count - 1) : 0.f;
			break;
		case EAshlarFlexJustify::Around:
			OutBetween = Free / static_cast<float>(Count);
			OutStart = OutBetween * 0.5f;
			break;
		case EAshlarFlexJustify::Evenly:
			OutBetween = Free / static_cast<float>(Count + 1);
			OutStart = OutBetween;
			break;
		}
	}

	/** Cross-axis offset and size of an item in a line `LineCross` long. */
	void PlaceCross(EAshlarFlexAlign Align, float LineCross, float Desired, float& OutOffset, float& OutSize)
	{
		switch (Align)
		{
		case EAshlarFlexAlign::Stretch:
			OutOffset = 0.f;
			OutSize = LineCross;
			break;
		case EAshlarFlexAlign::Center:
			OutSize = FMath::Min(Desired, LineCross);
			OutOffset = (LineCross - OutSize) * 0.5f;
			break;
		case EAshlarFlexAlign::End:
			OutSize = FMath::Min(Desired, LineCross);
			OutOffset = LineCross - OutSize;
			break;
		default:
			OutOffset = 0.f;
			OutSize = FMath::Min(Desired, LineCross);
			break;
		}
	}
}

SAshlarFlex::SAshlarFlex()
	: Children(this)
{
	SetCanTick(false);
	bCanSupportFocus = false;
}

void SAshlarFlex::Construct(const FArguments& InArgs)
{
	Direction = InArgs._Direction;
	Gap = InArgs._Gap;
	Align = InArgs._Align;
	Justify = InArgs._Justify;
	bWrap = InArgs._Wrap;
}

void SAshlarFlex::SetDirection(EAshlarFlexDirection InDirection)
{
	if (Direction != InDirection)
	{
		Direction = InDirection;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarFlex::SetGap(float InGap)
{
	if (Gap != InGap)
	{
		Gap = InGap;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarFlex::SetAlign(EAshlarFlexAlign InAlign)
{
	if (Align != InAlign)
	{
		Align = InAlign;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarFlex::SetJustify(EAshlarFlexJustify InJustify)
{
	if (Justify != InJustify)
	{
		Justify = InJustify;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarFlex::SetWrap(bool bInWrap)
{
	if (bWrap != bInWrap)
	{
		bWrap = bInWrap;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarFlex::SetItems(TConstArrayView<FAshlarFlexItem> Items)
{
	// Keep the common prefix; rebuild the rest. Streams append, so this is usually an append.
	int32 Keep = 0;
	while (Keep < Items.Num() && Keep < Children.Num() && Children[Keep].GetWidget() == Items[Keep].Widget)
	{
		Children[Keep].Grow = Items[Keep].Grow;
		Children[Keep].bShrink = Items[Keep].bShrink;
		++Keep;
	}
	while (Children.Num() > Keep)
	{
		Children.RemoveAt(Children.Num() - 1);
	}
	for (int32 Index = Keep; Index < Items.Num(); ++Index)
	{
		FSlot::FSlotArguments Arguments(MakeUnique<FSlot>());
		Arguments[Items[Index].Widget];
		const int32 Added = Children.AddSlot(MoveTemp(Arguments));
		Children[Added].Grow = Items[Index].Grow;
		Children[Added].bShrink = Items[Index].bShrink;
	}
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder);
}

void SAshlarFlex::BuildLines(float Width, TArray<int32>& OutVisible, TArray<FLine>& OutLines) const
{
	OutVisible.Reset();
	OutLines.Reset();
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		if (Children[Index].GetWidget()->GetVisibility() != EVisibility::Collapsed)
		{
			OutVisible.Add(Index);
		}
	}

	FLine Line;
	for (int32 Position = 0; Position < OutVisible.Num(); ++Position)
	{
		const FVector2f Desired = FVector2f(Children[OutVisible[Position]].GetWidget()->GetDesiredSize());
		const float Main = Direction == EAshlarFlexDirection::Row ? Desired.X : Desired.Y;
		const float Cross = Direction == EAshlarFlexDirection::Row ? Desired.Y : Desired.X;
		const bool bBreak = bWrap && Direction == EAshlarFlexDirection::Row && Line.Count > 0 && Width > 0.f
			&& Line.Main + Gap + Main > Width;
		if (bBreak)
		{
			OutLines.Add(Line);
			Line = FLine();
			Line.First = Position;
		}
		Line.Main += (Line.Count > 0 ? Gap : 0.f) + Main;
		Line.Cross = FMath::Max(Line.Cross, Cross);
		++Line.Count;
	}
	if (Line.Count > 0)
	{
		OutLines.Add(Line);
	}
}

FVector2D SAshlarFlex::ComputeDesiredSize(float) const
{
	TArray<int32> Visible;
	TArray<FLine> Lines;
	BuildLines(LastWidth, Visible, Lines);

	if (Direction == EAshlarFlexDirection::Column)
	{
		return Lines.Num() > 0 ? FVector2D(Lines[0].Cross, Lines[0].Main) : FVector2D::ZeroVector;
	}
	float Width = 0.f;
	float Height = 0.f;
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		Width = FMath::Max(Width, Lines[Index].Main);
		Height += (Index > 0 ? Gap : 0.f) + Lines[Index].Cross;
	}
	return FVector2D(Width, Height);
}

void SAshlarFlex::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	LastWidth = Size.X;

	TArray<int32> Visible;
	TArray<FLine> Lines;
	BuildLines(Size.X, Visible, Lines);
	if (Lines.Num() == 0)
	{
		return;
	}

	if (Direction == EAshlarFlexDirection::Column)
	{
		ArrangeColumn(AllottedGeometry, Visible, ArrangedChildren);
		return;
	}

	// A single line stretches across the whole height; wrapped lines keep their own heights.
	float CrossOffset = 0.f;
	for (const FLine& Line : Lines)
	{
		const float LineCross = Lines.Num() == 1 ? FMath::Max(Line.Cross, Size.Y) : Line.Cross;
		ArrangeRow(AllottedGeometry, Visible, Line, CrossOffset, LineCross, ArrangedChildren);
		CrossOffset += Line.Cross + Gap;
	}
}

void SAshlarFlex::ArrangeColumn(const FGeometry& AllottedGeometry, const TArray<int32>& Visible, FArrangedChildren& Arranged) const
{
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	float Total = 0.f;
	float TotalGrow = 0.f;
	for (int32 Position = 0; Position < Visible.Num(); ++Position)
	{
		const FSlot& Slot = Children[Visible[Position]];
		Total += (Position > 0 ? Gap : 0.f) + static_cast<float>(Slot.GetWidget()->GetDesiredSize().Y);
		TotalGrow += Slot.Grow;
	}
	const float Free = FMath::Max(0.f, Size.Y - Total);
	float Start = 0.f;
	float Between = 0.f;
	if (TotalGrow <= 0.f)
	{
		Distribute(Justify, Free, Visible.Num(), Start, Between);
	}

	float Y = Start;
	for (int32 Position = 0; Position < Visible.Num(); ++Position)
	{
		const FSlot& Slot = Children[Visible[Position]];
		const FVector2f Desired = FVector2f(Slot.GetWidget()->GetDesiredSize());
		float Height = Desired.Y;
		if (TotalGrow > 0.f && Slot.Grow > 0.f)
		{
			Height += Free * Slot.Grow / TotalGrow;
		}
		float X = 0.f;
		float Width = Size.X;
		PlaceCross(Align, Size.X, Desired.X, X, Width);
		Arranged.AddWidget(AllottedGeometry.MakeChild(Slot.GetWidget(), FVector2f(X, Y), FVector2f(Width, Height)));
		Y += Height + Gap + Between;
	}
}

void SAshlarFlex::ArrangeRow(const FGeometry& AllottedGeometry, const TArray<int32>& Visible, const FLine& Line, float CrossOffset,
	float LineCross, FArrangedChildren& Arranged) const
{
	const float Width = AllottedGeometry.GetLocalSize().X;
	const float Gaps = Gap * static_cast<float>(FMath::Max(0, Line.Count - 1));

	// Basis: growing items start from 0 (flex: 1), the rest from their desired width. In a
	// wrapping row growing items start from their content (flex: auto): a line only holds what
	// fits, so each item gets at least its content's width and the rest is shared.
	TArray<float, TInlineAllocator<16>> Basis;
	TArray<bool, TInlineAllocator<16>> Shrinks;
	float BasisTotal = 0.f;
	float ShrinkTotal = 0.f;
	float RigidTotal = 0.f;
	float TotalGrow = 0.f;
	for (int32 Offset = 0; Offset < Line.Count; ++Offset)
	{
		const FSlot& Slot = Children[Visible[Line.First + Offset]];
		const float Desired = static_cast<float>(Slot.GetWidget()->GetDesiredSize().X);
		const float ItemBasis = Slot.Grow > 0.f && !bWrap ? 0.f : Desired;
		Basis.Add(ItemBasis);
		Shrinks.Add(Slot.bShrink);
		BasisTotal += ItemBasis;
		(Slot.bShrink ? ShrinkTotal : RigidTotal) += ItemBasis;
		TotalGrow += Slot.Grow;
	}
	// A row of rigid items only still has to fit: then they all shrink.
	const bool bAllRigid = ShrinkTotal <= 0.f;
	if (bAllRigid)
	{
		ShrinkTotal = RigidTotal;
	}

	const float Free = Width - Gaps - BasisTotal;
	float Start = 0.f;
	float Between = 0.f;
	if (Free >= 0.f && TotalGrow <= 0.f)
	{
		Distribute(Justify, Free, Line.Count, Start, Between);
	}

	float X = Start;
	for (int32 Offset = 0; Offset < Line.Count; ++Offset)
	{
		const FSlot& Slot = Children[Visible[Line.First + Offset]];
		float ItemWidth = Basis[Offset];
		if (Free >= 0.f)
		{
			if (TotalGrow > 0.f && Slot.Grow > 0.f)
			{
				ItemWidth += Free * Slot.Grow / TotalGrow;
			}
		}
		else if (ShrinkTotal > 0.f && (Shrinks[Offset] || bAllRigid))
		{
			ItemWidth = FMath::Max(0.f, ItemWidth + Free * Basis[Offset] / ShrinkTotal);
		}

		float Y = 0.f;
		float Height = LineCross;
		PlaceCross(Align, LineCross, static_cast<float>(Slot.GetWidget()->GetDesiredSize().Y), Y, Height);
		Arranged.AddWidget(AllottedGeometry.MakeChild(Slot.GetWidget(), FVector2f(X, CrossOffset + Y), FVector2f(ItemWidth, Height)));
		X += ItemWidth + Gap + Between;
	}
}
