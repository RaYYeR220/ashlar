#include "Widgets/SAshlarDatePicker.h"

#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMenuAnchor.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarSurface.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SBoxPanel.h"

namespace AshlarCalendar
{
	static constexpr float Cell = 40.f;
	static constexpr float HeaderHeight = 32.f;
	static constexpr float HeaderGap = 8.f;
	static constexpr float NavSize = 28.f;
	static constexpr int32 Columns = 7;
	static constexpr int32 RowsShown = 6;

	static const TCHAR* MonthNames[] = { TEXT("January"), TEXT("February"), TEXT("March"), TEXT("April"), TEXT("May"), TEXT("June"),
		TEXT("July"), TEXT("August"), TEXT("September"), TEXT("October"), TEXT("November"), TEXT("December") };
	static const TCHAR* WeekdayNames[] = { TEXT("Su"), TEXT("Mo"), TEXT("Tu"), TEXT("We"), TEXT("Th"), TEXT("Fr"), TEXT("Sa") };

	static FDateTime DateOnly(const FDateTime& Value)
	{
		return FDateTime(Value.GetYear(), Value.GetMonth(), Value.GetDay());
	}

	static float GridTop() { return HeaderHeight + HeaderGap + Cell; }

	static FString ShortMonth(int32 Month)
	{
		return FString(MonthNames[FMath::Clamp(Month, 1, 12) - 1]).Left(3);
	}
}

// ---------------------------------------------------------------------------------------------
// SAshlarCalendar

void SAshlarCalendar::Construct(const FArguments& InArgs)
{
	Mode = InArgs._Mode;
	Selection = InArgs._Selection;
	Today = AshlarCalendar::DateOnly(InArgs._Today.Get(FDateTime::Now()));
	OnChanged = InArgs._OnChanged;

	const FDateTime Shown = Selection.Start.Get(Today);
	ShowMonth(Shown.GetYear(), Shown.GetMonth());
}

void SAshlarCalendar::SetMode(EAshlarDateMode InMode)
{
	if (Mode != InMode)
	{
		Mode = InMode;
		if (Mode == EAshlarDateMode::Single)
		{
			Selection.End.Reset();
		}
	}
}

void SAshlarCalendar::SetSelection(const FAshlarDateSelection& InSelection)
{
	if (Selection == InSelection)
	{
		return;
	}
	Selection = InSelection;
	if (Selection.Start.IsSet())
	{
		ShowMonth(Selection.Start->GetYear(), Selection.Start->GetMonth());
	}
}

void SAshlarCalendar::ShowMonth(int32 Year, int32 Month)
{
	while (Month < 1) { Month += 12; --Year; }
	while (Month > 12) { Month -= 12; ++Year; }
	ShownYear = Year;
	ShownMonth = Month;
}

FVector2D SAshlarCalendar::ComputeDesiredSize(float) const
{
	using namespace AshlarCalendar;
	return FVector2D(Cell * Columns, GridTop() + Cell * RowsShown);
}

FDateTime SAshlarCalendar::CellDate(int32 CellIndex) const
{
	const FDateTime First(ShownYear, ShownMonth, 1);
	// EDayOfWeek is Monday-based; the grid starts on Sunday.
	const int32 Lead = (static_cast<int32>(First.GetDayOfWeek()) + 1) % 7;
	return First + FTimespan::FromDays(CellIndex - Lead);
}

SAshlarCalendar::EHit SAshlarCalendar::HitTest(const FVector2f& Local, int32& OutCell) const
{
	using namespace AshlarCalendar;
	OutCell = INDEX_NONE;
	const float Width = Cell * Columns;
	if (Local.Y >= 0.f && Local.Y < HeaderHeight)
	{
		const float NavTop = (HeaderHeight - NavSize) * 0.5f;
		if (Local.Y >= NavTop && Local.Y <= NavTop + NavSize)
		{
			if (Local.X >= Width - NavSize && Local.X <= Width) return EHit::Next;
			if (Local.X >= Width - 2.f * NavSize - 4.f && Local.X < Width - NavSize - 4.f) return EHit::Prev;
		}
		return EHit::None;
	}
	const float GridY = Local.Y - GridTop();
	if (GridY < 0.f || Local.X < 0.f || Local.X >= Width)
	{
		return EHit::None;
	}
	const int32 Row = FMath::FloorToInt(GridY / Cell);
	const int32 Col = FMath::FloorToInt(Local.X / Cell);
	if (Row < 0 || Row >= RowsShown)
	{
		return EHit::None;
	}
	OutCell = Row * Columns + Col;
	return EHit::Day;
}

