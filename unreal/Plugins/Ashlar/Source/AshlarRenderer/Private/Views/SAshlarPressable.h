// A clickable row: hover highlight, hand cursor, click on release. Used by list items, follow-up
// suggestions and gallery thumbnails.
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarPressable : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarPressable) : _Radius(AshlarTokens::RadiusM), _Padding(FMargin(0.f)), _Clickable(true) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(float, Radius)
		SLATE_ARGUMENT(FMargin, Padding)
		SLATE_ARGUMENT(bool, Clickable)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OnClicked = InArgs._OnClicked;
		bClickable = InArgs._Clickable;
		ChildSlot
		[
			SNew(SAshlarPanel)
			.Fill_Lambda([this]()
			{
				if (!bClickable || !IsEnabled())
				{
					return FLinearColor::Transparent;
				}
				return bPressed ? FAshlarStyle::Color(&FAshlarPalette::Highlight)
					: (IsHovered() ? FAshlarStyle::Color(&FAshlarPalette::HighlightSubtle) : FLinearColor::Transparent);
			})
			.Radius(InArgs._Radius)
			.Padding(InArgs._Padding)
			[
				InArgs._Content.Widget
			]
		];
	}

	void SetClickable(bool bInClickable) { bClickable = bInClickable; }
	void SetOnClicked(FSimpleDelegate InOnClicked) { OnClicked = MoveTemp(InOnClicked); }

	/** What a click does, for tests and keyboard activation. */
	void Click() { if (bClickable && IsEnabled()) { OnClicked.ExecuteIfBound(); } }

	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& MouseEvent) override
	{
		if (!bClickable || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
		{
			return FReply::Unhandled();
		}
		bPressed = true;
		return FReply::Handled().CaptureMouse(AsShared());
	}

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (!bPressed)
		{
			return FReply::Unhandled();
		}
		bPressed = false;
		if (MyGeometry.IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
		{
			Click();
		}
		return FReply::Handled().ReleaseMouseCapture();
	}

	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
	{
		return bClickable && IsEnabled() ? FCursorReply::Cursor(EMouseCursor::Hand) : FCursorReply::Unhandled();
	}

private:
	FSimpleDelegate OnClicked;
	bool bClickable = true;
	bool bPressed = false;
};
