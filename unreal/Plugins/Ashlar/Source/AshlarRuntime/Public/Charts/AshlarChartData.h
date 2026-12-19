// Plain chart description shared by every chart type, plus the pure math the painter uses
// (normalisation, nice axis ticks, palette distribution, number formatting) so it can be
// tested without drawing anything.
#pragma once

#include "CoreMinimal.h"

enum class EAshlarChartType : uint8
{
	Bar,
	HorizontalBar,
	Line,
	Area,
	Radar,
	Pie,
	Radial,
	SingleStackedBar,
	Scatter,
};

enum class EAshlarCurve : uint8
{
	Linear,
	/** Monotone cubic (d3 curveMonotoneX), react-ui's default "natural". */
	Natural,
	Step,
};

struct FAshlarChartSeries
{
	FString Name;
	/** One value per category. */
	TArray<double> Values;
};

struct FAshlarScatterPoint
{
	double X = 0.0;
	double Y = 0.0;
};

struct FAshlarScatterSeries
{
	FString Name;
	TArray<FAshlarScatterPoint> Points;
};

struct FAshlarChartData
{
	EAshlarChartType Type = EAshlarChartType::Bar;

	/** X categories (bar, line, area), slice labels (pie, radial, stacked bar) or radar axes. */
	TArray<FString> Categories;
	/** Pie, radial and single stacked bar read the first series. */
	TArray<FAshlarChartSeries> Series;
	TArray<FAshlarScatterSeries> ScatterSeries;

	/** Bar and area: stack series instead of grouping or overlapping them. */
	bool bStacked = false;
	EAshlarCurve Curve = EAshlarCurve::Natural;
	/** Pie: donut variant. Radar: filled polygons. */
	bool bDonut = false;
	bool bFilled = false;
	/** Pie and radial: half circle. */
	bool bSemicircle = false;
	bool bShowLegend = true;
	bool bShowGrid = true;
	bool bShowDots = false;

	FString XLabel;
	FString YLabel;
	/** Value text template, e.g. "${0}" or "{0}%". Empty: compact numbers (1.2K). */
	FString ValueFormat;
};

struct FAshlarAxisScale
{
	double Min = 0.0;
	double Max = 1.0;
	double Step = 1.0;
	TArray<double> Ticks;
};

/** Which category labels an axis draws and how wide each may be (react-ui layoutXAxisLabels). */
struct FAshlarCategoryLabelLayout
{
	/** Draw every Interval-th label, starting with the first. */
	int32 Interval = 1;
	/** Width a drawn label is truncated to; its box is centred on the category. */
	float LabelWidth = 0.f;
};

namespace AshlarChart
{
	/** Space kept between neighbouring category labels. */
	inline constexpr float CategoryLabelGap = 8.f;
	/** The narrowest box a category label is truncated into before labels are thinned out. */
	inline constexpr float MinCategoryLabelWidth = 40.f;

	/**
	 * The condensed single-line category axis: when a category is narrower than its label
	 * needs (at least MinCategoryLabelWidth), only every n-th label is drawn, and each drawn
	 * label truncates to the room up to its neighbour, so labels never overlap.
	 */
	ASHLARRUNTIME_API FAshlarCategoryLabelLayout LayoutCategoryLabels(int32 Count, float SlotWidth, float WidestLabel);

	/**
	 * The span a category label at Center may use: a box LabelWidth wide around it, cut at the
	 * plot's edges [Min, Max] so the first and last labels never leave the chart.
	 */
	ASHLARRUNTIME_API void CategoryLabelSpan(float Center, float LabelWidth, float Min, float Max, float& OutLeft, float& OutRight);

	/**
	 * Cleans data from a model: NaN and infinities become 0, series are padded or trimmed to
	 * the category count, empty series are dropped, and parts of a whole (pie, radial, stacked
	 * bar) cannot be negative. Missing categories are synthesised from the longest series.
	 */
	ASHLARRUNTIME_API FAshlarChartData Normalize(const FAshlarChartData& In);

	/** Axis range ending on round numbers (1, 2, 2.5, 5 x 10^n steps), by default including zero. */
	ASHLARRUNTIME_API FAshlarAxisScale NiceScale(double Min, double Max, int32 MaxTicks, bool bIncludeZero = true);

	/** Value range of the data as drawn: stacked totals when stacked, plain extremes otherwise. */
	ASHLARRUNTIME_API void ValueRange(const FAshlarChartData& Data, double& OutMin, double& OutMax);

	/** Colors for Count series from react-ui's default ramp (OCEAN), distributed like the reference. */
	ASHLARRUNTIME_API TArray<FLinearColor> SeriesColors(int32 Count, EAshlarChartType Type);

	/** 1234 -> "1.2K", 2500000 -> "2.5M"; small values keep up to two decimals. */
	ASHLARRUNTIME_API FString FormatCompact(double Value);

	ASHLARRUNTIME_API FString FormatValue(double Value, const FString& Template);

	/** Shares of a whole in [0, 1], summing to 1 (all zero when the total is 0). */
	ASHLARRUNTIME_API TArray<double> Shares(const TArray<double>& Values);

	/**
	 * Monotone cubic interpolation through the points (sorted by X), sampled into a polyline.
	 * Never overshoots between data points, matching d3.curveMonotoneX.
	 */
	ASHLARRUNTIME_API TArray<FVector2f> MonotoneCurve(const TArray<FVector2f>& Points, int32 SamplesPerSegment = 12);

	/** Step curve with the riser at the midpoint between points (d3.curveStep). */
	ASHLARRUNTIME_API TArray<FVector2f> StepCurve(const TArray<FVector2f>& Points);
}
