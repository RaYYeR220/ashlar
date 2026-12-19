#include "SAshlarGallery.h"

#include "Charts/AshlarChartData.h"
#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarChart.h"
#include "Widgets/SAshlarChoiceGroup.h"
#include "Widgets/SAshlarContent.h"
#include "Widgets/SAshlarDatePicker.h"
#include "Widgets/SAshlarImage.h"
#include "Widgets/SAshlarLayout.h"
#include "Widgets/SAshlarMarkdown.h"
#include "Widgets/SAshlarSelect.h"
#include "Widgets/SAshlarSlider.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "SAshlarStreamPage.h"

#define LOCTEXT_NAMESPACE "AshlarGallery"

TWeakPtr<SAshlarGallery> SAshlarGallery::Instance;

namespace AshlarGallery
{
	static constexpr float Gap = 16.f;

	/** A titled panel on the gallery canvas. */
	static TSharedRef<SWidget> Panel(const FText& Title, const FText& Caption, const TSharedRef<SWidget>& Content)
	{
		return SNew(SAshlarCard)
			.Title(Title)
			.Subtitle(Caption)
			.Padding(FMargin(AshlarTokens::SpaceL))
			[
				Content
			];
	}

	/** Equal-width columns. */
	static TSharedRef<SWidget> Row(std::initializer_list<TSharedRef<SWidget>> Cells, float BottomGap = Gap)
	{
		TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		int32 Index = 0;
		for (const TSharedRef<SWidget>& Cell : Cells)
		{
			Box->AddSlot()
			.FillWidth(1.f)
			.Padding(Index == 0 ? 0.f : Gap, 0.f, 0.f, BottomGap)
			[
				Cell
			];
			++Index;
		}
		return Box;
	}

	static TSharedRef<SWidget> Stack(std::initializer_list<TSharedRef<SWidget>> Items, float Spacing = AshlarTokens::SpaceM)
	{
		TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		int32 Index = 0;
		for (const TSharedRef<SWidget>& Item : Items)
		{
			Box->AddSlot().AutoHeight().Padding(0.f, Index == 0 ? 0.f : Spacing, 0.f, 0.f)[Item];
			++Index;
		}
		return Box;
	}

	static TSharedRef<SWidget> Inline(std::initializer_list<TSharedRef<SWidget>> Items, float Spacing = AshlarTokens::SpaceS)
	{
		TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
		int32 Index = 0;
		for (const TSharedRef<SWidget>& Item : Items)
		{
			Box->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Index == 0 ? 0.f : Spacing, 0.f, 0.f, 0.f)[Item];
			++Index;
		}
		return Box;
	}

	static TSharedRef<SWidget> Label(const FText& Text)
	{
		return Ashlar::Text(Text, EAshlarText::LabelSm, &FAshlarPalette::TextNeutralSecondary);
	}

	static FAshlarChartSeries Series(const TCHAR* Name, std::initializer_list<double> Values)
	{
		return FAshlarChartSeries { Name, TArray<double>(Values) };
	}
}

using namespace AshlarGallery;

void SAshlarGallery::Construct(const FArguments& InArgs)
{
	Pages.Add({ TEXT("Charts"), MakeChartsPage() });
	Pages.Add({ TEXT("Charts II"), MakeChartsPage2() });
	Pages.Add({ TEXT("Edges"), MakeEdgeChartsPage() });
	Pages.Add({ TEXT("Forms"), MakeFormsPage() });
	Pages.Add({ TEXT("Controls"), MakeControlsPage() });
	Pages.Add({ TEXT("Content"), MakeContentPage() });
	Pages.Add({ TEXT("Layout"), MakeLayoutPage() });
	// Kitchen-sink programs streamed through the renderer (unreal/AshlarDemo/Programs).
	AddProgramPage(TEXT("Report"), TEXT("Launch report (openui-chat)"), TEXT("chat-launch-report.oui"), EAshlarLibrary::Chat);
	AddProgramPage(TEXT("Trip"), TEXT("Trip planner (openui-chat)"), TEXT("chat-trip-planner.oui"), EAshlarLibrary::Chat);
	AddProgramPage(TEXT("Signup"), TEXT("Beta signup form (openui-chat)"), TEXT("chat-beta-signup.oui"), EAshlarLibrary::Chat);
	AddProgramPage(TEXT("Studio"), TEXT("Studio dashboard (openui-playground)"), TEXT("playground-studio-ops.oui"), EAshlarLibrary::Playground);

	TSharedRef<SWidgetSwitcher> PageSwitcher = SNew(SWidgetSwitcher);
	for (const FPage& Entry : Pages)
	{
		if (Entry.Stream.IsValid())
		{
			// Program pages scroll inside their own surface.
			PageSwitcher->AddSlot()[Entry.Widget.ToSharedRef()];
			PageScrolls.Add(nullptr);
			continue;
		}
		TSharedPtr<SScrollBox> PageScroll;
		PageSwitcher->AddSlot()
		[
			SAssignNew(PageScroll, SScrollBox)
			.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
			+ SScrollBox::Slot()
			.Padding(AshlarTokens::SpaceXl, AshlarTokens::SpaceXl, AshlarTokens::SpaceXl, AshlarTokens::Space3xl)
			[
				Entry.Widget.ToSharedRef()
			]
		];
		PageScrolls.Add(PageScroll);
	}
	Switcher = PageSwitcher;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAshlarStyle::BrushAttr("Ashlar.Surface.Background"))
		.Padding(0.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				MakeHeader()
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SAshlarSeparator)
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				// A narrow frame (Ashlar.Page name~480) shows pages at the width of a side panel.
				SAssignNew(PageFrame, SBox)
				[
					SAssignNew(PageWidth, SBox)
					[
						PageSwitcher
					]
				]
			]
		]
	];

	Instance = SharedThis(this);
}

