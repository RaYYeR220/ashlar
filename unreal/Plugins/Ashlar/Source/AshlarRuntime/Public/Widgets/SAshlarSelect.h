// Select (select.scss + _menu.scss): a field-styled trigger opening a floating menu.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarSurface;
class SMenuAnchor;
class SVerticalBox;
class STextBlock;

struct FAshlarSelectOption
{
	FString Value;
	FText Label;

	bool operator==(const FAshlarSelectOption& Other) const
	{
		return Value == Other.Value && Label.EqualTo(Other.Label);
	}
};

DECLARE_DELEGATE_OneParam(FOnAshlarSelectionChanged, const FString& /*Value*/);

class ASHLARRUNTIME_API SAshlarSelect : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSelect) : _Size(EAshlarControlSize::Medium) {}
		SLATE_ARGUMENT(TArray<FAshlarSelectOption>, Options)
		SLATE_ARGUMENT(FString, Value)
		SLATE_ARGUMENT(FText, Placeholder)
		SLATE_ARGUMENT(EAshlarControlSize, Size)
		SLATE_EVENT(FOnAshlarSelectionChanged, OnSelectionChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Rebuilds the menu only when the options actually differ. */
	void SetOptions(const TArray<FAshlarSelectOption>& InOptions);
	void SetValue(const FString& InValue);
	void SetPlaceholder(const FText& InPlaceholder) { Placeholder = InPlaceholder; }
	void SetSize(EAshlarControlSize InSize);

	const FString& GetValue() const { return Value; }
	bool IsOpen() const;
	void SetOpen(bool bOpen, bool bFocusMenu = true);

private:
	void RebuildMenu();
	void Select(const FString& InValue);
	FText GetDisplayText() const;
	FSlateColor GetDisplayColor() const;
	void HandleMenuOpenChanged(bool bOpen);
	EActiveTimerReturnType AnimateMenu(double, float);

	TArray<FAshlarSelectOption> Options;
	FString Value;
	FText Placeholder;
	EAshlarControlSize Size = EAshlarControlSize::Medium;
	double OpenTime = -1.0;

	TSharedPtr<SMenuAnchor> Anchor;
	TSharedPtr<SVerticalBox> MenuList;
	TSharedPtr<SAshlarSurface> MenuSurface;
	FOnAshlarSelectionChanged OnSelectionChanged;
};
