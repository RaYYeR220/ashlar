#include "Widgets/SAshlarTable.h"

#include "Layout/ArrangedChildren.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SOverlay.h"

namespace AshlarTable
{
	FAshlarTableColumnSize MeasureColumn(EAshlarTableColumn Kind, float HeaderWidth, float WidestCell, float HorizontalPadding)
	{
		FAshlarTableColumnSize Size;
		Size.Natural = FMath::Max(HeaderWidth, WidestCell) + HorizontalPadding;
		Size.bFlexible = Kind == EAshlarTableColumn::Text;
		Size.Min = Size.bFlexible
			? FMath::Min(Size.Natural, FMath::Max(MinTextColumnWidth, HeaderWidth + HorizontalPadding))
			: Size.Natural;
		return Size;
	}

	TArray<float> ColumnWidths(TConstArrayView<FAshlarTableColumnSize> Columns, float Available)
	{
		float SumNatural = 0.f;
		float SumMin = 0.f;
		float FlexibleNatural = 0.f;
		for (const FAshlarTableColumnSize& Column : Columns)
		{
			SumNatural += Column.Natural;
			SumMin += Column.Min;
			FlexibleNatural += Column.bFlexible ? Column.Natural : 0.f;
		}

		TArray<float> Widths;
		Widths.Reserve(Columns.Num());
		if (SumNatural <= Available)
		{
			const float Extra = Available - SumNatural;
			for (const FAshlarTableColumnSize& Column : Columns)
			{
				const float Share = FlexibleNatural > 0.f
					? (Column.bFlexible ? Column.Natural / FlexibleNatural : 0.f)
					: Column.Natural / FMath::Max(SumNatural, 1.f);
				Widths.Add(Column.Natural + Extra * Share);
			}
		}
		else if (SumMin < Available)
		{
			// Each column gives up the same fraction of what it could lose.
			const float Short = SumNatural - Available;
			const float Slack = SumNatural - SumMin;
			for (const FAshlarTableColumnSize& Column : Columns)
			{
				Widths.Add(Column.Natural - (Column.Natural - Column.Min) * Short / Slack);
			}
		}
		else
		{
			for (const FAshlarTableColumnSize& Column : Columns)
			{
				Widths.Add(Column.Min);
			}
		}
		return Widths;
	}
}

// ---------------------------------------------------------------------------------------------
// Grid

SAshlarTableGrid::SAshlarTableGrid()
	: Children(this)
{
	SetCanTick(false);
	bCanSupportFocus = false;
}

void SAshlarTableGrid::Construct(const FArguments&)
{
	SetVisibility(EVisibility::SelfHitTestInvisible);
}

void SAshlarTableGrid::SetTable(TConstArrayView<EAshlarTableColumn> InKinds, int32 InRows, TConstArrayView<TSharedRef<SWidget>> Cells)
{
	bool bSame = InRows == NumRows && InKinds.Num() == Kinds.Num() && Cells.Num() == Children.Num();
	for (int32 Index = 0; bSame && Index < Kinds.Num(); ++Index)
	{
		bSame = Kinds[Index] == InKinds[Index];
	}
	for (int32 Index = 0; bSame && Index < Cells.Num(); ++Index)
	{
		bSame = Children[Index].GetWidget() == Cells[Index];
	}
	if (bSame)
	{
		return;
	}

	Kinds = TArray<EAshlarTableColumn>(InKinds);
	NumRows = InRows;
	Children.Empty();
	const int32 Columns = Kinds.Num();
	for (int32 Index = 0; Index < Cells.Num() && Columns > 0; ++Index)
	{
		FSlot::FSlotArguments Arguments(MakeUnique<FSlot>());
		Arguments[Cells[Index]];
		const int32 Added = Children.AddSlot(MoveTemp(Arguments));
		Children[Added].Row = Index / Columns;
		Children[Added].Column = Index % Columns;
	}
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder);
}

TArray<FAshlarTableColumnSize> SAshlarTableGrid::MeasureColumns() const
{
	TArray<float> Header, Widest;
	Header.Init(0.f, Kinds.Num());
	Widest.Init(0.f, Kinds.Num());
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const FSlot& Slot = Children[Index];
		const float Width = static_cast<float>(Slot.GetWidget()->GetDesiredSize().X);
		float& Target = Slot.Row == 0 ? Header[Slot.Column] : Widest[Slot.Column];
		Target = FMath::Max(Target, Width);
	}
	TArray<FAshlarTableColumnSize> Sizes;
	for (int32 Column = 0; Column < Kinds.Num(); ++Column)
	{
		Sizes.Add(AshlarTable::MeasureColumn(Kinds[Column], Header[Column], Widest[Column], 2.f * Padding));
	}
	return Sizes;
}

TArray<float> SAshlarTableGrid::RowHeights() const
{
	TArray<float> Heights;
	Heights.Init(0.f, NumRows);
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const FSlot& Slot = Children[Index];
		if (Heights.IsValidIndex(Slot.Row))
		{
			Heights[Slot.Row] = FMath::Max(Heights[Slot.Row], static_cast<float>(Slot.GetWidget()->GetDesiredSize().Y));
		}
	}
	for (float& Height : Heights)
	{
		Height += 2.f * Padding;
	}
	return Heights;
}

TArray<float> SAshlarTableGrid::GetColumnOffsets() const
{
	TArray<float> Offsets;
	float X = 0.f;
	for (const float Width : LastWidths)
	{
		Offsets.Add(X);
		X += Width;
	}
	return Offsets;
}

FVector2D SAshlarTableGrid::ComputeDesiredSize(float) const
{
	float Width = 0.f;
	for (const FAshlarTableColumnSize& Column : MeasureColumns())
	{
		Width += Column.Min;
	}
	float Height = 0.f;
	for (const float Row : RowHeights())
	{
		Height += Row;
	}
	return FVector2D(Width, Height);
}

