// Slider (slider.scss): sunk track, accent range, square thumbs with a center dot, optional
// step marks, a value bubble while hovered or dragged, and min/max labels. One value is a
// plain slider; two values make a range slider.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

DECLARE_DELEGATE_OneParam(FOnAshlarSliderChanged, const TArray<float>& /*Values*/);

class ASHLARRUNTIME_API SAshlarSlider : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSlider) : _Min(0.f), _Max(100.f), _Step(0.f), _ShowLabels(true) {}
		SLATE_ARGUMENT(float, Min)
		SLATE_ARGUMENT(float, Max)
		/** 0 = continuous. */
		SLATE_ARGUMENT(float, Step)
		SLATE_ARGUMENT(TArray<float>, Values)
		SLATE_ARGUMENT(bool, ShowLabels)
		/** Suffix or prefix formatting, e.g. "{0}%" or "${0}". */
		SLATE_ARGUMENT(FString, Format)
		SLATE_EVENT(FOnAshlarSliderChanged, OnValuesChanged)
		SLATE_EVENT(FOnAshlarSliderChanged, OnValuesCommitted)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Ignored while the user drags, so a streamed re-render cannot yank the thumb away. */
	void SetValues(const TArray<float>& InValues);
	void SetRange(float InMin, float InMax, float InStep);
	void SetFormat(const FString& InFormat) { Format = InFormat; }
	const TArray<float>& GetValues() const { return Values; }

	FString FormatValue(float Value) const;
	float Snap(float Value) const;

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	float ValueToX(float Value, float Width) const;
	float XToValue(float X, float Width) const;
	int32 NearestThumb(float X, float Width) const;
	void UpdateDrag(const FGeometry& Geometry, const FVector2D& ScreenPosition);

	float Min = 0.f;
	float Max = 100.f;
	float Step = 0.f;
	bool bShowLabels = true;
	FString Format;
	TArray<float> Values;

	int32 DragThumb = INDEX_NONE;
	int32 HoverThumb = INDEX_NONE;
	int32 FocusThumb = 0;

	FOnAshlarSliderChanged OnValuesChanged;
	FOnAshlarSliderChanged OnValuesCommitted;
};
