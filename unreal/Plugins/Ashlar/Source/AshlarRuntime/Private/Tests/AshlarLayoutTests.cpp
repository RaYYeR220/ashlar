// Layout rules that keep content inside its box: chart category labels (thinned, truncated, kept
// in the plot), text fitting, table column sizing and the card grid's breakpoints.

#include "Charts/AshlarChartData.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/AutomationTest.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/SAshlarCardGrid.h"
#include "Widgets/SAshlarTable.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AshlarLayoutTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	bool CanMeasure()
	{
		return FSlateApplication::IsInitialized() && AshlarPaint::MeasureText(TEXT("Ag"), FAshlarStyle::Font(EAshlarText::LabelXs)).X > 0.f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChartCategoryLabelsTest, "Ashlar.Charts.CategoryLabels", AshlarLayoutTests::TestFlags)
bool FAshlarChartCategoryLabelsTest::RunTest(const FString&)
{
	// Roomy categories: every label, each as wide as its category minus the gap.
	FAshlarCategoryLabelLayout Layout = AshlarChart::LayoutCategoryLabels(6, 80.f, 300.f);
	TestEqual(TEXT("roomy interval"), Layout.Interval, 1);
	TestEqual(TEXT("roomy width"), Layout.LabelWidth, 72.f);

	// 30 categories 10px apart: every 5th label (40px minimum + 8px gap), 42px each.
	Layout = AshlarChart::LayoutCategoryLabels(30, 10.f, 60.f);
	TestEqual(TEXT("dense interval"), Layout.Interval, 5);
	TestEqual(TEXT("dense width"), Layout.LabelWidth, 42.f);

	// Short labels thin out only as far as they need to.
	Layout = AshlarChart::LayoutCategoryLabels(12, 20.f, 22.f);
	TestEqual(TEXT("short labels interval"), Layout.Interval, 2);

	// Never more than the category count, never a negative width.
	Layout = AshlarChart::LayoutCategoryLabels(2, 1.f, 500.f);
	TestEqual(TEXT("clamped interval"), Layout.Interval, 2);
	TestTrue(TEXT("width not negative"), Layout.LabelWidth >= 0.f);
	TestEqual(TEXT("no categories"), AshlarChart::LayoutCategoryLabels(0, 50.f, 50.f).Interval, 1);

	// Label spans stay inside the plot, the first and last ones are cut at its edges.
	const float PlotLeft = 40.f, PlotRight = 400.f;
	const int32 Count = 6;
	const float Step = (PlotRight - PlotLeft) / Count;
	Layout = AshlarChart::LayoutCategoryLabels(Count, Step, 400.f);
	float PreviousRight = -1.f;
	for (int32 I = 0; I < Count; I += Layout.Interval)
	{
		const float Center = PlotLeft + I * Step + Step * 0.5f;
		float Left = 0.f, Right = 0.f;
		AshlarChart::CategoryLabelSpan(Center, Layout.LabelWidth, PlotLeft, PlotRight, Left, Right);
		TestTrue(FString::Printf(TEXT("span %d inside the plot"), I), Left >= PlotLeft && Right <= PlotRight && Left <= Right);
		TestTrue(FString::Printf(TEXT("span %d clear of the previous one"), I), Left >= PreviousRight);
		PreviousRight = Right;
	}

	// With fonts: every fitted label is no wider than its span and ends in an ellipsis when cut.
	if (AshlarLayoutTests::CanMeasure())
	{
		const FSlateFontInfo Font = FAshlarStyle::Font(EAshlarText::LabelXs);
		const FString Long = TEXT("I rebuilt my whole UI in Slate and it finally runs well on my mid-range GPU - settings inside");
		for (const float Width : { 12.f, 42.f, 72.f, 160.f })
		{
			const FString Fitted = AshlarPaint::FitText(Long, Font, Width);
			TestTrue(FString::Printf(TEXT("fits %.0f px"), Width), AshlarPaint::MeasureText(Fitted, Font).X <= Width);
			TestTrue(FString::Printf(TEXT("ellipsis at %.0f px"), Width), Fitted.IsEmpty() || Fitted.EndsWith(TEXT("\u2026")));
		}
		TestEqual(TEXT("short text unchanged"), AshlarPaint::FitText(TEXT("Q1"), Font, 100.f), FString(TEXT("Q1")));
		TestEqual(TEXT("no room at all"), AshlarPaint::FitText(Long, Font, 2.f), FString());

		const TArray<FString> Lines = AshlarPaint::WrapText(Long, Font, 120.f, 3);
		TestEqual(TEXT("wrapped to the line cap"), Lines.Num(), 3);
		for (const FString& Line : Lines)
		{
			TestTrue(TEXT("wrapped line fits"), AshlarPaint::MeasureText(Line, Font).X <= 120.f);
		}
		TestTrue(TEXT("cut wrap ends in an ellipsis"), Lines.Last().EndsWith(TEXT("\u2026")));
	}
	else
	{
		AddInfo(TEXT("No font measuring in this session: fitted-text checks skipped."));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarTableColumnsTest, "Ashlar.Widgets.TableColumns", AshlarLayoutTests::TestFlags)
bool FAshlarTableColumnsTest::RunTest(const FString&)
{
	const float Pad = 24.f;
	// Title (long text), Author (text), Score and Comments (numbers), an action column.
	const TArray<FAshlarTableColumnSize> Columns = {
		AshlarTable::MeasureColumn(EAshlarTableColumn::Text, 30.f, 540.f, Pad),
		AshlarTable::MeasureColumn(EAshlarTableColumn::Text, 44.f, 96.f, Pad),
		AshlarTable::MeasureColumn(EAshlarTableColumn::Number, 38.f, 34.f, Pad),
		AshlarTable::MeasureColumn(EAshlarTableColumn::Number, 70.f, 26.f, Pad),
		AshlarTable::MeasureColumn(EAshlarTableColumn::Content, 40.f, 64.f, Pad),
	};
	TestEqual(TEXT("text minimum"), Columns[0].Min, AshlarTable::MinTextColumnWidth);
	TestEqual(TEXT("short text column keeps its width"), Columns[1].Min, Columns[1].Natural);
	TestEqual(TEXT("numbers never shrink"), Columns[2].Min, Columns[2].Natural);
	TestEqual(TEXT("number column sized by its header"), Columns[3].Natural, 70.f + Pad);
	TestEqual(TEXT("action column sized to its buttons"), Columns[4].Natural, 64.f + Pad);

	float Natural = 0.f, Min = 0.f;
	for (const FAshlarTableColumnSize& Column : Columns)
	{
		Natural += Column.Natural;
		Min += Column.Min;
	}
	auto Sum = [](const TArray<float>& Widths) { float Total = 0.f; for (float W : Widths) Total += W; return Total; };

	// Wide: everything at its natural width, the rest to the text columns.
	TArray<float> Widths = AshlarTable::ColumnWidths(Columns, Natural + 200.f);
	TestTrue(TEXT("wide fills the width"), FMath::IsNearlyEqual(Sum(Widths), Natural + 200.f, 0.01f));
	TestEqual(TEXT("wide numbers stay natural"), Widths[2], Columns[2].Natural);
	TestEqual(TEXT("wide actions stay natural"), Widths[4], Columns[4].Natural);
	TestTrue(TEXT("wide text grows"), Widths[0] > Columns[0].Natural && Widths[1] > Columns[1].Natural);

	// Narrower than natural: text columns give way, the rest keep their width.
	const float Squeezed = (Natural + Min) * 0.5f;
	Widths = AshlarTable::ColumnWidths(Columns, Squeezed);
	TestTrue(TEXT("squeezed fills the width"), FMath::IsNearlyEqual(Sum(Widths), Squeezed, 0.01f));
	TestTrue(TEXT("squeezed title between min and natural"), Widths[0] < Columns[0].Natural && Widths[0] >= Columns[0].Min);
	TestEqual(TEXT("squeezed numbers untouched"), Widths[3], Columns[3].Natural);

	// Narrower than the minimums: every column at its minimum and the table scrolls.
	Widths = AshlarTable::ColumnWidths(Columns, Min - 100.f);
	TestTrue(TEXT("narrow keeps the minimums"), FMath::IsNearlyEqual(Sum(Widths), Min, 0.01f));
	TestTrue(TEXT("narrow is wider than the panel"), Sum(Widths) > Min - 100.f);

	// Only numbers: free space is shared by all of them.
	const TArray<FAshlarTableColumnSize> Numbers = {
		AshlarTable::MeasureColumn(EAshlarTableColumn::Number, 20.f, 40.f, Pad),
		AshlarTable::MeasureColumn(EAshlarTableColumn::Number, 20.f, 80.f, Pad),
	};
	Widths = AshlarTable::ColumnWidths(Numbers, 400.f);
	TestTrue(TEXT("number-only table fills the width"), FMath::IsNearlyEqual(Sum(Widths), 400.f, 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarCardGridTest, "Ashlar.Widgets.CardGridBreakpoints", AshlarLayoutTests::TestFlags)
bool FAshlarCardGridTest::RunTest(const FString&)
{
	// react-ui getRowConfiguration.
	TestTrue(TEXT("5 of 3"), AshlarCardGrid::RowConfiguration(5, 3) == TArray<int32>({ 3, 2 }));
	TestTrue(TEXT("7 of 3"), AshlarCardGrid::RowConfiguration(7, 3) == TArray<int32>({ 3, 2, 2 }));
	TestTrue(TEXT("8 of 3"), AshlarCardGrid::RowConfiguration(8, 3) == TArray<int32>({ 3, 2, 3 }));
	TestTrue(TEXT("3 of 2"), AshlarCardGrid::RowConfiguration(3, 2) == TArray<int32>({ 2, 1 }));

	// Wide: rows of the configuration.
	TArray<AshlarCardGrid::FCell> Cells = AshlarCardGrid::Layout(5, 3, 1000.f);
	TestEqual(TEXT("wide rows"), Cells.Last().Row, 1);
	TestEqual(TEXT("wide second row has two columns"), Cells.Last().Columns, 2);

	// 768px or less: two columns, an odd last card spans both.
	Cells = AshlarCardGrid::Layout(5, 3, 700.f);
	TestEqual(TEXT("two-column rows"), Cells.Last().Row, 2);
	TestEqual(TEXT("odd last card spans"), Cells.Last().Span, 2);
	TestEqual(TEXT("others do not"), Cells[3].Span, 1);

	// 480px or less: one column.
	Cells = AshlarCardGrid::Layout(4, 2, 420.f);
	TestEqual(TEXT("one column"), Cells.Last().Row, 3);
	TestEqual(TEXT("one column wide"), Cells.Last().Columns, 1);
	return true;
}

#endif
