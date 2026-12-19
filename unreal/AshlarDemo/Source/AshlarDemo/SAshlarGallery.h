#pragma once

#include "CoreMinimal.h"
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
	/** Accepts a page index or a case-insensitive page name. */
	bool SetPage(const FString& NameOrIndex);
	int32 GetPage() const { return Page; }

	/** Restarts chart build-in animations. */
	void ReplayAnimations();

	static TSharedPtr<SAshlarGallery> Get() { return Instance.Pin(); }

private:
	TSharedRef<SWidget> MakeHeader();
	TSharedRef<SWidget> MakeChartsPage();
	TSharedRef<SWidget> MakeChartsPage2();
	TSharedRef<SWidget> MakeFormsPage();
	TSharedRef<SWidget> MakeControlsPage();
	TSharedRef<SWidget> MakeContentPage();
	TSharedRef<SWidget> MakeLayoutPage();
	TSharedRef<SAshlarChart> Chart(const struct FAshlarChartData& Data, float Height);

	struct FPage
	{
		FString Name;
		TSharedPtr<SWidget> Widget;
	};

	TArray<FPage> Pages;
	TSharedPtr<SWidgetSwitcher> Switcher;
	int32 Page = 0;
	TArray<TWeakPtr<SAshlarChart>> Charts;
	TArray<TSharedPtr<SAshlarButton>> NavButtons;

	static TWeakPtr<SAshlarGallery> Instance;
};