TSharedRef<SWidget> SAshlarGallery::MakeHeader()
{
	TSharedRef<SHorizontalBox> Nav = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < Pages.Num(); ++Index)
	{
		TSharedPtr<SAshlarButton> Button;
		Nav->AddSlot()
		.AutoWidth()
		.Padding(Index == 0 ? 0.f : AshlarTokens::Space2xs, 0.f, 0.f, 0.f)
		[
			SAssignNew(Button, SAshlarButton)
			.Text(FText::FromString(Pages[Index].Name))
			.Variant(Index == Page ? EAshlarButtonVariant::Secondary : EAshlarButtonVariant::Tertiary)
			.Size(EAshlarButtonSize::Small)
			.OnClicked(FSimpleDelegate::CreateSPLambda(this, [this, Index]() { SetPage(Index); }))
		];
		NavButtons.Add(Button);
	}

	TSharedPtr<SAshlarButton> ThemeButton;
	TSharedRef<SWidget> Header =
		SNew(SBox)
		.HeightOverride(60.f)
		.Padding(AshlarTokens::SpaceXl, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				Ashlar::Text(LOCTEXT("Brand", "Ashlar"), EAshlarText::HeadingSm)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(AshlarTokens::SpaceS, 2.f, AshlarTokens::Space2xl, 0.f)
			[
				Ashlar::Text(LOCTEXT("Subtitle", "native OpenUI renderer"), EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				Nav
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SAssignNew(ThemeButton, SAshlarButton)
				.Variant(EAshlarButtonVariant::Secondary)
				.Size(EAshlarButtonSize::Small)
				.Icon(FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? EAshlarIcon::Sun : EAshlarIcon::Moon)
				.Text_Lambda([]() { return FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? LOCTEXT("Light", "Light") : LOCTEXT("Dark", "Dark"); })
				.OnClicked(FSimpleDelegate::CreateLambda([]() { FAshlarStyle::ToggleTheme(); }))
			]
		];

	const TWeakPtr<SAshlarButton> WeakTheme = ThemeButton;
	FAshlarStyle::OnThemeChanged().AddSPLambda(this, [WeakTheme]()
	{
		if (const TSharedPtr<SAshlarButton> Button = WeakTheme.Pin())
		{
			Button->SetIcon(FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? EAshlarIcon::Sun : EAshlarIcon::Moon);
		}
	});
	return Header;
}

FString SAshlarGallery::GetPageName(int32 Index) const
{
	return Pages.IsValidIndex(Index) ? Pages[Index].Name : FString();
}

void SAshlarGallery::SetPage(int32 Index)
{
	if (!Pages.IsValidIndex(Index))
	{
		return;
	}
	Page = Index;
	Switcher->SetActiveWidgetIndex(Index);
	if (Pages[Index].Stream.IsValid())
	{
		Pages[Index].Stream->ShowAt(1.f);
	}
	for (int32 Nav = 0; Nav < NavButtons.Num(); ++Nav)
	{
		NavButtons[Nav]->SetVariant(Nav == Page ? EAshlarButtonVariant::Secondary : EAshlarButtonVariant::Tertiary);
	}
	ReplayAnimations();
}

void SAshlarGallery::AddProgramPage(const FString& Name, const FString& Title, const FString& File, EAshlarLibrary Library)
{
	TSharedRef<SAshlarStreamPage> Stream = SNew(SAshlarStreamPage).Title(Title).ProgramFile(File).Library(Library);
	Pages.Add({ Name, Stream, Stream });
}

bool SAshlarGallery::SetPage(const FString& NameOrIndex)
{
	// Modifiers for screenshots: "~480" frames the page 480px wide, "+900" scrolls it 900px.
	FString Request = NameOrIndex;
	FString Modifier;
	float Width = 0.f;
	float ScrollOffset = 0.f;
	if (Request.Split(TEXT("~"), &Request, &Modifier))
	{
		FString Rest;
		if (Modifier.Split(TEXT("+"), &Modifier, &Rest))
		{
			Request += TEXT("+") + Rest;
		}
		Width = FCString::Atof(*Modifier);
	}
	if (Request.Split(TEXT("+"), &Request, &Modifier))
	{
		ScrollOffset = FCString::Atof(*Modifier);
	}
	PageFrame->SetHAlign(Width > 0.f ? HAlign_Center : HAlign_Fill);
	PageWidth->SetWidthOverride(Width > 0.f ? FOptionalSize(Width) : FOptionalSize());
	if (!SetPageAndStream(Request))
	{
		return false;
	}
	if (Pages[Page].Stream.IsValid())
	{
		Pages[Page].Stream->SetScrollOffset(ScrollOffset);
	}
	else if (PageScrolls.IsValidIndex(Page) && PageScrolls[Page].IsValid())
	{
		PageScrolls[Page]->SetScrollOffset(ScrollOffset);
	}
	return true;
}

bool SAshlarGallery::SetPageAndStream(const FString& NameOrIndex)
{
	// "report@40": a program page held 40% of the way through its stream.
	FString Name = NameOrIndex;
	FString Percent;
	if (NameOrIndex.Split(TEXT("@"), &Name, &Percent))
	{
		const bool bFound = SetPageAndStream(Name);
		if (bFound && Pages[Page].Stream.IsValid())
		{
			Pages[Page].Stream->ShowAt(FCString::Atof(*Percent) / 100.f);
		}
		return bFound;
	}
	if (NameOrIndex.IsNumeric())
	{
		const int32 Index = FCString::Atoi(*NameOrIndex);
		SetPage(Index);
		return Pages.IsValidIndex(Index);
	}
	const FString Wanted = NameOrIndex.Replace(TEXT("_"), TEXT(" "));
	for (int32 Index = 0; Index < Pages.Num(); ++Index)
	{
		if (Pages[Index].Name.Equals(Wanted, ESearchCase::IgnoreCase) || Pages[Index].Name.Replace(TEXT(" "), TEXT("")).Equals(NameOrIndex, ESearchCase::IgnoreCase))
		{
			SetPage(Index);
			return true;
		}
	}
	return false;
}

void SAshlarGallery::SetShowcase(bool bEnabled)
{
	bShowcase = bEnabled;
	const FString Name = GetPageName(Page);
	ShowcaseBar->SetPinnedHover(bEnabled && Name == TEXT("Charts") ? TOptional<FVector2f>(FVector2f(0.7f, 0.45f)) : TOptional<FVector2f>());
	ShowcaseLine->SetPinnedHover(bEnabled && Name == TEXT("Charts") ? TOptional<FVector2f>(FVector2f(0.66f, 0.35f)) : TOptional<FVector2f>());
	ShowcaseDonut->SetPinnedHover(bEnabled && Name == TEXT("Charts II") ? TOptional<FVector2f>(FVector2f(0.17f, 0.5f)) : TOptional<FVector2f>());
	if (bEnabled && Name == TEXT("Forms") && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocus(ShowcaseInput->GetEditableText(), EFocusCause::SetDirectly);
	}
	ShowcaseSelect->SetOpen(bEnabled && Name == TEXT("Forms"), false);
}