void SAshlarTableGrid::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	LastWidths = AshlarTable::ColumnWidths(MeasureColumns(), AllottedGeometry.GetLocalSize().X);
	const TArray<float> Offsets = GetColumnOffsets();
	const TArray<float> Heights = RowHeights();
	TArray<float> Tops;
	float Y = 0.f;
	for (const float Height : Heights)
	{
		Tops.Add(Y);
		Y += Height;
	}

	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const FSlot& Slot = Children[Index];
		const TSharedRef<SWidget>& Widget = Slot.GetWidget();
		if (Widget->GetVisibility() == EVisibility::Collapsed || !LastWidths.IsValidIndex(Slot.Column) || !Heights.IsValidIndex(Slot.Row))
		{
			continue;
		}
		const FVector2f Desired(Widget->GetDesiredSize());
		const float Inner = FMath::Max(0.f, LastWidths[Slot.Column] - 2.f * Padding);
		const float Width = FMath::Min(Desired.X, Inner);
		const float Height = FMath::Min(Desired.Y, Heights[Slot.Row]);
		const bool bRight = Kinds[Slot.Column] == EAshlarTableColumn::Number;
		const float X = Offsets[Slot.Column] + Padding + (bRight ? Inner - Width : 0.f);
		const float CellY = Tops[Slot.Row] + (Heights[Slot.Row] - Height) * 0.5f;
		ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(Widget, FVector2f(X, CellY), FVector2f(Width, Height)));
	}
}

int32 SAshlarTableGrid::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// react-ui table.scss: even body rows in highlight-subtle, a border-default line under the
	// header and between body rows.
	const FAshlarPalette& P = FAshlarStyle::Palette();
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	const float Width = AllottedGeometry.GetLocalSize().X;
	const FLinearColor Stripe = AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(P.HighlightSubtle), Opacity);
	const FLinearColor Line = AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(P.BorderDefault), Opacity);
	const TArray<float> Heights = RowHeights();
	float Y = 0.f;
	for (int32 Row = 0; Row < Heights.Num(); ++Row)
	{
		const bool bLast = Row == Heights.Num() - 1;
		if (Row > 0 && Row % 2 == 0)
		{
			const float R = bLast ? CornerRadius : 0.f;
			AshlarPaint::RoundedBox(OutDrawElements, LayerId, AllottedGeometry, FVector2f(0.f, Y), FVector2f(Width, Heights[Row]), Stripe, FVector4f(0.f, 0.f, R, R));
		}
		if (!bLast)
		{
			AshlarPaint::Rect(OutDrawElements, LayerId, AllottedGeometry, FVector2f(0.f, Y + Heights[Row] - 1.f), FVector2f(Width, 1.f), Line);
		}
		Y += Heights[Row];
	}
	return SPanel::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled);
}

// ---------------------------------------------------------------------------------------------
// Table

void SAshlarTable::Construct(const FArguments&)
{
	// react-ui's scroll controls float over the table on the foreground surface.
	auto ScrollButton = [this](int32 Direction)
	{
		return SNew(SAshlarPanel)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
			.Radius(AshlarTokens::RadiusS + 1.f)
			.Shadow(EAshlarShadow::Small)
			.Visibility_Lambda([this, Direction]() { return CanScroll(Direction) ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SAshlarButton)
				.IconOnly(true)
				.Icon(Direction < 0 ? EAshlarIcon::ChevronLeft : EAshlarIcon::ChevronRight)
				.Variant(EAshlarButtonVariant::Secondary)
				.Size(EAshlarButtonSize::Small)
				.Text(Direction < 0 ? NSLOCTEXT("Ashlar", "TableScrollLeft", "Scroll left") : NSLOCTEXT("Ashlar", "TableScrollRight", "Scroll right"))
				.OnClicked(FSimpleDelegate::CreateSP(this, &SAshlarTable::ScrollColumns, Direction))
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
			// Wheel scrolling belongs to the page; the buttons scroll the table.
			.ConsumeMouseWheel(EConsumeMouseWheel::Never)
			+ SScrollBox::Slot()
			.FillContentSize(1.f, 0.f)
			[
				SAssignNew(Grid, SAshlarTableGrid)
			]
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		.Padding(AshlarTokens::SpaceS)
		[
			ScrollButton(-1)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(AshlarTokens::SpaceS)
		[
			ScrollButton(1)
		]
	];
}

void SAshlarTable::SetTable(TConstArrayView<EAshlarTableColumn> Kinds, int32 Rows, TConstArrayView<TSharedRef<SWidget>> Cells)
{
	Grid->SetTable(Kinds, Rows, Cells);
}

bool SAshlarTable::CanScroll(int32 Direction) const
{
	const float Offset = Scroll->GetScrollOffset();
	return Direction < 0 ? Offset > 0.5f : Offset < Scroll->GetScrollOffsetOfEnd() - 0.5f;
}

void SAshlarTable::ScrollColumns(int32 Direction)
{
	// Step to the next column edge, as react-ui's ScrollableTable does.
	const float Offset = Scroll->GetScrollOffset();
	const float End = Scroll->GetScrollOffsetOfEnd();
	float Target = Direction < 0 ? 0.f : End;
	for (const float Edge : Grid->GetColumnOffsets())
	{
		if (Direction > 0 && Edge > Offset + 1.f)
		{
			Target = FMath::Min(Edge, End);
			break;
		}
		if (Direction < 0 && Edge < Offset - 1.f)
		{
			Target = Edge;
		}
	}
	Scroll->SetScrollOffset(Target);
}
