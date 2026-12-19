#include "Charts/AshlarChartData.h"

#include <limits>
#include "Framework/Application/SlateApplication.h"
#include "Markdown/AshlarMarkdown.h"
#include "Misc/AutomationTest.h"
#include "Widgets/SAshlarChart.h"
#include "Widgets/SAshlarMarkdown.h"
#include "Widgets/SAshlarSelect.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/Text/SMultiLineEditableText.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AshlarUiTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;
}

// ---------------------------------------------------------------------------------------------
// Markdown

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMarkdownBlocksTest, "Ashlar.Markdown.Blocks", AshlarUiTests::TestFlags)
bool FAshlarMarkdownBlocksTest::RunTest(const FString&)
{
	const FString Source =
		TEXT("# Title\n")
		TEXT("First line\ncontinues here.\n\n")
		TEXT("- one\n- two\n  - nested\n")
		TEXT("3. three\n4) four\n\n")
		TEXT("```json\n{ \"a\": 1 }\n\n```\n")
		TEXT("> quoted\n> text\n\n")
		TEXT("---\n")
		TEXT("Tail");

	const TArray<FAshlarMdBlock> Blocks = AshlarMarkdown::Parse(Source);
	if (!TestEqual(TEXT("block count"), Blocks.Num(), 11))
	{
		for (const FAshlarMdBlock& B : Blocks)
		{
			AddInfo(FString::Printf(TEXT("%d '%s'"), static_cast<int32>(B.Type), *B.Text));
		}
		return false;
	}
	TestTrue(TEXT("heading"), Blocks[0].Type == EAshlarMdBlockType::Heading);
	TestEqual(TEXT("heading level"), Blocks[0].Level, 1);
	TestEqual(TEXT("paragraph joins lines"), Blocks[1].Text, TEXT("First line continues here."));
	TestTrue(TEXT("bullet"), Blocks[2].Type == EAshlarMdBlockType::ListItem);
	TestFalse(TEXT("unordered"), Blocks[2].bOrdered);
	TestEqual(TEXT("nested depth"), Blocks[4].Level, 1);
	TestEqual(TEXT("nested text"), Blocks[4].Text, TEXT("nested"));
	TestTrue(TEXT("ordered"), Blocks[5].bOrdered && Blocks[5].Number == 3);
	TestEqual(TEXT("paren marker"), Blocks[6].Number, 4);
	TestTrue(TEXT("code"), Blocks[7].Type == EAshlarMdBlockType::Code);
	TestEqual(TEXT("code language"), Blocks[7].Language, TEXT("json"));
	TestEqual(TEXT("code keeps blank lines"), Blocks[7].Text, TEXT("{ \"a\": 1 }\n"));
	TestFalse(TEXT("code closed"), Blocks[7].bOpen);
	TestEqual(TEXT("quote"), Blocks[8].Text, TEXT("quoted text"));
	TestTrue(TEXT("rule"), Blocks[9].Type == EAshlarMdBlockType::Rule);
	TestEqual(TEXT("tail"), Blocks[10].Text, TEXT("Tail"));

	// A fence still streaming stays open and keeps its partial body.
	const TArray<FAshlarMdBlock> Streaming = AshlarMarkdown::Parse(TEXT("```ts\nconst a = 1;"));
	TestTrue(TEXT("open fence"), Streaming.Num() == 1 && Streaming[0].bOpen && Streaming[0].Text == TEXT("const a = 1;"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMarkdownInlineTest, "Ashlar.Markdown.Inline", AshlarUiTests::TestFlags)
bool FAshlarMarkdownInlineTest::RunTest(const FString&)
{
	TestEqual(TEXT("bold"), AshlarMarkdown::ToRichText(TEXT("a **b** c")), TEXT("a <Ashlar.Markdown.b>b</> c"));
	TestEqual(TEXT("italic"), AshlarMarkdown::ToRichText(TEXT("*it* and _it_")), TEXT("<Ashlar.Markdown.i>it</> and <Ashlar.Markdown.i>it</>"));
	TestEqual(TEXT("code"), AshlarMarkdown::ToRichText(TEXT("use `x < y`")), TEXT("use <code>x &lt; y</>"));
	TestEqual(TEXT("link"), AshlarMarkdown::ToRichText(TEXT("[docs](https://a.b/c?d=1&e=2)")),
		TEXT("<a id=\"a\" style=\"Ashlar.Markdown.Hyperlink\" href=\"https://a.b/c?d=1&amp;e=2\">docs</>"));
	TestEqual(TEXT("escapes markup"), AshlarMarkdown::ToRichText(TEXT("<b>\"x\" & y</b>")), TEXT("&lt;b&gt;&quot;x&quot; &amp; y&lt;/b&gt;"));
	TestEqual(TEXT("snake_case is not italic"), AshlarMarkdown::ToRichText(TEXT("snake_case_name")), TEXT("snake_case_name"));
	TestEqual(TEXT("backslash escape"), AshlarMarkdown::ToRichText(TEXT("\\*literal\\*")), TEXT("*literal*"));

	// Streaming: unfinished markers stay literal until closed.
	TestEqual(TEXT("open bold"), AshlarMarkdown::ToRichText(TEXT("this is **bol")), TEXT("this is **bol"));
	TestEqual(TEXT("open link"), AshlarMarkdown::ToRichText(TEXT("see [docs](https://exa")), TEXT("see [docs](https://exa"));
	TestEqual(TEXT("open code"), AshlarMarkdown::ToRichText(TEXT("run `npm i")), TEXT("run `npm i"));
	TestEqual(TEXT("plain text"), AshlarMarkdown::ToPlainText(TEXT("**Bold** and [link](u) and `c`")), TEXT("Bold and link and c"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMarkdownStreamingWidgetTest, "Ashlar.Markdown.StreamingWidget", AshlarUiTests::TestFlags)
bool FAshlarMarkdownStreamingWidgetTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	const TSharedRef<SAshlarMarkdown> Widget = SNew(SAshlarMarkdown).Markdown(TEXT("# Report\nThe answer"));
	const int32 Created = Widget->GetBlockWidgetsCreated();
	TestEqual(TEXT("two blocks"), Created, 2);

	// Text streaming into the last paragraph updates in place.
	Widget->SetMarkdown(TEXT("# Report\nThe answer is"));
	Widget->SetMarkdown(TEXT("# Report\nThe answer is **42**"));
	TestEqual(TEXT("no new widgets while a paragraph grows"), Widget->GetBlockWidgetsCreated(), Created);

	// A new block appends one widget and keeps the rest.
	Widget->SetMarkdown(TEXT("# Report\nThe answer is **42**\n\n- first"));
	TestEqual(TEXT("one widget appended"), Widget->GetBlockWidgetsCreated(), Created + 1);
	TestEqual(TEXT("three blocks"), Widget->GetBlocks().Num(), 3);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Charts

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChartNormalizeTest, "Ashlar.Charts.Normalize", AshlarUiTests::TestFlags)
bool FAshlarChartNormalizeTest::RunTest(const FString&)
{
	FAshlarChartData In;
	In.Type = EAshlarChartType::Bar;
	In.Categories = { TEXT("A"), TEXT("B"), TEXT("C") };
	In.Series = {
		{ TEXT("Short"), { 1.0, std::numeric_limits<double>::quiet_NaN() } },
		{ TEXT(""), { 4.0, 5.0, 6.0, 7.0 } },
		{ TEXT("Empty"), {} },
	};
	const FAshlarChartData Out = AshlarChart::Normalize(In);
	if (!TestEqual(TEXT("empty series dropped"), Out.Series.Num(), 2))
	{
		return false;
	}
	TestTrue(TEXT("padded"), Out.Series[0].Values == TArray<double> { 1.0, 0.0, 0.0 });
	TestTrue(TEXT("trimmed"), Out.Series[1].Values == TArray<double> { 4.0, 5.0, 6.0 });
	TestEqual(TEXT("named"), Out.Series[1].Name, TEXT("Series 2"));

	FAshlarChartData Pie;
	Pie.Type = EAshlarChartType::Pie;
	Pie.Series = { { TEXT("S"), { 3.0, -2.0, TNumericLimits<double>::Max() * 10.0 } } };
	const FAshlarChartData PieOut = AshlarChart::Normalize(Pie);
	TestEqual(TEXT("categories synthesised"), PieOut.Categories.Num(), 3);
	TestTrue(TEXT("no negative slices, no infinities"), PieOut.Series[0].Values == TArray<double> { 3.0, 0.0, 0.0 });

	const TArray<double> Share = AshlarChart::Shares({ 1.0, 3.0, 0.0 });
	TestTrue(TEXT("shares"), FMath::IsNearlyEqual(Share[0], 0.25) && FMath::IsNearlyEqual(Share[1], 0.75) && Share[2] == 0.0);
	TestTrue(TEXT("shares of nothing"), AshlarChart::Shares({ 0.0, 0.0 }) == TArray<double> { 0.0, 0.0 });

	FAshlarChartData Stacked = Out;
	Stacked.bStacked = true;
	double Min = 0.0, Max = 0.0;
	AshlarChart::ValueRange(Stacked, Min, Max);
	TestTrue(TEXT("stacked range uses totals"), FMath::IsNearlyEqual(Max, 6.0) && FMath::IsNearlyZero(Min));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChartScaleTest, "Ashlar.Charts.ScaleAndFormat", AshlarUiTests::TestFlags)
bool FAshlarChartScaleTest::RunTest(const FString&)
{
	const FAshlarAxisScale A = AshlarChart::NiceScale(0.0, 78000.0, 5);
	TestTrue(TEXT("starts at zero"), A.Min == 0.0);
	TestTrue(TEXT("covers max"), A.Max >= 78000.0 && A.Max <= 100000.0);
	TestEqual(TEXT("round step"), A.Step, 20000.0);
	TestEqual(TEXT("ticks"), A.Ticks.Num(), 5);

	const FAshlarAxisScale B = AshlarChart::NiceScale(-12.0, 37.0, 6);
	TestTrue(TEXT("negative domain"), B.Min <= -12.0 && B.Max >= 37.0 && B.Ticks.Contains(0.0));

	const FAshlarAxisScale C = AshlarChart::NiceScale(3.5, 4.7, 5, false);
	TestTrue(TEXT("no forced zero"), C.Min >= 3.0 && C.Max <= 5.0);

	TestEqual(TEXT("K"), AshlarChart::FormatCompact(1234.0), TEXT("1.2K"));
	TestEqual(TEXT("exact K"), AshlarChart::FormatCompact(20000.0), TEXT("20K"));
	TestEqual(TEXT("M"), AshlarChart::FormatCompact(2500000.0), TEXT("2.5M"));
	TestEqual(TEXT("integer"), AshlarChart::FormatCompact(42.0), TEXT("42"));
	TestEqual(TEXT("decimal"), AshlarChart::FormatCompact(4.25), TEXT("4.25"));
	TestEqual(TEXT("template"), AshlarChart::FormatValue(1500.0, TEXT("${0}")), TEXT("$1.5K"));

	TestEqual(TEXT("one color"), AshlarChart::SeriesColors(1, EAshlarChartType::Bar).Num(), 1);
	const TArray<FLinearColor> Two = AshlarChart::SeriesColors(2, EAshlarChartType::Line);
	const TArray<FLinearColor> Three = AshlarChart::SeriesColors(3, EAshlarChartType::Line);
	TestTrue(TEXT("two distinct"), Two.Num() == 2 && !Two[0].Equals(Two[1]));
	TestTrue(TEXT("middle series takes the ramp center"), Three[1].Equals(AshlarChart::SeriesColors(1, EAshlarChartType::Bar)[0]));
	TestEqual(TEXT("wraps for many"), AshlarChart::SeriesColors(14, EAshlarChartType::Pie).Num(), 14);

	// Monotone interpolation never overshoots the data.
	const TArray<FVector2f> Curve = AshlarChart::MonotoneCurve({ { 0.f, 10.f }, { 10.f, 50.f }, { 20.f, 50.f }, { 30.f, 0.f } });
	bool bInside = true;
	for (const FVector2f& P : Curve)
	{
		bInside &= P.Y >= -0.001f && P.Y <= 50.001f;
	}
	TestTrue(TEXT("monotone curve stays in range"), bInside);
	TestEqual(TEXT("step curve points"), AshlarChart::StepCurve({ { 0.f, 1.f }, { 10.f, 2.f } }).Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChartWidgetUpdateTest, "Ashlar.Charts.WidgetUpdate", AshlarUiTests::TestFlags)
bool FAshlarChartWidgetUpdateTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	FAshlarChartData Data;
	Data.Type = EAshlarChartType::Line;
	Data.Categories = { TEXT("Mon"), TEXT("Tue") };
	Data.Series = { { TEXT("Visits"), { 3.0, 5.0 } } };
	const TSharedRef<SAshlarChart> Chart = SNew(SAshlarChart).Data(Data);

	// Streaming appends a category: the widget instance stays, the data grows.
	Data.Categories.Add(TEXT("Wed"));
	Data.Series[0].Values.Add(8.0);
	Chart->SetData(Data);
	TestEqual(TEXT("categories"), Chart->GetData().Categories.Num(), 3);
	TestTrue(TEXT("values"), Chart->GetData().Series[0].Values == TArray<double> { 3.0, 5.0, 8.0 });
	return true;
}

// ---------------------------------------------------------------------------------------------
// Controlled inputs keep user state

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarTextInputInPlaceTest, "Ashlar.Widgets.TextInputKeepsState", AshlarUiTests::TestFlags)
bool FAshlarTextInputInPlaceTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}

	const TSharedRef<SAshlarTextInput> Input = SNew(SAshlarTextInput).Value(TEXT("Hello world")).Placeholder(INVTEXT("Name"));
	const TSharedRef<SAshlarEditableText> Text = Input->GetEditableText();
	Text->GoTo(FTextLocation(0, 5));
	TestTrue(TEXT("caret placed"), Input->GetCaretLocation() == FTextLocation(0, 5));

	// The same value again (a streamed re-render) is a no-op.
	Input->SetValue(TEXT("Hello world"));
	TestEqual(TEXT("text kept"), Input->GetValue(), TEXT("Hello world"));
	TestTrue(TEXT("caret kept"), Input->GetCaretLocation() == FTextLocation(0, 5));

	// The user types; the stream keeps sending the old prop value.
	Text->SetText(FText::FromString(TEXT("Hello brave world")));
	Text->GoTo(FTextLocation(0, 11));
	Input->SetValue(TEXT("Hello world"));
	TestEqual(TEXT("user text survives an unchanged prop"), Input->GetValue(), TEXT("Hello brave world"));
	TestTrue(TEXT("user caret survives"), Input->GetCaretLocation() == FTextLocation(0, 11));

	// Other properties update in place, on the same widget, without touching text or caret.
	Input->SetPlaceholder(INVTEXT("Full name"));
	Input->SetSize(EAshlarControlSize::Large);
	Input->SetError(true);
	Input->SetPassword(false);
	TestTrue(TEXT("same text widget"), Input->GetEditableText() == Text);
	TestEqual(TEXT("text after prop updates"), Input->GetValue(), TEXT("Hello brave world"));
	TestTrue(TEXT("caret after prop updates"), Input->GetCaretLocation() == FTextLocation(0, 11));

	// A genuinely new value lands when the user is not editing.
	Input->SetValue(TEXT("New value"));
	TestEqual(TEXT("new value applied"), Input->GetValue(), TEXT("New value"));

	// Text area: same contract.
	const TSharedRef<SAshlarTextArea> Area = SNew(SAshlarTextArea).Value(TEXT("line one\nline two"));
	Area->GetEditableText()->GoTo(FTextLocation(1, 4));
	Area->SetValue(TEXT("line one\nline two"));
	Area->SetRows(5);
	TestTrue(TEXT("area caret kept"), Area->GetCaretLocation() == FTextLocation(1, 4));
	TestEqual(TEXT("area text kept"), Area->GetValue(), TEXT("line one\nline two"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSelectInPlaceTest, "Ashlar.Widgets.SelectKeepsState", AshlarUiTests::TestFlags)
bool FAshlarSelectInPlaceTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	TArray<FAshlarSelectOption> Options = { { TEXT("a"), INVTEXT("Alpha") }, { TEXT("b"), INVTEXT("Beta") } };
	const TSharedRef<SAshlarSelect> Select = SNew(SAshlarSelect).Options(Options).Value(TEXT("b"));
	Select->SetOptions(Options);
	TestEqual(TEXT("value kept on identical options"), Select->GetValue(), TEXT("b"));
	Options.Add({ TEXT("c"), INVTEXT("Gamma") });
	Select->SetOptions(Options);
	TestEqual(TEXT("value kept when options grow"), Select->GetValue(), TEXT("b"));
	return true;
}

#endif