void SAshlarGallery::ReplayAnimations()
{
	for (const TWeakPtr<SAshlarChart>& Weak : Charts)
	{
		if (const TSharedPtr<SAshlarChart> ChartWidget = Weak.Pin())
		{
			ChartWidget->ReplayAnimation();
		}
	}
}

TSharedRef<SAshlarChart> SAshlarGallery::Chart(const FAshlarChartData& Data, float Height)
{
	TSharedRef<SAshlarChart> Widget = SNew(SAshlarChart).Data(Data).Height(Height);
	Charts.Add(Widget);
	return Widget;
}

// ---------------------------------------------------------------------------------------------
// Charts

TSharedRef<SWidget> SAshlarGallery::MakeChartsPage()
{
	const TArray<FString> Quarters = { TEXT("Q1 '25"), TEXT("Q2 '25"), TEXT("Q3 '25"), TEXT("Q4 '25"), TEXT("Q1 '26"), TEXT("Q2 '26") };
	const TArray<FString> Months = { TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"), TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec") };

	FAshlarChartData Grouped;
	Grouped.Type = EAshlarChartType::Bar;
	Grouped.Categories = Quarters;
	Grouped.Series = { Series(TEXT("Revenue"), { 42000, 51000, 48500, 63000, 71500, 78000 }), Series(TEXT("Costs"), { 31000, 33500, 35200, 39800, 41000, 44500 }) };
	Grouped.ValueFormat = TEXT("${0}");

	FAshlarChartData Stacked = Grouped;
	Stacked.bStacked = true;
	Stacked.Series = { Series(TEXT("Self-serve"), { 120, 140, 152, 171, 190, 214 }), Series(TEXT("Sales-led"), { 64, 70, 81, 88, 97, 103 }), Series(TEXT("Partners"), { 22, 25, 31, 36, 44, 52 }) };
	Stacked.ValueFormat.Reset();

	FAshlarChartData Line;
	Line.Type = EAshlarChartType::Line;
	Line.Categories = Months;
	Line.Series = { Series(TEXT("This year"), { 1.2, 1.5, 1.9, 2.4, 2.2, 2.9, 3.4, 3.1, 3.8, 4.4, 4.9, 5.6 }), Series(TEXT("Last year"), { 0.8, 0.9, 1.2, 1.3, 1.6, 1.7, 1.9, 2.1, 2.0, 2.4, 2.6, 3.0 }) };
	Line.ValueFormat = TEXT("{0}M");

	FAshlarChartData Area;
	Area.Type = EAshlarChartType::Area;
	Area.Categories = Months;
	Area.Series = { Series(TEXT("Sessions"), { 3200, 3600, 3400, 4100, 4800, 4600, 5200, 6100, 5800, 6600, 7200, 7900 }) };

	FAshlarChartData Horizontal;
	Horizontal.Type = EAshlarChartType::HorizontalBar;
	Horizontal.Categories = { TEXT("Search"), TEXT("Direct"), TEXT("Referral"), TEXT("Social") };
	Horizontal.Series = { Series(TEXT("Visits"), { 48200, 31600, 18900, 12400 }) };

	FAshlarChartData Scatter;
	Scatter.Type = EAshlarChartType::Scatter;
	Scatter.XLabel = TEXT("Price ($)");
	Scatter.YLabel = TEXT("Rating");
	Scatter.ScatterSeries = {
		{ TEXT("Laptops"), { { 899, 4.1 }, { 1199, 4.4 }, { 1499, 4.6 }, { 999, 3.9 }, { 1799, 4.7 }, { 1299, 4.2 }, { 749, 3.6 } } },
		{ TEXT("Tablets"), { { 329, 4.0 }, { 449, 4.3 }, { 599, 4.5 }, { 799, 4.6 }, { 279, 3.5 }, { 529, 4.1 } } },
	};

	return Stack({
		Row({
			Panel(LOCTEXT("BarTitle", "Revenue vs. costs"), LOCTEXT("BarCaption", "BarChart, grouped"), SAssignNew(ShowcaseBar, SAshlarChart).Data(Grouped).Height(230.f)),
			Panel(LOCTEXT("StackTitle", "New accounts by channel"), LOCTEXT("StackCaption", "BarChart, stacked"), Chart(Stacked, 230.f)),
			Panel(LOCTEXT("LineTitle", "Monthly active users"), LOCTEXT("LineCaption", "LineChart, natural curve"), SAssignNew(ShowcaseLine, SAshlarChart).Data(Line).Height(230.f)),
		}),
		Row({
			Panel(LOCTEXT("AreaTitle", "Sessions"), LOCTEXT("AreaCaption", "AreaChart"), Chart(Area, 220.f)),
			Panel(LOCTEXT("HBarTitle", "Traffic sources"), LOCTEXT("HBarCaption", "HorizontalBarChart"), Chart(Horizontal, 220.f)),
			Panel(LOCTEXT("ScatterTitle", "Price vs. rating"), LOCTEXT("ScatterCaption", "ScatterChart"), Chart(Scatter, 220.f)),
		}, 0.f),
	}, 0.f);
}