int32 SAshlarCalendar::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace AshlarCalendar;
	const FAshlarPalette& P = FAshlarStyle::Palette();
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	auto L = [Opacity](const FColor& C) { return AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(C), Opacity); };
	const float Width = Cell * Columns;

	// Header: month caption and navigation.
	const FSlateFontInfo CaptionFont = FAshlarStyle::Font(EAshlarText::LabelHeavy);
	const FString Caption = FString::Printf(TEXT("%s %d"), MonthNames[ShownMonth - 1], ShownYear);
	const FVector2f CaptionSize = AshlarPaint::MeasureText(Caption, CaptionFont);
	AshlarPaint::Text(Out, LayerId + 1, AllottedGeometry, FVector2f(4.f, (HeaderHeight - CaptionSize.Y) * 0.5f), Caption, CaptionFont, L(P.TextNeutralPrimary));

	const float NavTop = (HeaderHeight - NavSize) * 0.5f;
	const FVector2f PrevPos(Width - 2.f * NavSize - 4.f, NavTop);
	const FVector2f NextPos(Width - NavSize, NavTop);
	for (const EHit Nav : { EHit::Prev, EHit::Next })
	{
		const FVector2f Pos = Nav == EHit::Prev ? PrevPos : NextPos;
		if (HoverHit == Nav)
		{
			AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, Pos, FVector2f(NavSize), L(P.Highlight), AshlarTokens::RadiusS);
		}
		AshlarPaint::Icon(Out, LayerId + 1, AllottedGeometry, Pos + FVector2f(6.f), 16.f,
			Nav == EHit::Prev ? EAshlarIcon::ChevronLeft : EAshlarIcon::ChevronRight, L(P.TextNeutralPrimary), 2.f);
	}

	// Weekdays.
	const FSlateFontInfo WeekdayFont = FAshlarStyle::Font(EAshlarText::LabelSm);
	const float WeekdayTop = HeaderHeight + HeaderGap;
	for (int32 Col = 0; Col < Columns; ++Col)
	{
		const FVector2f Size = AshlarPaint::MeasureText(WeekdayNames[Col], WeekdayFont);
		AshlarPaint::Text(Out, LayerId + 1, AllottedGeometry, FVector2f(Col * Cell + (Cell - Size.X) * 0.5f, WeekdayTop + (Cell - Size.Y) * 0.5f),
			WeekdayNames[Col], WeekdayFont, L(P.TextNeutralSecondary));
	}

	// Range bounds, including the hover preview while choosing the end.
	TOptional<FDateTime> RangeStart = Selection.Start;
	TOptional<FDateTime> RangeEnd = Mode == EAshlarDateMode::Range ? Selection.End : Selection.Start;
	if (Mode == EAshlarDateMode::Range && RangeStart.IsSet() && !RangeEnd.IsSet() && HoverCell != INDEX_NONE)
	{
		RangeEnd = CellDate(HoverCell);
	}
	if (RangeStart.IsSet() && RangeEnd.IsSet() && *RangeEnd < *RangeStart)
	{
		Swap(RangeStart, RangeEnd);
	}
	const bool bPreview = Mode == EAshlarDateMode::Range && Selection.Start.IsSet() && !Selection.End.IsSet();

	const FSlateFontInfo DayFont = FAshlarStyle::Font(EAshlarText::Label);
	const float GridY = GridTop();
	for (int32 Index = 0; Index < Columns * RowsShown; ++Index)
	{
		const FDateTime Date = CellDate(Index);
		const int32 Row = Index / Columns;
		const int32 Col = Index % Columns;
		const FVector2f Pos(Col * Cell, GridY + Row * Cell);
		const bool bInMonth = Date.GetMonth() == ShownMonth;
		const bool bToday = Date == Today;

		const bool bIsStart = RangeStart.IsSet() && Date == *RangeStart;
		const bool bIsEnd = RangeEnd.IsSet() && Date == *RangeEnd;
		const bool bInside = RangeStart.IsSet() && RangeEnd.IsSet() && Date > *RangeStart && Date < *RangeEnd;
		const bool bEdge = bIsStart || bIsEnd;

		const float R = AshlarTokens::RadiusM;
		if (bInside)
		{
			AshlarPaint::Rect(Out, LayerId, AllottedGeometry, Pos, FVector2f(Cell), L(P.Highlight));
		}
		if (bEdge && !(bPreview && bIsEnd && !bIsStart))
		{
			// Accent cell, rounded only on the outer side of a range.
			const bool bSpan = RangeStart.IsSet() && RangeEnd.IsSet() && *RangeStart != *RangeEnd;
			const FVector4f Radii = !bSpan ? FVector4f(R, R, R, R) : bIsStart ? FVector4f(R, 0.f, 0.f, R) : FVector4f(0.f, R, R, 0.f);
			if (bSpan)
			{
				AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, Pos, FVector2f(Cell), L(P.Highlight), Radii);
			}
			AshlarPaint::RoundedBox(Out, LayerId + 1, AllottedGeometry, Pos, FVector2f(Cell), L(P.InteractiveAccentDefault), bSpan ? Radii : FVector4f(R, R, R, R));
		}
		else if (Index == HoverCell)
		{
			AshlarPaint::RoundedBox(Out, LayerId + 1, AllottedGeometry, Pos, FVector2f(Cell), L(bInside ? P.HighlightStrong : P.HighlightSubtle), R);
		}
		else if (bToday && !bInside)
		{
			AshlarPaint::RoundedBox(Out, LayerId + 1, AllottedGeometry, Pos, FVector2f(Cell), L(P.Sunk), R);
		}

		const FString Day = FString::FromInt(Date.GetDay());
		const FVector2f TextSize = AshlarPaint::MeasureText(Day, DayFont);
		const bool bAccentText = bEdge && !(bPreview && bIsEnd && !bIsStart);
		const FLinearColor TextColor = bAccentText ? L(P.TextAccentPrimary) : bInMonth ? L(P.TextNeutralPrimary) : L(P.TextNeutralTertiary);
		AshlarPaint::Text(Out, LayerId + 2, AllottedGeometry, Pos + (FVector2f(Cell) - TextSize) * 0.5f, Day, DayFont, TextColor);
	}
	return LayerId + 2;
}

