// Button (react-ui Button/IconButton): primary, secondary, tertiary; normal or destructive;
// four sizes. All properties can change in place without recreating the widget.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SBox;
class STextBlock;
class SAshlarIcon;

class ASHLARRUNTIME_API SAshlarButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarButton)
		: _Variant(EAshlarButtonVariant::Primary)
		, _Size(EAshlarButtonSize::Medium)
		, _Destructive(false)
		, _Icon(EAshlarIcon::None)
		, _TrailingIcon(EAshlarIcon::None)
		, _IconOnly(false)
		, _Circle(false)
	{}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(EAshlarButtonVariant, Variant)
		SLATE_ARGUMENT(EAshlarButtonSize, Size)
		SLATE_ARGUMENT(bool, Destructive)
		SLATE_ARGUMENT(EAshlarIcon, Icon)
		SLATE_ARGUMENT(EAshlarIcon, TrailingIcon)
		/** Square icon button (react-ui IconButton); Text becomes the tooltip. */
		SLATE_ARGUMENT(bool, IconOnly)
		/** Fully rounded ends (react-ui IconButton shape "circle"). */
		SLATE_ARGUMENT(bool, Circle)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetText(TAttribute<FText> InText);
	void SetVariant(EAshlarButtonVariant InVariant);
	void SetSize(EAshlarButtonSize InSize);
	void SetDestructive(bool bInDestructive);
	void SetCircle(bool bInCircle);
	void SetIcon(EAshlarIcon InIcon);
	void SetTrailingIcon(EAshlarIcon InIcon);
	/** Any widget as the leading icon (an icon-font glyph); drawn in the button's text color. */
	void SetCustomIcon(const TSharedPtr<SWidget>& InIcon);
	void SetOnClicked(FSimpleDelegate InOnClicked) { OnClicked = MoveTemp(InOnClicked); }

	EAshlarButtonVariant GetVariant() const { return Variant; }
	EAshlarButtonSize GetSize() const { return Size; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void ApplyStyle();
	FReply HandleClicked();

	TSharedPtr<SButton> Button;
	TSharedPtr<SBox> SizeBox;
	TSharedPtr<STextBlock> Label;
	TSharedPtr<SBox> CustomIcon;
	TSharedPtr<SAshlarIcon> LeadingIcon;
	TSharedPtr<SAshlarIcon> TrailingIconWidget;

	EAshlarButtonVariant Variant = EAshlarButtonVariant::Primary;
	EAshlarButtonSize Size = EAshlarButtonSize::Medium;
	bool bDestructive = false;
	bool bIconOnly = false;
	bool bCircle = false;
	/** The variant's style with half-height corners, when Circle is set. */
	FButtonStyle CircleStyle;
	EAshlarIcon Icon = EAshlarIcon::None;
	EAshlarIcon TrailingIcon = EAshlarIcon::None;
	FSimpleDelegate OnClicked;
};
