#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarButton;
class SAshlarChart;
class SWidgetSwitcher;

/** Every Ashlar primitive with realistic sample data, one page per family. */
class SAshlarGallery : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarGallery) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	int32 GetPageCount() const { return Pages.Num(); }
	FString GetPageName(int32 Index) const;
	void SetPage(int32 Index);
	/**
	 * Accepts a page index or a case-insensitive page name; "report@40" holds a program page 40%
	 * into its stream, "report~480" frames the page 480px wide and "report+900" scrolls it 900px.
	 */
	bool SetPage(const FString& NameOrIndex);
	int32 GetPage() const { return Page; }

	/** Restarts chart build-in animations. */
	void ReplayAnimations();

	/**
	 * Puts the visible page into its interactive states for screenshots: a pinned chart
	 * tooltip, an open select menu, a focused input. Off restores the resting state.
	 */
	void SetShowcase(bool bEnabled);

	static TSharedPtr<SAshlarGallery> Get() { return Instance.Pin(); }

private:
	TSharedRef<SWidget> MakeHeader();
	TSharedRef<SWidget> MakeChartsPage();
	TSharedRef<SWidget> MakeChartsPage2();
	TSharedRef<SWidget> MakeEdgeChartsPage();
	TSharedRef<SWidget> MakeFormsPage();
	TSharedRef<SWidget> MakeControlsPage();
	TSharedRef<SWidget> MakeContentPage();
	TSharedRef<SWidget> MakeLayoutPage();
	TSharedRef<SAshlarChart> Chart(const struct FAshlarChartData& Data, float Height);

	struct FPage
	{
		FString Name;
		TSharedPtr<SWidget> Widget;
		/** Program pages: the streaming surface page. */
		TSharedPtr<class SAshlarStreamPage> Stream;
	};

	void AddProgramPage(const FString& Name, const FString& Title, const FString& File, EAshlarLibrary Library);
	bool SetPageAndStream(const FString& NameOrIndex);

	TArray<FPage> Pages;
	TSharedPtr<SWidgetSwitcher> Switcher;
	/** Scroll boxes of the primitive pages, by page index (program pages scroll in their surface). */
	TArray<TSharedPtr<class SScrollBox>> PageScrolls;
	TSharedPtr<class SBox> PageFrame;
	TSharedPtr<class SBox> PageWidth;
	int32 Page = 0;
	TArray<TWeakPtr<SAshlarChart>> Charts;
	TArray<TSharedPtr<SAshlarButton>> NavButtons;
	TSharedPtr<SAshlarChart> ShowcaseBar;
	TSharedPtr<SAshlarChart> ShowcaseDonut;
	TSharedPtr<SAshlarChart> ShowcaseLine;
	TSharedPtr<class SAshlarSelect> ShowcaseSelect;
	TSharedPtr<class SAshlarTextInput> ShowcaseInput;
	bool bShowcase = false;

	static TWeakPtr<SAshlarGallery> Instance;
};