FReply SAshlarCalendar::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	int32 Cell = INDEX_NONE;
	HoverHit = HitTest(FVector2f(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())), Cell);
	HoverCell = HoverHit == EHit::Day ? Cell : INDEX_NONE;
	return FReply::Unhandled();
}

void SAshlarCalendar::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseLeave(MouseEvent);
	HoverCell = INDEX_NONE;
	HoverHit = EHit::None;
}

FReply SAshlarCalendar::OnMouseButtonDown(const FGeometry&, const FPointerEvent& MouseEvent)
{
	return MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
}

FReply SAshlarCalendar::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	int32 Cell = INDEX_NONE;
	switch (HitTest(FVector2f(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())), Cell))
	{
	case EHit::Prev: ShowMonth(ShownYear, ShownMonth - 1); break;
	case EHit::Next: ShowMonth(ShownYear, ShownMonth + 1); break;
	case EHit::Day: Pick(CellDate(Cell)); break;
	default: return FReply::Unhandled();
	}
	return FReply::Handled();
}

FCursorReply SAshlarCalendar::OnCursorQuery(const FGeometry&, const FPointerEvent&) const
{
	return FCursorReply::Cursor(HoverHit == EHit::None ? EMouseCursor::Default : EMouseCursor::Hand);
}

void SAshlarCalendar::Pick(const FDateTime& Date)
{
	if (Mode == EAshlarDateMode::Single)
	{
		Selection.Start = Date;
		Selection.End.Reset();
	}
	else if (!Selection.Start.IsSet() || Selection.End.IsSet())
	{
		Selection.Start = Date;
		Selection.End.Reset();
	}
	else if (Date < *Selection.Start)
	{
		Selection.End = Selection.Start;
		Selection.Start = Date;
	}
	else
	{
		Selection.End = Date;
	}
	if (Date.GetMonth() != ShownMonth)
	{
		ShowMonth(Date.GetYear(), Date.GetMonth());
	}
	OnChanged.ExecuteIfBound(Selection);
}

FString SAshlarCalendar::FormatDate(const FDateTime& Date)
{
	return FString::Printf(TEXT("%s %d, %d"), *AshlarCalendar::ShortMonth(Date.GetMonth()), Date.GetDay(), Date.GetYear());
}

