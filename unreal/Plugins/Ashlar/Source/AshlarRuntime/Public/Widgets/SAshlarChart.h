// Native chart painter for every OpenUI chart type: bar (grouped or stacked), horizontal bar,
// line, area, radar, pie (pie or donut, full or half), radial, single stacked bar and scatter.
//
// Everything is drawn in OnPaint from an FAshlarChartData; there are no child widgets. Data
// updates animate from what is on screen to the new values (ease-out, 400 ms), so a chart
// that fills in while an answer streams grows smoothly instead of jumping.
#pragma once

#include "CoreMinimal.h"
#include "Charts/AshlarChartData.h"
#include "Widgets/SLeafWidget.h"

class ASHLARRUNTIME_API SAshlarChart : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarChart) : _Height(296.f), _Animate(true) {}
		SLATE_ARGUMENT(FAshlarChartData, Data)
		/** Height of the plot, legend excluded (react-ui default 296). */
		SLATE_ARGUMENT(float, Height)
		SLATE_ARGUMENT(bool, Animate)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Updates in place and animates from the values currently shown. */
	void SetData(const FAshlarChartData& InData);
	const FAshlarChartData& GetData() const { return Data; }
	void SetHeight(float InHeight);
	/** Plays the build-in again from zero. */
	void ReplayAnimation();

	/** Animation progress in [0, 1] (eased). */
	float GetProgress() const;

	/**
	 * Shows the hover state (highlight and tooltip) at a point given in [0, 1] widget space
	 * while the pointer is elsewhere: for previews, screenshots and guided demos.
	 */
	void SetPinnedHover(TOptional<FVector2f> NormalizedPosition) { PinnedHover = NormalizedPosition; }

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

	static constexpr double AnimationSeconds = 0.4;

private:
	struct FTooltipRow
	{
		FLinearColor Color;
		FString Name;
		FString Value;
	};

	struct FPaintContext;

	double Shown(int32 Series, int32 Index) const;
	float LegendHeight(float Width) const;
	bool UsesSideLegend(float Width) const;

	void PaintCartesian(FPaintContext& Ctx) const;
	void PaintHorizontalBar(FPaintContext& Ctx) const;
	void PaintPie(FPaintContext& Ctx) const;
	void PaintRadial(FPaintContext& Ctx) const;
	void PaintRadar(FPaintContext& Ctx) const;
	void PaintScatter(FPaintContext& Ctx) const;
	void PaintStackedBar(FPaintContext& Ctx) const;
	void PaintLegend(FPaintContext& Ctx, const FVector2f& Origin, float Width, bool bWithValues) const;
	void PaintSideLegend(FPaintContext& Ctx, const FVector2f& Origin, float Width) const;
	void PaintTooltip(FPaintContext& Ctx, const FString& Header, const TArray<FTooltipRow>& Rows) const;
	void PaintEmpty(FPaintContext& Ctx) const;

	FAshlarChartData Data;
	/** Values on screen when the current animation started, per series and category. */
	TArray<TArray<double>> FromValues;
	double AnimStart = -1.0;
	bool bAnimate = true;
	float PlotHeight = 296.f;

	mutable TOptional<FVector2f> MouseLocal;
	TOptional<FVector2f> PinnedHover;
};
