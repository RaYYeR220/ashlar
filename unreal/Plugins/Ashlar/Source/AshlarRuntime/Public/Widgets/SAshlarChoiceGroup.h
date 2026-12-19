// CheckBoxGroup, RadioGroup and SwitchGroup (checkBoxGroup.scss, radioGroup.scss,
// switchGroup.scss): one widget, three indicator kinds, three container variants.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

enum class EAshlarChoiceKind : uint8
{
	CheckBox,
	Radio,
	Switch,
};

struct FAshlarChoiceItem
{
	FString Value;
	FText Label;
	FText Description;
	bool bDisabled = false;

	bool operator==(const FAshlarChoiceItem& Other) const
	{
		return Value == Other.Value && Label.EqualTo(Other.Label) && Description.EqualTo(Other.Description) && bDisabled == Other.bDisabled;
	}
};

DECLARE_DELEGATE_OneParam(FOnAshlarChoiceChanged, const TArray<FString>& /*SelectedValues*/);

class ASHLARRUNTIME_API SAshlarChoiceGroup : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarChoiceGroup) : _Kind(EAshlarChoiceKind::CheckBox), _Variant(EAshlarSurfaceVariant::Clear) {}
		SLATE_ARGUMENT(EAshlarChoiceKind, Kind)
		SLATE_ARGUMENT(EAshlarSurfaceVariant, Variant)
		SLATE_ARGUMENT(TArray<FAshlarChoiceItem>, Items)
		SLATE_ARGUMENT(TArray<FString>, Selected)
		SLATE_EVENT(FOnAshlarChoiceChanged, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Same values in the same order update rows in place; otherwise the rows are rebuilt. */
	void SetItems(const TArray<FAshlarChoiceItem>& InItems);
	void SetSelected(const TArray<FString>& InSelected);
	void SetVariant(EAshlarSurfaceVariant InVariant) { Variant = InVariant; }

	const TArray<FString>& GetSelected() const { return Selected; }
	bool IsSelected(const FString& Value) const { return Selected.Contains(Value); }
	void Toggle(const FString& Value);

private:
	void RebuildRows();

	EAshlarChoiceKind Kind = EAshlarChoiceKind::CheckBox;
	EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Clear;
	TArray<FAshlarChoiceItem> Items;
	TArray<FString> Selected;
	TSharedPtr<SVerticalBox> Rows;
	FOnAshlarChoiceChanged OnChanged;
};