TSharedRef<SWidget> SAshlarGallery::MakeChartsPage2()
{
	FAshlarChartData Pie;
	Pie.Type = EAshlarChartType::Pie;
	Pie.Categories = { TEXT("Compute"), TEXT("Storage"), TEXT("Network"), TEXT("Support"), TEXT("Other") };
	Pie.Series = { Series(TEXT("Spend"), { 46, 21, 14, 11, 8 }) };
	Pie.ValueFormat = TEXT("{0}%");

	FAshlarChartData Donut = Pie;
	Donut.bDonut = true;
	Donut.Categories = { TEXT("Chrome"), TEXT("Safari"), TEXT("Firefox"), TEXT("Edge") };
	Donut.Series = { Series(TEXT("Users"), { 6120, 2890, 1240, 980 }) };
	Donut.ValueFormat.Reset();

	FAshlarChartData Radial;
	Radial.Type = EAshlarChartType::Radial;
	Radial.Categories = { TEXT("Design"), TEXT("Build"), TEXT("Test"), TEXT("Launch") };
	Radial.Series = { Series(TEXT("Progress"), { 92, 74, 51, 23 }) };
	Radial.ValueFormat = TEXT("{0}%");

	FAshlarChartData Radar;
	Radar.Type = EAshlarChartType::Radar;
	Radar.bFilled = true;
	Radar.Categories = { TEXT("Speed"), TEXT("Battery"), TEXT("Camera"), TEXT("Display"), TEXT("Price"), TEXT("Storage") };
	Radar.Series = { Series(TEXT("Model A"), { 82, 64, 90, 76, 58, 70 }), Series(TEXT("Model B"), { 70, 88, 66, 84, 80, 60 }) };

	FAshlarChartData Semi;
	Semi.Type = EAshlarChartType::Pie;
	Semi.bDonut = true;
	Semi.bSemicircle = true;
	Semi.bShowLegend = true;
	Semi.Categories = { TEXT("Done"), TEXT("In review"), TEXT("Open") };
	Semi.Series = { Series(TEXT("Tasks"), { 58, 17, 25 }) };

	FAshlarChartData StackedBar;
	StackedBar.Type = EAshlarChartType::SingleStackedBar;
	StackedBar.Categories = { TEXT("Rent"), TEXT("Payroll"), TEXT("Software"), TEXT("Travel"), TEXT("Other") };
	StackedBar.Series = { Series(TEXT("Budget"), { 18000, 42000, 9500, 6200, 3100 }) };
	StackedBar.ValueFormat = TEXT("${0}");

	return Stack({
		Row({
			Panel(LOCTEXT("PieTitle", "Cloud spend"), LOCTEXT("PieCaption", "PieChart"), Chart(Pie, 230.f)),
			Panel(LOCTEXT("DonutTitle", "Browsers"), LOCTEXT("DonutCaption", "PieChart, donut"), SAssignNew(ShowcaseDonut, SAshlarChart).Data(Donut).Height(230.f)),
			Panel(LOCTEXT("RadialTitle", "Release readiness"), LOCTEXT("RadialCaption", "RadialChart"), Chart(Radial, 230.f)),
		}),
		Row({
			Panel(LOCTEXT("RadarTitle", "Phone comparison"), LOCTEXT("RadarCaption", "RadarChart, filled"), Chart(Radar, 250.f)),
			Panel(LOCTEXT("SemiTitle", "Sprint status"), LOCTEXT("SemiCaption", "PieChart, donut, semicircle"), Chart(Semi, 200.f)),
			Panel(LOCTEXT("StackedBarTitle", "Monthly budget"), LOCTEXT("StackedBarCaption", "SingleStackedBarChart"), Chart(StackedBar, 28.f)),
		}, 0.f),
	}, 0.f);
}

// ---------------------------------------------------------------------------------------------
// Edges: the charts on data that does not fit (long and many labels, one point, negatives)