FString SAshlarCalendar::FormatSelection(const FAshlarDateSelection& Selection, EAshlarDateMode Mode)
{
	if (!Selection.Start.IsSet())
	{
		return FString();
	}
	if (Mode == EAshlarDateMode::Single || !Selection.End.IsSet())
	{
		return FormatDate(*Selection.Start);
	}
	const FDateTime& A = *Selection.Start;
	const FDateTime& B = *Selection.End;
	if (A.GetYear() == B.GetYear())
	{
		return FString::Printf(TEXT("%s %d \u2013 %s %d, %d"), *AshlarCalendar::ShortMonth(A.GetMonth()), A.GetDay(),
			*AshlarCalendar::ShortMonth(B.GetMonth()), B.GetDay(), B.GetYear());
	}
	return FormatDate(A) + TEXT(" \u2013 ") + FormatDate(B);
}

// ---------------------------------------------------------------------------------------------
// SAshlarDatePicker

void SAshlarDatePicker::Construct(const FArguments& InArgs)
{
	Mode = InArgs._Mode;
	Placeholder = InArgs._Placeholder.IsEmpty() ? (Mode == EAshlarDateMode::Range ? INVTEXT("Pick a date range") : INVTEXT("Pick a date")) : InArgs._Placeholder;
	OnChanged = InArgs._OnChanged;

	const TSharedRef<SWidget> Popup =
		SNew(SBox)
		.Padding(FMargin(0.f, 4.f, 0.f, 0.f))
		[
			SNew(SAshlarSurface)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
			.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderInteractive))
			.Radius(AshlarTokens::Radius2xl)
			.Shadow(EAshlarShadow::Popover)
			.Padding(AshlarTokens::SpaceL)
			[
				SAssignNew(Calendar, SAshlarCalendar)
				.Mode(Mode)
				.Selection(InArgs._Selection)
				.OnChanged(this, &SAshlarDatePicker::HandleCalendarChanged)
			]
		];

	ChildSlot
	[
		SAssignNew(Anchor, SMenuAnchor)
		.Method(EPopupMethod::UseCurrentWindow)
		.ShowMenuBackground(false)
		.Placement(MenuPlacement_BelowAnchor)
		.MenuContent(Popup)
		[
			SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
			.ContentPadding(FMargin(0.f))
			.OnClicked_Lambda([this]() { SetOpen(!IsOpen()); return FReply::Handled(); })
			[
				SNew(SAshlarFieldFrame)
				.Kind(EAshlarFieldKind::DateField)
				.Radius(AshlarTokens::RadiusM)
				.Padding(FMargin(AshlarTokens::SpaceM, AshlarTokens::SpaceS))
				.MinHeight(24.f)
				.Open_Lambda([this]() { return IsOpen(); })
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
					[
						SNew(SAshlarIcon)
						.Icon(EAshlarIcon::Calendar)
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::Body))
						.Text_Lambda([this]()
						{
							const FString Text = SAshlarCalendar::FormatSelection(Calendar->GetSelection(), Mode);
							return Text.IsEmpty() ? Placeholder : FText::FromString(Text);
						})
						.ColorAndOpacity_Lambda([this]()
						{
							return FSlateColor(FAshlarStyle::Color(Calendar->GetSelection().IsEmpty() ? &FAshlarPalette::TextNeutralSecondary : &FAshlarPalette::TextNeutralPrimary));
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
					[
						SNew(SAshlarIcon)
						.Icon_Lambda([this]() { return IsOpen() ? EAshlarIcon::ChevronUp : EAshlarIcon::ChevronDown; })
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
				]
			]
		]
	];
}

void SAshlarDatePicker::SetMode(EAshlarDateMode InMode)
{
	Mode = InMode;
	Calendar->SetMode(InMode);
}

void SAshlarDatePicker::SetSelection(const FAshlarDateSelection& InSelection)
{
	Calendar->SetSelection(InSelection);
}

const FAshlarDateSelection& SAshlarDatePicker::GetSelection() const
{
	return Calendar->GetSelection();
}

bool SAshlarDatePicker::IsOpen() const
{
	return Anchor.IsValid() && Anchor->IsOpen();
}

void SAshlarDatePicker::SetOpen(bool bOpen)
{
	Anchor->SetIsOpen(bOpen, true);
}

void SAshlarDatePicker::HandleCalendarChanged(const FAshlarDateSelection& InSelection)
{
	OnChanged.ExecuteIfBound(InSelection);
	const bool bComplete = Mode == EAshlarDateMode::Single || InSelection.End.IsSet();
	if (bComplete)
	{
		SetOpen(false);
	}
}