TSharedRef<SWidget> SAshlarGallery::MakeEdgeChartsPage()
{
	const TArray<FString> Posts = {
		TEXT("I rebuilt my whole UI in Slate and it finally runs well on my mid-range GPU - settings inside"),
		TEXT("PCG + World Partition: 16 km of forest in a weekend"),
		TEXT("MetaHuman Animator on a phone capture, start to finish"),
		TEXT("Lumen in interiors: what fixed our light leaks"),
		TEXT("Mover 2.0 vs Character Movement for a co-op prototype"),
		TEXT("Nanite foliage, a month later"),
	};

	FAshlarChartData LongBars;
	LongBars.Type = EAshlarChartType::Bar;
	LongBars.Categories = Posts;
	LongBars.Series = { Series(TEXT("Score"), { 2410, 1876, 1533, 1204, 987, 742 }) };
	LongBars.XLabel = TEXT("Post");
	LongBars.YLabel = TEXT("Score");

	FAshlarChartData Daily;
	Daily.Type = EAshlarChartType::Bar;
	Daily.bStacked = true;
	for (int32 Day = 1; Day <= 30; ++Day)
	{
		Daily.Categories.Add(FString::Printf(TEXT("Nov %d"), Day));
	}
	Daily.Series = { { TEXT("Steam"), {} }, { TEXT("Console"), {} } };
	for (int32 Day = 0; Day < 30; ++Day)
	{
		Daily.Series[0].Values.Add(4000.0 + 2600.0 * FMath::Sin(Day * 0.45) + 90.0 * Day);
		Daily.Series[1].Values.Add(1800.0 + 900.0 * FMath::Cos(Day * 0.3));
	}

	FAshlarChartData Negative;
	Negative.Type = EAshlarChartType::Line;
	Negative.Categories = { TEXT("Before the patch"), TEXT("After the patch") };
	Negative.Series = { Series(TEXT("Net sentiment"), { -42, 18 }), Series(TEXT("Refund delta"), { 12, -7 }) };
	Negative.bShowDots = true;

	FAshlarChartData Single;
	Single.Type = EAshlarChartType::Area;
	Single.Categories = { TEXT("Launch day") };
	Single.Series = { Series(TEXT("Concurrent players"), { 41870 }) };

	FAshlarChartData NegativeBars;
	NegativeBars.Type = EAshlarChartType::Bar;
	NegativeBars.Categories = { TEXT("Q1"), TEXT("Q2"), TEXT("Q3"), TEXT("Q4") };
	NegativeBars.Series = { Series(TEXT("Operating margin"), { -1250000, -320000, 410000, 1875000 }) };
	NegativeBars.ValueFormat = TEXT("${0}");
	NegativeBars.YLabel = TEXT("Operating margin after platform fees and refunds (USD)");

	FAshlarChartData LongHorizontal;
	LongHorizontal.Type = EAshlarChartType::HorizontalBar;
	LongHorizontal.Categories = { TEXT("Players who finished the tutorial and the first dungeon"), TEXT("Steam Deck verified sessions"), TEXT("Returned on day 7") };
	LongHorizontal.Series = { Series(TEXT("This build"), { 0.72, 0.41, 0.33 }), Series(TEXT("Last build"), { 0.64, 0.38, 0.29 }) };

	FAshlarChartData ManySlices;
	ManySlices.Type = EAshlarChartType::Pie;
	ManySlices.Categories = { TEXT("Steam (PC and Steam Deck)"), TEXT("PlayStation Store"), TEXT("Xbox and Game Pass"), TEXT("Nintendo eShop"), TEXT("Epic Games Store"),
		TEXT("GOG"), TEXT("itch.io"), TEXT("Humble"), TEXT("Retail keys"), TEXT("Press and influencers"), TEXT("Family sharing"), TEXT("Other") };
	ManySlices.Series = { Series(TEXT("Players"), { 61, 14, 9, 5, 3, 2, 1.5, 1.2, 1, 0.8, 0.7, 0.8 }) };

	FAshlarChartData LongRadar;
	LongRadar.Type = EAshlarChartType::Radar;
	LongRadar.Categories = { TEXT("Frame pacing"), TEXT("Loading times on HDD"), TEXT("Controller support"), TEXT("Accessibility options"), TEXT("Localisation"),
		TEXT("Save reliability"), TEXT("Network stability"), TEXT("Memory") };
	LongRadar.Series = { Series(TEXT("Steam Deck"), { 70, 45, 92, 60, 80, 88, 75, 58 }), Series(TEXT("Windows"), { 85, 70, 80, 60, 80, 90, 78, 74 }) };

	FAshlarChartData BigScatter;
	BigScatter.Type = EAshlarChartType::Scatter;
	BigScatter.XLabel = TEXT("Marketing spend per region");
	BigScatter.YLabel = TEXT("Wishlists");
	BigScatter.ValueFormat = TEXT("{0} wishlists");
	BigScatter.ScatterSeries = {
		{ TEXT("Europe"), { { 12000, 48000 }, { 30000, 120000 }, { 52000, 160000 }, { -4000, 9000 } } },
		{ TEXT("North America"), { { 22000, 61000 }, { 48000, 190000 }, { 90000, 240000 } } },
	};

	FAshlarChartData LongStacked;
	LongStacked.Type = EAshlarChartType::SingleStackedBar;
	LongStacked.Categories = { TEXT("Engineering salaries"), TEXT("Outsourced art"), TEXT("Audio and music licensing"), TEXT("Marketing"), TEXT("Platform certification"),
		TEXT("Localisation"), TEXT("Legal"), TEXT("Contingency") };
	LongStacked.Series = { Series(TEXT("Budget"), { 420000, 180000, 45000, 120000, 30000, 25000, 15000, 40000 }) };
	LongStacked.ValueFormat = TEXT("${0}");

	FAshlarChartData LongRadial;
	LongRadial.Type = EAshlarChartType::Radial;
	LongRadial.Categories = { TEXT("Certification checklist for every console"), TEXT("Store pages"), TEXT("Day-one patch"), TEXT("Press kit") };
	LongRadial.Series = { Series(TEXT("Done"), { 64, 100, 35, 90 }) };
	LongRadial.ValueFormat = TEXT("{0}%");

	return Stack({
		Row({
			Panel(LOCTEXT("LongBarsTitle", "Top posts"), LOCTEXT("LongBarsCaption", "Long category labels: truncated, full text on hover"), Chart(LongBars, 240.f)),
			Panel(LOCTEXT("DailyTitle", "Daily units"), LOCTEXT("DailyCaption", "30 categories: every n-th label"), Chart(Daily, 240.f)),
			Panel(LOCTEXT("NegativeTitle", "Sentiment"), LOCTEXT("NegativeCaption", "Two points, negative values"), Chart(Negative, 240.f)),
		}),
		Row({
			Panel(LOCTEXT("SingleTitle", "Peak"), LOCTEXT("SingleCaption", "A single point"), Chart(Single, 220.f)),
			Panel(LOCTEXT("NegBarsTitle", "Margin"), LOCTEXT("NegBarsCaption", "Negative bars, a long axis title"), Chart(NegativeBars, 220.f)),
			Panel(LOCTEXT("LongHBarTitle", "Retention"), LOCTEXT("LongHBarCaption", "Long row labels"), Chart(LongHorizontal, 220.f)),
		}),
		Row({
			Panel(LOCTEXT("ManySlicesTitle", "Where players came from"), LOCTEXT("ManySlicesCaption", "12 slices: the side legend scrolls"), Chart(ManySlices, 230.f)),
			Panel(LOCTEXT("LongRadarTitle", "Platform review"), LOCTEXT("LongRadarCaption", "Eight long axis names"), Chart(LongRadar, 250.f)),
			Panel(LOCTEXT("BigScatterTitle", "Spend vs. wishlists"), LOCTEXT("BigScatterCaption", "Wide value labels"), Chart(BigScatter, 230.f)),
		}),
		Row({
			Panel(LOCTEXT("LongStackedTitle", "Budget"), LOCTEXT("LongStackedCaption", "Eight long names in the legend"), Chart(LongStacked, 28.f)),
			Panel(LOCTEXT("LongRadialTitle", "Launch readiness"), LOCTEXT("LongRadialCaption", "Long names in the side legend"), Chart(LongRadial, 230.f)),
		}, 0.f),
	}, 0.f);
}

// ---------------------------------------------------------------------------------------------
// Forms

TSharedRef<SWidget> SAshlarGallery::MakeFormsPage()
{
	auto Field = [](const FText& LabelText, const TSharedRef<SWidget>& Control, const FText& Hint = FText::GetEmpty())
	{
		TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Ashlar::Text(LabelText, EAshlarText::Body)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)[Control];
		if (!Hint.IsEmpty())
		{
			Box->AddSlot().AutoHeight().Padding(0.f, AshlarTokens::SpaceXs, 0.f, 0.f)[Ashlar::Text(Hint, EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary)];
		}
		return StaticCastSharedRef<SWidget>(Box);
	};

	const TArray<FAshlarSelectOption> Regions = {
		{ TEXT("eu"), LOCTEXT("EU", "Europe (Frankfurt)") },
		{ TEXT("us"), LOCTEXT("US", "US East (Virginia)") },
		{ TEXT("ap"), LOCTEXT("AP", "Asia Pacific (Tokyo)") },
	};

	FAshlarDateSelection Range;
	Range.Start = FDateTime(2026, 12, 8);
	Range.End = FDateTime(2026, 12, 12);
	FAshlarDateSelection Single;
	Single.Start = FDateTime(2026, 12, 19);

	TSharedRef<SWidget> Inputs = Stack({
		Field(LOCTEXT("Email", "Work email"), SAssignNew(ShowcaseInput, SAshlarTextInput).Value(TEXT("ada@northwind.dev")).Placeholder(LOCTEXT("EmailPh", "you@company.com"))),
		Field(LOCTEXT("Password", "Password"), SNew(SAshlarTextInput).Value(TEXT("correct horse")).Password(true), LOCTEXT("PasswordHint", "At least 12 characters.")),
		Field(LOCTEXT("Domain", "Custom domain"), SNew(SAshlarTextInput).Value(TEXT("northwind..app")).Error(true), LOCTEXT("DomainError", "That domain is not valid.")),
	}, AshlarTokens::SpaceL);

	TSharedRef<SWidget> Selects = Stack({
		Field(LOCTEXT("Name", "Project name"), SNew(SAshlarTextInput).Value(TEXT("Northwind dashboard")).Placeholder(LOCTEXT("NamePh", "My project"))),
		Field(LOCTEXT("Region", "Region"), SAssignNew(ShowcaseSelect, SAshlarSelect).Options(Regions).Value(TEXT("eu"))),
		Field(LOCTEXT("Plan", "Plan"), SNew(SAshlarSelect).Options({ { TEXT("free"), LOCTEXT("Free", "Free") }, { TEXT("pro"), LOCTEXT("Pro", "Pro") } }).Placeholder(LOCTEXT("PlanPh", "Choose a plan"))),
		Field(LOCTEXT("Notes", "Notes"), SNew(SAshlarTextArea).Placeholder(LOCTEXT("NotesPh", "Anything the team should know")).Rows(3)),
		Field(LOCTEXT("Launch", "Launch date"), SNew(SAshlarDatePicker).Selection(Single)),
	}, AshlarTokens::SpaceL);

	TSharedRef<SWidget> Calendar =
		SNew(SBox)
		.HAlign(HAlign_Left)
		[
		SNew(SAshlarPanel)
		.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
		.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderInteractive))
		.Radius(AshlarTokens::Radius3xl)
		.Padding(AshlarTokens::SpaceL)
		.HAlign(HAlign_Left)
		[
			SNew(SAshlarCalendar).Mode(EAshlarDateMode::Range).Selection(Range).Today(FDateTime(2026, 12, 19))
		]
		];

	return Row({
		Panel(LOCTEXT("InputsTitle", "Text inputs"), LOCTEXT("InputsCaption", "Input, password, error state"), Inputs),
		Panel(LOCTEXT("SelectTitle", "Select, text area, date"), LOCTEXT("SelectCaption", "Select, TextArea, DatePicker"), Selects),
		Panel(LOCTEXT("CalendarTitle", "Date range"), LOCTEXT("CalendarCaption", "DatePicker calendar, range mode"), Calendar),
	}, 0.f);
}

TSharedRef<SWidget> SAshlarGallery::MakeControlsPage()
{
	auto Field = [](const FText& LabelText, const TSharedRef<SWidget>& Control)
	{
		return Stack({ Ashlar::Text(LabelText, EAshlarText::Body), Control }, AshlarTokens::SpaceS);
	};

	TSharedRef<SWidget> Sliders = Stack({
		Field(LOCTEXT("Budget", "Monthly budget"), SNew(SAshlarSlider).Min(0.f).Max(5000.f).Values({ 1800.f }).Format(TEXT("${0}"))),
		Field(LOCTEXT("Seats", "Seats"), SNew(SAshlarSlider).Min(1.f).Max(10.f).Step(1.f).Values({ 4.f })),
		Field(LOCTEXT("PriceRange", "Price range"), SNew(SAshlarSlider).Min(0.f).Max(1000.f).Step(50.f).Values({ 200.f, 650.f }).Format(TEXT("${0}"))),
	}, AshlarTokens::SpaceL);

	TSharedRef<SWidget> Choices = Stack({
		SNew(SAshlarChoiceGroup).Kind(EAshlarChoiceKind::CheckBox).Items({
			{ TEXT("email"), LOCTEXT("EmailN", "Email digests"), LOCTEXT("EmailND", "A summary every Monday.") },
			{ TEXT("push"), LOCTEXT("Push", "Push notifications") },
			{ TEXT("sms"), LOCTEXT("Sms", "SMS alerts"), FText::GetEmpty(), true },
		}).Selected({ TEXT("email") }),
		SNew(SAshlarChoiceGroup).Kind(EAshlarChoiceKind::Radio).Variant(EAshlarSurfaceVariant::Card).Items({
			{ TEXT("monthly"), LOCTEXT("Monthly", "Monthly"), LOCTEXT("MonthlyD", "$24 per seat") },
			{ TEXT("yearly"), LOCTEXT("Yearly", "Yearly"), LOCTEXT("YearlyD", "$19 per seat, billed annually") },
		}).Selected({ TEXT("yearly") }),
		SNew(SAshlarChoiceGroup).Kind(EAshlarChoiceKind::Switch).Variant(EAshlarSurfaceVariant::Sunk).Items({
			{ TEXT("sso"), LOCTEXT("Sso", "Single sign-on") },
			{ TEXT("audit"), LOCTEXT("Audit", "Audit log") },
		}).Selected({ TEXT("sso") }),
	}, AshlarTokens::SpaceL);

	auto ButtonRow = [](EAshlarButtonVariant Variant, bool bDestructive)
	{
		return Inline({
			SNew(SAshlarButton).Variant(Variant).Destructive(bDestructive).Size(EAshlarButtonSize::Large).Text(bDestructive ? LOCTEXT("Delete", "Delete") : LOCTEXT("Continue", "Continue")),
			SNew(SAshlarButton).Variant(Variant).Destructive(bDestructive).Size(EAshlarButtonSize::Medium).Text(bDestructive ? LOCTEXT("Remove", "Remove") : LOCTEXT("Save", "Save changes")),
			SNew(SAshlarButton).Variant(Variant).Destructive(bDestructive).Size(EAshlarButtonSize::Small).Icon(bDestructive ? EAshlarIcon::Close : EAshlarIcon::Plus).Text(bDestructive ? LOCTEXT("Revoke", "Revoke") : LOCTEXT("Add", "Add")),
			SNew(SAshlarButton).Variant(Variant).Destructive(bDestructive).Size(EAshlarButtonSize::ExtraSmall).Text(LOCTEXT("Small", "Small")),
		});
	};

	TSharedPtr<SAshlarButton> Disabled;
	TSharedRef<SWidget> Buttons = Stack({
		ButtonRow(EAshlarButtonVariant::Primary, false),
		ButtonRow(EAshlarButtonVariant::Secondary, false),
		ButtonRow(EAshlarButtonVariant::Tertiary, false),
		ButtonRow(EAshlarButtonVariant::Primary, true),
		ButtonRow(EAshlarButtonVariant::Secondary, true),
		Inline({
			SAssignNew(Disabled, SAshlarButton).Text(LOCTEXT("Disabled", "Disabled")),
			SNew(SAshlarButton).Variant(EAshlarButtonVariant::Secondary).IconOnly(true).Icon(EAshlarIcon::Copy).Text(LOCTEXT("CopyTip", "Copy")),
			SNew(SAshlarButton).Variant(EAshlarButtonVariant::Secondary).TrailingIcon(EAshlarIcon::ChevronRight).Text(LOCTEXT("Next", "Next step")),
		}),
	}, AshlarTokens::SpaceM);
	Disabled->SetEnabled(false);

	auto TagRow = [](EAshlarTagSize Size)
	{
		return Inline({
			SNew(SAshlarTag).Size(Size).Tone(EAshlarTone::Neutral).Text(LOCTEXT("TagNeutral", "Draft")),
			SNew(SAshlarTag).Size(Size).Tone(EAshlarTone::Info).Icon(EAshlarIcon::Info).Text(LOCTEXT("TagInfo", "Beta")),
			SNew(SAshlarTag).Size(Size).Tone(EAshlarTone::Success).Icon(EAshlarIcon::Check).Text(LOCTEXT("TagOk", "Paid")),
			SNew(SAshlarTag).Size(Size).Tone(EAshlarTone::Warning).Text(LOCTEXT("TagWarn", "Pending")),
			SNew(SAshlarTag).Size(Size).Tone(EAshlarTone::Danger).Icon(EAshlarIcon::Close).Text(LOCTEXT("TagErr", "Overdue")),
		}, AshlarTokens::SpaceS);
	};

	return Row({
		Panel(LOCTEXT("ChoiceTitle", "Choices"), LOCTEXT("ChoiceCaption", "CheckBoxGroup, RadioGroup, SwitchGroup"), Choices),
		Panel(LOCTEXT("ButtonsTitle", "Buttons"), LOCTEXT("ButtonsCaption", "Primary, secondary, tertiary, destructive"), Buttons),
		Stack({
			Panel(LOCTEXT("TagsTitle", "Tags"), LOCTEXT("TagsCaption", "Five tones, three sizes"), Stack({ TagRow(EAshlarTagSize::Small), TagRow(EAshlarTagSize::Medium), TagRow(EAshlarTagSize::Large) })),
			Panel(LOCTEXT("SlidersTitle", "Sliders"), LOCTEXT("SlidersCaption", "Continuous, discrete, range"), Sliders),
		}, Gap),
	}, 0.f);
}

// ---------------------------------------------------------------------------------------------
// Content

TSharedRef<SWidget> SAshlarGallery::MakeContentPage()
{
	const FString Code =
		TEXT("const stream = await client.chat.completions.create({\n")
		TEXT("  model: \"c1-latest\",\n")
		TEXT("  messages,\n")
		TEXT("  stream: true,\n")
		TEXT("});\n")
		TEXT("for await (const chunk of stream) render(chunk);");

	TSharedRef<SWidget> Callouts = Stack({
		SNew(SAshlarCallout).Tone(EAshlarTone::Info).Title(LOCTEXT("InfoT", "Heads up")).Description(LOCTEXT("InfoD", "Usage resets on the first day of each month.")),
		SNew(SAshlarCallout).Tone(EAshlarTone::Success).Title(LOCTEXT("OkT", "Deployed")).Description(LOCTEXT("OkD", "Version 2.4.1 is live in all regions.")),
		SNew(SAshlarCallout).Tone(EAshlarTone::Warning).Title(LOCTEXT("WarnT", "Quota at 85%")).Description(LOCTEXT("WarnD", "Upgrade before Friday to avoid throttling.")),
		SNew(SAshlarCallout).Tone(EAshlarTone::Danger).Title(LOCTEXT("ErrT", "Payment failed")).Description(LOCTEXT("ErrD", "The card ending in 4242 was declined.")),
		SNew(SAshlarCallout).Tone(EAshlarTone::Neutral).Title(LOCTEXT("NeutralT", "Note")).Description(LOCTEXT("NeutralD", "Drafts are kept for 30 days.")),
	}, AshlarTokens::SpaceL);

	const FString Markdown =
		TEXT("# Q3 release notes\n")
		TEXT("The **streaming renderer** now draws charts natively, and *every* component keeps its state while the answer streams in. ")
		TEXT("See the [migration guide](https://www.openui.com/docs) for details.\n\n")
		TEXT("## What changed\n")
		TEXT("- Native charts for all nine chart types\n")
		TEXT("- Inputs keep caret and focus across updates\n")
		TEXT("  - including `TextArea` and `Select`\n")
		TEXT("- Light and dark themes from the same tokens\n\n")
		TEXT("1. Update the plugin\n")
		TEXT("2. Rebuild the project\n\n")
		TEXT("> Tokens are generated from react-ui, never copied by hand.");

	const TSharedRef<SWidget> Images = Row({
		Stack({ SNew(SAshlarImage).Url(TEXT("https://picsum.photos/id/1018/900/600")).AspectRatio(1.5f), Label(LOCTEXT("ImgReady", "Loaded, cover fit")) }, AshlarTokens::SpaceS),
		Stack({ SNew(SAshlarImage).AspectRatio(1.5f), Label(LOCTEXT("ImgLoading", "Loading")) }, AshlarTokens::SpaceS),
		Stack({ SNew(SAshlarImage).Url(TEXT("https://picsum.photos/id/0/1/1.invalid")).AspectRatio(1.5f), Label(LOCTEXT("ImgError", "Failed")) }, AshlarTokens::SpaceS),
	}, 0.f);

	return Row({
		Panel(LOCTEXT("MdTitle", "Markdown"), LOCTEXT("MdCaption", "Headings, emphasis, links, lists, code, quotes"), SNew(SAshlarMarkdown).Markdown(Markdown)),
		Stack({
			Panel(LOCTEXT("ImagesTitle", "Images"), LOCTEXT("ImagesCaption", "Async download, skeleton, error state"), Images),
			Panel(LOCTEXT("CodeTitle", "Code block"), LOCTEXT("CodeCaption", "Monospace, copy button"), SNew(SAshlarCodeBlock).Code(Code).Language(TEXT("typescript"))),
		}, Gap),
		Panel(LOCTEXT("CalloutTitle", "Callouts"), LOCTEXT("CalloutCaption", "Info, success, warning, error, neutral"), Callouts),
	}, 0.f);
}

TSharedRef<SWidget> SAshlarGallery::MakeLayoutPage()
{
	auto Paragraph = [](const FText& Text)
	{
		return Ashlar::Text(Text, EAshlarText::Body, &FAshlarPalette::TextNeutralSecondary, true);
	};

	const TSharedRef<SWidget> Tabs =
		SNew(SAshlarTabs)
		.Tabs({
			{ TEXT("overview"), LOCTEXT("TabOverview", "Overview"), Paragraph(LOCTEXT("TabOverviewBody", "Revenue grew 18% quarter over quarter, led by self-serve plans in Europe. Churn held at 2.1%.")) },
			{ TEXT("usage"), LOCTEXT("TabUsage", "Usage"), Paragraph(LOCTEXT("TabUsageBody", "Usage details.")) },
			{ TEXT("billing"), LOCTEXT("TabBilling", "Billing"), Paragraph(LOCTEXT("TabBillingBody", "Billing details.")) },
			{ TEXT("settings"), LOCTEXT("TabSettings", "Settings"), Paragraph(LOCTEXT("TabSettingsBody", "Settings.")) },
		});

	const TSharedRef<SWidget> Accordion =
		SNew(SAshlarAccordion)
		.Variant(EAshlarSurfaceVariant::Card)
		.Open({ TEXT("refunds") })
		.Items({
			{ TEXT("refunds"), LOCTEXT("AccRefunds", "How do refunds work?"), Paragraph(LOCTEXT("AccRefundsBody", "Refunds go back to the original payment method within 5 to 10 business days.")) },
			{ TEXT("seats"), LOCTEXT("AccSeats", "Can I change the number of seats?"), Paragraph(LOCTEXT("AccSeatsBody", "Yes, at any time.")) },
			{ TEXT("export"), LOCTEXT("AccExport", "Can I export my data?"), Paragraph(LOCTEXT("AccExportBody", "Yes, as CSV or JSON.")) },
		});

	const TSharedRef<SWidget> Steps =
		SNew(SAshlarSteps)
		.Steps({
			{ LOCTEXT("Step1", "Connect your data"), LOCTEXT("Step1D", "Link a warehouse or upload a CSV.") },
			{ LOCTEXT("Step2", "Describe the view"), LOCTEXT("Step2D", "Ask for the chart or table you need.") },
			{ LOCTEXT("Step3", "Share it"), LOCTEXT("Step3D", "Publish to your team with one click.") },
		});

	auto Card = [](const TCHAR* Url, const FText& Title, const FText& Body)
	{
		return Stack({
			SNew(SAshlarImage).Url(Url).AspectRatio(16.f / 9.f).Radius(AshlarTokens::RadiusL),
			Ashlar::Text(Title, EAshlarText::BodyHeavy),
			Ashlar::Text(Body, EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, true),
		}, AshlarTokens::SpaceS);
	};
	const TSharedRef<SWidget> Carousel =
		SNew(SAshlarCarousel)
		.CardWidth(250.f)
		.Items({
			Card(TEXT("https://picsum.photos/id/1043/640/360"), LOCTEXT("C1", "Granite valley"), LOCTEXT("C1D", "Cliffs, pines and a quiet river.")),
			Card(TEXT("https://picsum.photos/id/1040/640/360"), LOCTEXT("C2", "Hilltop castle"), LOCTEXT("C2D", "White turrets above the forest.")),
			Card(TEXT("https://picsum.photos/id/1036/640/360"), LOCTEXT("C3", "Snow camp"), LOCTEXT("C3D", "Tents below the peaks.")),
			Card(TEXT("https://picsum.photos/id/1056/640/360"), LOCTEXT("C4", "Mirror lake"), LOCTEXT("C4D", "Clouds over still water.")),
		});

	const TSharedRef<SWidget> ModalPreview =
		SNew(SBox)
		.HeightOverride(300.f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SAshlarPanel)
				.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Background))
				.Radius(AshlarTokens::RadiusXl)
				.Padding(AshlarTokens::SpaceL)
				[
					Stack({ Paragraph(LOCTEXT("Behind", "Content behind the dialog")), SNew(SAshlarSeparator) })
				]
			]
			+ SOverlay::Slot()
			[
				SNew(SAshlarModal)
				.Title(LOCTEXT("ModalTitle", "Invite teammates"))
				.Size(EAshlarModalSize::Small)
				[
					Stack({
						Paragraph(LOCTEXT("ModalBody", "They will get an email with a link to join this workspace.")),
						SNew(SAshlarTextInput).Placeholder(LOCTEXT("ModalPh", "name@company.com")),
						Inline({ SNew(SAshlarButton).Text(LOCTEXT("Send", "Send invites")), SNew(SAshlarButton).Variant(EAshlarButtonVariant::Tertiary).Text(LOCTEXT("Cancel", "Cancel")) }),
					})
				]
			]
		];

	return Stack({
		Row({
			Panel(LOCTEXT("TabsTitle", "Tabs"), LOCTEXT("TabsCaption", "Animated indicator, content kept per tab"), Tabs),
			Panel(LOCTEXT("AccTitle", "Accordion"), LOCTEXT("AccCaption", "Card variant, animated height"), Accordion),
			Panel(LOCTEXT("StepsTitle", "Steps"), LOCTEXT("StepsCaption", "Numbered, with connectors"), Steps),
		}),
		Row({
			Panel(LOCTEXT("CarouselTitle", "Carousel"), LOCTEXT("CarouselCaption", "Snap scrolling cards"), Carousel),
			Panel(LOCTEXT("ModalTitleP", "Modal"), LOCTEXT("ModalCaption", "Overlay, panel, close"), ModalPreview),
		}, 0.f),
	}, 0.f);
}

#undef LOCTEXT_NAMESPACE
