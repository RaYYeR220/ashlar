#include "Widgets/SAshlarChart.h"

#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"

// Visual rules follow react-ui's Charts (see Charts/*/*.scss and the d3 painters): dashed
// horizontal grid in border-default, no axis lines or tick marks, 12px secondary tick labels,
// 16px max bar width with 4px outer radius, 2px lines, OCEAN palette, legend below with 10px
// square swatches, tooltip on the foreground surface.

namespace AshlarChartPaint
{
	static constexpr float TopMargin = 10.f;
	static constexpr float TickGap = 8.f;
	static constexpr float XLabelGap = 6.f;
	static constexpr float MaxBarWidth = 16.f;
	static constexpr float BarRadius = 4.f;
	static constexpr float LineWidth = 2.f;
	static constexpr float LegendTop = 12.f;
	static constexpr float LegendSwatch = 10.f;
	static constexpr float LegendGap = 12.f;
	static constexpr float SideLegendWidth = 200.f;
	static constexpr float HBarThickness = 16.f;
	static constexpr float HBarGroupGap = 16.f;
	static constexpr float HBarAxisHeight = 28.f;
}

struct SAshlarChart::FPaintContext
{
	FSlateWindowElementList& Out;
	int32 Layer;
	const FGeometry& Geometry;
	FVector2f Size;
	const FAshlarPalette& P;
	TArray<FLinearColor> Colors;
	float Progress;
	float Opacity;
	FSlateFontInfo TickFont;
	FSlateFontInfo LabelFont;
	FSlateFontInfo LabelHeavyFont;

	FLinearColor L(const FColor& C) const { return AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(C), Opacity); }
	FLinearColor Series(int32 Index) const { return AshlarPaint::WithAlpha(Colors.IsValidIndex(Index) ? Colors[Index] : FLinearColor::Gray, Opacity); }
};

// ---------------------------------------------------------------------------------------------
// Data and animation

void SAshlarChart::Construct(const FArguments& InArgs)
{
	bAnimate = InArgs._Animate;
	PlotHeight = InArgs._Height;
	SetData(InArgs._Data);
}

float SAshlarChart::GetProgress() const
{
	if (!bAnimate || AnimStart < 0.0 || !FSlateApplication::IsInitialized())
	{
		return 1.f;
	}
	const double Elapsed = FSlateApplication::Get().GetCurrentTime() - AnimStart;
	return AshlarPaint::EaseOutCubic(static_cast<float>(Elapsed / AnimationSeconds));
}

double SAshlarChart::Shown(int32 Series, int32 Index) const
{
	const double Target = Data.Series.IsValidIndex(Series) && Data.Series[Series].Values.IsValidIndex(Index) ? Data.Series[Series].Values[Index] : 0.0;
	const double From = FromValues.IsValidIndex(Series) && FromValues[Series].IsValidIndex(Index) ? FromValues[Series][Index] : 0.0;
	return FMath::Lerp(From, Target, static_cast<double>(GetProgress()));
}

void SAshlarChart::SetData(const FAshlarChartData& InData)
{
	FAshlarChartData Next = AshlarChart::Normalize(InData);

	// Snapshot what is on screen, keyed by series name and category, so appended points grow
	// from zero and existing ones glide to their new value.
	TArray<TArray<double>> Snapshot;
	for (const FAshlarChartSeries& Series : Next.Series)
	{
		TArray<double>& Row = Snapshot.AddDefaulted_GetRef();
		const int32 OldSeries = Data.Series.IndexOfByPredicate([&Series](const FAshlarChartSeries& S) { return S.Name == Series.Name; });
		for (int32 Index = 0; Index < Next.Categories.Num(); ++Index)
		{
			const int32 OldIndex = Data.Categories.IndexOfByKey(Next.Categories[Index]);
			Row.Add(OldSeries != INDEX_NONE && OldIndex != INDEX_NONE ? Shown(OldSeries, OldIndex) : 0.0);
		}
	}

	const bool bChanged = Next.Categories != Data.Categories || Next.Series.Num() != Data.Series.Num()
		|| Next.Type != Data.Type || Next.ScatterSeries.Num() != Data.ScatterSeries.Num()
		|| [&]()
		{
			for (int32 S = 0; S < Next.Series.Num(); ++S)
			{
				if (Next.Series[S].Values != Data.Series[S].Values || Next.Series[S].Name != Data.Series[S].Name) return true;
			}
			return false;
		}();

	if (Next.Type != Data.Type)
	{
		// A different chart type builds in from scratch.
		Snapshot.Reset();
	}

	Data = MoveTemp(Next);
	if (bChanged || AnimStart < 0.0)
	{
		FromValues = MoveTemp(Snapshot);
		AnimStart = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
	}
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAshlarChart::SetHeight(float InHeight)
{
	PlotHeight = InHeight;
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAshlarChart::ReplayAnimation()
{
	FromValues.Reset();
	AnimStart = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
}

bool SAshlarChart::UsesSideLegend(float Width) const
{
	return (Data.Type == EAshlarChartType::Pie || Data.Type == EAshlarChartType::Radial) && Data.bShowLegend && Width >= 400.f;
}

float SAshlarChart::LegendHeight(float Width) const
{
	using namespace AshlarChartPaint;
	if (!Data.bShowLegend || UsesSideLegend(Width))
	{
		return 0.f;
	}
	const int32 Items = (Data.Type == EAshlarChartType::Pie || Data.Type == EAshlarChartType::Radial || Data.Type == EAshlarChartType::SingleStackedBar)
		? Data.Categories.Num()
		: Data.Type == EAshlarChartType::Scatter ? Data.ScatterSeries.Num() : Data.Series.Num();
	if (Items == 0)
	{
		return 0.f;
	}
	// Rough row estimate: about 130px per item.
	const int32 PerRow = FMath::Max(1, FMath::FloorToInt(FMath::Max(Width, 200.f) / 130.f));
	const int32 Rows = FMath::DivideAndRoundUp(Items, PerRow);
	const float Top = Data.Type == EAshlarChartType::SingleStackedBar ? LegendTop * 2.f + 1.f : LegendTop;
	return Top + Rows * 18.f + (Rows - 1) * 6.f;
}

FVector2D SAshlarChart::ComputeDesiredSize(float) const
{
	using namespace AshlarChartPaint;
	const float Width = 320.f;
	float Height = PlotHeight;
	if (Data.Type == EAshlarChartType::HorizontalBar)
	{
		const int32 S = FMath::Max(1, Data.Series.Num());
		const float Row = 18.f + 4.f + S * HBarThickness + (S - 1) * 4.f;
		Height = Data.Categories.Num() * Row + FMath::Max(0, Data.Categories.Num() - 1) * HBarGroupGap + HBarAxisHeight;
	}
	else if (Data.Type == EAshlarChartType::SingleStackedBar)
	{
		Height = 28.f;
	}
	else if (Data.Type == EAshlarChartType::Pie && Data.bSemicircle)
	{
		Height = FMath::Min(PlotHeight, 220.f);
	}
	const float LastWidth = static_cast<float>(GetTickSpaceGeometry().GetLocalSize().X);
	return FVector2D(Width, Height + LegendHeight(LastWidth > 1.f ? LastWidth : 600.f));
}

FReply SAshlarChart::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	MouseLocal = FVector2f(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	return FReply::Unhandled();
}

void SAshlarChart::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseLeave(MouseEvent);
	MouseLocal.Reset();
	PinnedHover.Reset();
}

// ---------------------------------------------------------------------------------------------
// Paint entry

int32 SAshlarChart::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 SeriesCount = Data.Series.Num();
	if (Data.Type == EAshlarChartType::Pie || Data.Type == EAshlarChartType::Radial || Data.Type == EAshlarChartType::SingleStackedBar)
	{
		SeriesCount = Data.Categories.Num();
	}
	else if (Data.Type == EAshlarChartType::Scatter)
	{
		SeriesCount = Data.ScatterSeries.Num();
	}

	FPaintContext Ctx {
		OutDrawElements, LayerId, AllottedGeometry, FVector2f(AllottedGeometry.GetLocalSize()), FAshlarStyle::Palette(),
		AshlarChart::SeriesColors(SeriesCount, Data.Type), GetProgress(), InWidgetStyle.GetColorAndOpacityTint().A,
		FAshlarStyle::Font(EAshlarText::LabelXs), FAshlarStyle::Font(EAshlarText::LabelSm), FAshlarStyle::Font(EAshlarText::LabelXsHeavy)
	};

	if (!IsHovered())
	{
		MouseLocal = PinnedHover.IsSet() ? TOptional<FVector2f>(*PinnedHover * Ctx.Size) : TOptional<FVector2f>();
	}

	const bool bEmpty = Data.Type == EAshlarChartType::Scatter ? Data.ScatterSeries.Num() == 0 : (Data.Series.Num() == 0 || Data.Categories.Num() == 0);
	if (bEmpty)
	{
		PaintEmpty(Ctx);
		return LayerId + 1;
	}

	switch (Data.Type)
	{
	case EAshlarChartType::Bar:
	case EAshlarChartType::Line:
	case EAshlarChartType::Area: PaintCartesian(Ctx); break;
	case EAshlarChartType::HorizontalBar: PaintHorizontalBar(Ctx); break;
	case EAshlarChartType::Pie: PaintPie(Ctx); break;
	case EAshlarChartType::Radial: PaintRadial(Ctx); break;
	case EAshlarChartType::Radar: PaintRadar(Ctx); break;
	case EAshlarChartType::Scatter: PaintScatter(Ctx); break;
	case EAshlarChartType::SingleStackedBar: PaintStackedBar(Ctx); break;
	}
	return LayerId + 14;
}

void SAshlarChart::PaintEmpty(FPaintContext& Ctx) const
{
	const FString Text = TEXT("No data available");
	const FSlateFontInfo Font = FAshlarStyle::Font(EAshlarText::Body);
	const FVector2f TextSize = AshlarPaint::MeasureText(Text, Font);
	AshlarPaint::Text(Ctx.Out, Ctx.Layer, Ctx.Geometry, (Ctx.Size - TextSize) * 0.5f, Text, Font, Ctx.L(Ctx.P.TextNeutralSecondary));
}

// ---------------------------------------------------------------------------------------------
// Bar, line and area

void SAshlarChart::PaintCartesian(FPaintContext& Ctx) const
{
	using namespace AshlarChartPaint;
	const int32 N = Data.Categories.Num();
	const int32 S = Data.Series.Num();
	const bool bBar = Data.Type == EAshlarChartType::Bar;
	const bool bStacked = Data.bStacked && (bBar || Data.Type == EAshlarChartType::Area);

	// Value scale, animated between the previous and the new range.
	double DataMin = 0.0, DataMax = 0.0;
	AshlarChart::ValueRange(Data, DataMin, DataMax);
	const float Legend = LegendHeight(Ctx.Size.X);
	const float XLabelHeight = AshlarPaint::MeasureText(TEXT("Ag"), Ctx.TickFont).Y;
	const float YTitle = Data.YLabel.IsEmpty() ? 0.f : XLabelHeight + 8.f;
	const float XTitle = Data.XLabel.IsEmpty() ? 0.f : XLabelHeight + 6.f;
	const float PlotTop = TopMargin + YTitle;
	const float PlotBottom = Ctx.Size.Y - Legend - XLabelHeight - XLabelGap - XTitle;
	const int32 TickCount = FMath::Max(2, FMath::FloorToInt((PlotBottom - PlotTop) / 40.f) + 1);
	const FAshlarAxisScale Scale = AshlarChart::NiceScale(FMath::Min(DataMin, 0.0), FMath::Max(DataMax, 0.0), TickCount);
	// Axis ticks snap to the final range; the marks animate into it.
	const double Lo = Scale.Min;
	const double Hi = Scale.Max;

	float Gutter = 0.f;
	TArray<FString> TickLabels;
	for (double Tick : Scale.Ticks)
	{
		TickLabels.Add(AshlarChart::FormatValue(Tick, Data.ValueFormat));
		Gutter = FMath::Max(Gutter, AshlarPaint::MeasureText(TickLabels.Last(), Ctx.TickFont).X);
	}
	const float PlotLeft = FMath::Clamp(Gutter, 20.f, 200.f) + TickGap;
	const float PlotRight = Ctx.Size.X - 4.f;
	const float PlotW = FMath::Max(1.f, PlotRight - PlotLeft);
	auto Y = [&](double V) { return PlotBottom - static_cast<float>((V - Lo) / (Hi - Lo)) * (PlotBottom - PlotTop); };

	// Grid and tick labels.
	for (int32 Index = 0; Index < Scale.Ticks.Num(); ++Index)
	{
		const float TickY = FMath::RoundToFloat(Y(Scale.Ticks[Index])) + 0.5f;
		const bool bZero = Scale.Ticks[Index] == 0.0 && Lo < 0.0;
		if (Data.bShowGrid)
		{
			if (bZero)
			{
				AshlarPaint::Rect(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(PlotLeft, TickY - 0.5f), FVector2f(PlotW, 1.f), Ctx.L(Ctx.P.BorderInteractive));
			}
			else
			{
				AshlarPaint::DashedLine(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(PlotLeft, TickY), FVector2f(PlotRight, TickY), Ctx.L(Ctx.P.BorderDefault), 1.f, 3.f, 3.f);
			}
		}
		const FVector2f LabelSize = AshlarPaint::MeasureText(TickLabels[Index], Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(PlotLeft - TickGap - LabelSize.X, TickY - LabelSize.Y * 0.5f),
			TickLabels[Index], Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}

	if (!Data.YLabel.IsEmpty())
	{
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(0.f, 0.f), Data.YLabel, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}

	// Band layout: d3.scaleBand with 0.2 inner and 0.1 outer padding.
	const float Step = PlotW / FMath::Max(1, N);
	const float Band = Step * 0.8f;
	auto BandStart = [&](int32 I) { return PlotLeft + I * Step + Step * 0.1f; };
	auto BandCenter = [&](int32 I) { return BandStart(I) + Band * 0.5f; };

	// Hover band.
	int32 HoverIndex = INDEX_NONE;
	if (MouseLocal.IsSet() && MouseLocal->X >= PlotLeft && MouseLocal->X <= PlotRight && MouseLocal->Y >= PlotTop && MouseLocal->Y <= PlotBottom)
	{
		HoverIndex = FMath::Clamp(FMath::FloorToInt((MouseLocal->X - PlotLeft) / Step), 0, N - 1);
		const FLinearColor Hover = AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(Ctx.P.TextNeutralPrimary), 0.04f * Ctx.Opacity);
		if (bBar)
		{
			AshlarPaint::Rect(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(PlotLeft + HoverIndex * Step, PlotTop), FVector2f(Step, PlotBottom - PlotTop), Hover);
		}
		else
		{
			AshlarPaint::DashedLine(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, FVector2f(BandCenter(HoverIndex), PlotTop), FVector2f(BandCenter(HoverIndex), PlotBottom),
				Ctx.L(Ctx.P.BorderInteractive), 1.f, 4.f, 4.f);
		}
	}

	// X labels, thinned when they would collide.
	float WidestLabel = 0.f;
	for (const FString& Category : Data.Categories)
	{
		WidestLabel = FMath::Max(WidestLabel, AshlarPaint::MeasureText(Category, Ctx.TickFont).X);
	}
	const int32 Every = FMath::Max(1, FMath::CeilToInt((WidestLabel + 8.f) / FMath::Max(1.f, Step)));
	for (int32 I = 0; I < N; I += Every)
	{
		const FVector2f LabelSize = AshlarPaint::MeasureText(Data.Categories[I], Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(BandCenter(I) - LabelSize.X * 0.5f, PlotBottom + XLabelGap),
			Data.Categories[I], Ctx.TickFont, Ctx.L(I == HoverIndex ? Ctx.P.TextNeutralPrimary : Ctx.P.TextNeutralSecondary));
	}
	if (!Data.XLabel.IsEmpty())
	{
		const FVector2f TitleSize = AshlarPaint::MeasureText(Data.XLabel, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(PlotLeft + (PlotW - TitleSize.X) * 0.5f, PlotBottom + XLabelGap + XLabelHeight + 6.f),
			Data.XLabel, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}

	const float Zero = Y(0.0);

	if (bBar)
	{
		const float BarW = bStacked ? FMath::Min(MaxBarWidth, Band) : FMath::Min(MaxBarWidth, Band / FMath::Max(1, S) * 0.95f);
		const float GroupGap = bStacked ? 0.f : FMath::Max(2.f, Band / FMath::Max(1, S) * 0.05f);
		for (int32 I = 0; I < N; ++I)
		{
			const bool bDim = HoverIndex != INDEX_NONE && HoverIndex != I;
			double PosBase = 0.0, NegBase = 0.0;
			// Topmost positive and bottommost negative segments get the rounded ends.
			int32 TopSeries = INDEX_NONE, BottomSeries = INDEX_NONE;
			for (int32 Si = 0; Si < S; ++Si)
			{
				const double V = Data.Series[Si].Values[I];
				if (V > 0.0) TopSeries = Si;
				if (V < 0.0) BottomSeries = Si;
			}

			const float GroupW = bStacked ? BarW : S * BarW + (S - 1) * GroupGap;
			const float GroupX = BandCenter(I) - GroupW * 0.5f;
			for (int32 Si = 0; Si < S; ++Si)
			{
				const double V = Shown(Si, I);
				const float X = bStacked ? GroupX : GroupX + Si * (BarW + GroupGap);
				float Y0, Y1;
				if (bStacked)
				{
					double& Base = V >= 0.0 ? PosBase : NegBase;
					Y0 = Y(Base);
					Y1 = Y(Base + V);
					Base += V;
				}
				else
				{
					Y0 = Zero;
					Y1 = Y(V);
				}
				const float Top = FMath::Min(Y0, Y1);
				const float Height = FMath::Abs(Y1 - Y0);
				if (Height < 0.5f)
				{
					continue;
				}
				const bool bPositive = V >= 0.0;
				const bool bRound = !bStacked || (bPositive ? Si == TopSeries : Si == BottomSeries);
				const float R = bRound ? FMath::Min(BarRadius, Height) : 0.f;
				const FVector4f Radii = bPositive ? FVector4f(R, R, 0.f, 0.f) : FVector4f(0.f, 0.f, R, R);
				FLinearColor Color = Ctx.Series(Si);
				if (bDim)
				{
					Color.A *= 0.4f;
				}
				AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, FVector2f(X, Top), FVector2f(BarW, Height), Color, Radii);
			}
		}
	}
	else
	{
		// Lines and areas.
		TArray<float> Baseline;
		Baseline.Init(0.f, N);
		TArray<double> Running;
		Running.Init(0.0, N);
		for (int32 Si = 0; Si < S; ++Si)
		{
			TArray<FVector2f> Points;
			TArray<FVector2f> Floor;
			for (int32 I = 0; I < N; ++I)
			{
				const double V = Shown(Si, I);
				const double Lower = bStacked ? Running[I] : 0.0;
				const double Upper = Lower + V;
				Points.Add(FVector2f(BandCenter(I), Y(bStacked ? Upper : V)));
				Floor.Add(FVector2f(BandCenter(I), Y(Lower)));
				if (bStacked)
				{
					Running[I] = Upper;
				}
			}

			const TArray<FVector2f> Curve = Data.Curve == EAshlarCurve::Natural ? AshlarChart::MonotoneCurve(Points)
				: Data.Curve == EAshlarCurve::Step ? AshlarChart::StepCurve(Points) : Points;
			const FLinearColor Color = Ctx.Series(Si);

			if (Data.Type == EAshlarChartType::Area && Curve.Num() >= 2)
			{
				// Vertical gradient: 60% opacity at the line, fading to 0 at the floor.
				const TArray<FVector2f> FloorCurve = !bStacked ? TArray<FVector2f>()
					: Data.Curve == EAshlarCurve::Natural ? AshlarChart::MonotoneCurve(Floor)
					: Data.Curve == EAshlarCurve::Step ? AshlarChart::StepCurve(Floor) : Floor;
				TArray<FVector2f> Verts;
				TArray<FLinearColor> VertColors;
				TArray<uint32> Indices;
				const float Top = PlotTop;
				for (int32 K = 0; K < Curve.Num(); ++K)
				{
					const FVector2f Upper = Curve[K];
					const FVector2f Lower = bStacked && FloorCurve.IsValidIndex(K) ? FloorCurve[K] : FVector2f(Curve[K].X, Zero);
					const float TopAlpha = FMath::Lerp(0.6f, 0.0f, FMath::Clamp((Upper.Y - Top) / FMath::Max(1.f, Zero - Top) * 0.9f + 0.05f, 0.f, 1.f));
					Verts.Add(Upper);
					Verts.Add(Lower);
					VertColors.Add(AshlarPaint::WithAlpha(Color, bStacked ? 0.5f : FMath::Max(TopAlpha, 0.08f)));
					VertColors.Add(AshlarPaint::WithAlpha(Color, bStacked ? 0.18f : 0.0f));
					if (K > 0)
					{
						const uint32 Base = (K - 1) * 2;
						Indices.Append({ Base, Base + 1, Base + 2, Base + 1, Base + 3, Base + 2 });
					}
				}
				AshlarPaint::Triangles(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Verts, VertColors, Indices);
			}

			AshlarPaint::Polyline(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, Curve, Color, LineWidth);

			for (int32 I = 0; I < N; ++I)
			{
				const bool bLone = N == 1;
				if (Data.bShowDots || bLone)
				{
					AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 3, Ctx.Geometry, Points[I], 3.f, Color, Ctx.L(Ctx.P.Foreground), 1.f);
				}
				if (I == HoverIndex)
				{
					AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 3, Ctx.Geometry, Points[I], 4.f, Ctx.L(Ctx.P.Foreground), Ctx.L(Ctx.P.BorderDefault), 1.f);
					AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 3, Ctx.Geometry, Points[I], 2.f, Color);
				}
			}
		}
	}

	if (Data.bShowLegend && S > 0)
	{
		PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
	}

	if (HoverIndex != INDEX_NONE)
	{
		TArray<FTooltipRow> Rows;
		for (int32 Si = 0; Si < S; ++Si)
		{
			Rows.Add({ Ctx.Series(Si), Data.Series[Si].Name, AshlarChart::FormatValue(Data.Series[Si].Values[HoverIndex], Data.ValueFormat) });
		}
		PaintTooltip(Ctx, Data.Categories[HoverIndex], Rows);
	}
}

// ---------------------------------------------------------------------------------------------
// Horizontal bar

void SAshlarChart::PaintHorizontalBar(FPaintContext& Ctx) const
{
	using namespace AshlarChartPaint;
	const int32 N = Data.Categories.Num();
	const int32 S = Data.Series.Num();
	const bool bStacked = Data.bStacked;
	const float Legend = LegendHeight(Ctx.Size.X);

	double DataMin = 0.0, DataMax = 0.0;
	AshlarChart::ValueRange(Data, DataMin, DataMax);
	const float PlotLeft = 0.f;
	const float PlotRight = Ctx.Size.X - 12.f;
	const int32 TickCount = FMath::Max(2, FMath::FloorToInt((PlotRight - PlotLeft) / 90.f));
	const FAshlarAxisScale Scale = AshlarChart::NiceScale(DataMin, DataMax, TickCount);
	auto X = [&](double V) { return PlotLeft + static_cast<float>((V - Scale.Min) / (Scale.Max - Scale.Min)) * (PlotRight - PlotLeft); };

	const float LabelHeight = 18.f;
	const float BarsHeight = bStacked ? HBarThickness : S * HBarThickness + (S - 1) * 4.f;
	const float RowHeight = LabelHeight + 4.f + BarsHeight;
	const float AxisTop = Ctx.Size.Y - Legend - HBarAxisHeight;

	// Vertical dashed grid and the value axis.
	for (double Tick : Scale.Ticks)
	{
		const float TickX = FMath::RoundToFloat(X(Tick)) + 0.5f;
		if (Data.bShowGrid)
		{
			AshlarPaint::DashedLine(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(TickX, 0.f), FVector2f(TickX, AxisTop), Ctx.L(Ctx.P.BorderDefault), 1.f, 3.f, 3.f);
		}
		const FString Label = AshlarChart::FormatValue(Tick, Data.ValueFormat);
		const FVector2f Size = AshlarPaint::MeasureText(Label, Ctx.TickFont);
		const float LabelX = FMath::Clamp(TickX - Size.X * 0.5f, 0.f, Ctx.Size.X - Size.X);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(LabelX, AxisTop + 6.f), Label, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}
	AshlarPaint::Rect(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(0.f, AxisTop), FVector2f(Ctx.Size.X, 1.f), Ctx.L(Ctx.P.BorderDefault));

	int32 HoverIndex = INDEX_NONE;
	if (MouseLocal.IsSet() && MouseLocal->Y < AxisTop && MouseLocal->Y >= 0.f)
	{
		const int32 Row = FMath::FloorToInt(MouseLocal->Y / (RowHeight + HBarGroupGap));
		if (Row >= 0 && Row < N)
		{
			HoverIndex = Row;
		}
	}

	for (int32 I = 0; I < N; ++I)
	{
		const float RowTop = I * (RowHeight + HBarGroupGap);
		if (I == HoverIndex)
		{
			AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(-6.f, RowTop - 6.f), FVector2f(Ctx.Size.X + 6.f, RowHeight + 12.f),
				AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(Ctx.P.TextNeutralPrimary), 0.04f * Ctx.Opacity), AshlarTokens::RadiusM);
		}
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(0.f, RowTop), Data.Categories[I], Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));

		double Base = 0.0;
		int32 LastPositive = INDEX_NONE;
		for (int32 Si = 0; Si < S; ++Si)
		{
			if (Data.Series[Si].Values[I] > 0.0) LastPositive = Si;
		}
		for (int32 Si = 0; Si < S; ++Si)
		{
			const double V = Shown(Si, I);
			const float BarTop = RowTop + LabelHeight + 4.f + (bStacked ? 0.f : Si * (HBarThickness + 4.f));
			const float X0 = bStacked ? X(Base) : X(0.0);
			const float X1 = bStacked ? X(Base + V) : X(V);
			Base += bStacked ? V : 0.0;
			const float Left = FMath::Min(X0, X1);
			const float Width = FMath::Abs(X1 - X0);
			if (Width < 0.5f)
			{
				continue;
			}
			const bool bRound = !bStacked || Si == LastPositive;
			const float R = bRound ? FMath::Min(BarRadius, Width) : 0.f;
			FLinearColor Color = Ctx.Series(Si);
			if (HoverIndex != INDEX_NONE && HoverIndex != I)
			{
				Color.A *= 0.4f;
			}
			AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, FVector2f(Left, BarTop), FVector2f(Width, HBarThickness), Color, FVector4f(0.f, R, R, 0.f));
		}
	}

	if (Data.bShowLegend && S > 1)
	{
		PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
	}

	if (HoverIndex != INDEX_NONE)
	{
		TArray<FTooltipRow> Rows;
		for (int32 Si = 0; Si < S; ++Si)
		{
			Rows.Add({ Ctx.Series(Si), Data.Series[Si].Name, AshlarChart::FormatValue(Data.Series[Si].Values[HoverIndex], Data.ValueFormat) });
		}
		PaintTooltip(Ctx, Data.Categories[HoverIndex], Rows);
	}
}

// ---------------------------------------------------------------------------------------------
// Pie and donut

void SAshlarChart::PaintPie(FPaintContext& Ctx) const
{
	const int32 N = Data.Categories.Num();
	const bool bSide = UsesSideLegend(Ctx.Size.X);
	const float Legend = LegendHeight(Ctx.Size.X);
	const float AreaW = bSide ? Ctx.Size.X - AshlarChartPaint::SideLegendWidth - 20.f : Ctx.Size.X;
	const float AreaH = Ctx.Size.Y - Legend;
	const bool bHalf = Data.bSemicircle;
	const float SizeBox = bHalf ? FMath::Min(AreaW, AreaH * 2.f - 20.f) : FMath::Min(AreaW, AreaH);
	const float R = 0.45f * SizeBox;
	const FVector2f Center(AreaW * 0.5f, bHalf ? AreaH - 10.f : AreaH * 0.5f);

	// Slices descend by value, as in the reference.
	const TArray<double>& Values = Data.Series[0].Values;
	TArray<int32> Order;
	for (int32 I = 0; I < N; ++I) Order.Add(I);
	Order.Sort([&Values](int32 A, int32 B) { return Values[A] > Values[B]; });
	const TArray<double> Share = AshlarChart::Shares(Values);

	const float StartAngle = bHalf ? -HALF_PI : 0.f;
	const float FullSweep = (bHalf ? PI : 2.f * PI) * Ctx.Progress;

	// Hover hit test.
	int32 HoverSlice = INDEX_NONE;
	if (MouseLocal.IsSet())
	{
		const FVector2f D = *MouseLocal - Center;
		const float Dist = D.Size();
		if (Dist <= R + 8.f && Dist >= (Data.bDonut ? 0.25f * R : 0.f))
		{
			float Angle = FMath::Atan2(D.X, -D.Y);
			if (Angle < StartAngle) Angle += 2.f * PI;
			float Acc = StartAngle;
			for (int32 Index : Order)
			{
				const float Sweep = static_cast<float>(Share[Index]) * FullSweep;
				if (Angle >= Acc && Angle < Acc + Sweep)
				{
					HoverSlice = Index;
					break;
				}
				Acc += Sweep;
			}
		}
	}

	float Acc = StartAngle;
	const float Pad = Data.bDonut ? FMath::DegreesToRadians(0.5f) : 0.f;
	for (int32 Index : Order)
	{
		const float Sweep = static_cast<float>(Share[Index]) * FullSweep;
		if (Sweep <= 0.f)
		{
			continue;
		}
		const int32 ColorIndex = Order.IndexOfByKey(Index);
		FLinearColor Color = Ctx.Series(ColorIndex);
		const bool bHot = Index == HoverSlice;
		if (HoverSlice != INDEX_NONE && !bHot)
		{
			Color.A *= 0.4f;
		}
		// Hovered slice pops out 8px along its bisector.
		const FVector2f Offset = bHot ? AshlarPaint::PolarPoint(FVector2f::ZeroVector, 8.f, Acc + Sweep * 0.5f) : FVector2f::ZeroVector;
		const float A0 = Acc + Pad * 0.5f;
		const float A1 = Acc + Sweep - Pad * 0.5f;
		if (Data.bDonut)
		{
			AshlarPaint::AnnularSector(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Center + Offset, 0.9f * R, R, A0, A1, Color);
			FLinearColor Track = Ctx.L(Ctx.P.Sunk);
			if (HoverSlice != INDEX_NONE && !bHot)
			{
				Track.A *= 0.4f;
			}
			AshlarPaint::AnnularSector(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Center + Offset, 0.252f * R, 0.9f * R, A0, A1, bHot ? AshlarPaint::WithAlpha(Color, 0.18f) : Track);
		}
		else
		{
			AshlarPaint::AnnularSector(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Center + Offset, 0.f, R, A0, A1, Color);
		}
		Acc += Sweep;
	}

	if (Data.bDonut && !bHalf)
	{
		// Total in the hole.
		double Total = 0.0;
		for (double V : Values) Total += V;
		const FString TotalText = AshlarChart::FormatValue(Total, Data.ValueFormat);
		const FSlateFontInfo Big = FAshlarStyle::Font(EAshlarText::NumbersHeadingSm);
		const FVector2f TotalSize = AshlarPaint::MeasureText(TotalText, Big);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, Center - TotalSize * 0.5f - FVector2f(0.f, 7.f), TotalText, Big, Ctx.L(Ctx.P.TextNeutralPrimary));
		const FString Caption = TEXT("Total");
		const FVector2f CaptionSize = AshlarPaint::MeasureText(Caption, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, Center + FVector2f(-CaptionSize.X * 0.5f, TotalSize.Y * 0.5f - 5.f), Caption, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}

	if (Data.bShowLegend)
	{
		if (bSide)
		{
			PaintSideLegend(Ctx, FVector2f(AreaW + 20.f, 0.f), AshlarChartPaint::SideLegendWidth);
		}
		else
		{
			PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
		}
	}

	if (HoverSlice != INDEX_NONE)
	{
		const FString Percent = FString::Printf(TEXT("%.1f%%"), Share[HoverSlice] * 100.0);
		PaintTooltip(Ctx, Data.Categories[HoverSlice], { { Ctx.Series(Order.IndexOfByKey(HoverSlice)), Percent, AshlarChart::FormatValue(Values[HoverSlice], Data.ValueFormat) } });
	}
}

// ---------------------------------------------------------------------------------------------
// Radial

void SAshlarChart::PaintRadial(FPaintContext& Ctx) const
{
	const int32 N = Data.Categories.Num();
	const bool bSide = UsesSideLegend(Ctx.Size.X);
	const float Legend = LegendHeight(Ctx.Size.X);
	const float AreaW = bSide ? Ctx.Size.X - AshlarChartPaint::SideLegendWidth - 20.f : Ctx.Size.X;
	const float AreaH = Ctx.Size.Y - Legend;
	const bool bHalf = Data.bSemicircle;
	const float SizeBox = bHalf ? FMath::Min(AreaW, AreaH * 2.f - 20.f) : FMath::Min(AreaW, AreaH);
	const float R = 0.45f * SizeBox;
	const FVector2f Center(AreaW * 0.5f, bHalf ? AreaH - 10.f : AreaH * 0.5f);
	const float Inner = 0.25f * R;
	const float Ring = (R - Inner) / FMath::Max(1, N);
	const float Thickness = FMath::Max(2.f, Ring - 2.f * 2.f);

	const TArray<double>& Values = Data.Series[0].Values;
	double MaxValue = 0.0;
	for (double V : Values) MaxValue = FMath::Max(MaxValue, V);
	MaxValue = MaxValue > 0.0 ? MaxValue : 1.0;

	const float StartAngle = bHalf ? -HALF_PI : 0.f;
	const float FullSweep = bHalf ? PI : 2.f * PI * 0.999f;

	int32 HoverRing = INDEX_NONE;
	if (MouseLocal.IsSet())
	{
		const float Dist = (*MouseLocal - Center).Size();
		if (Dist >= Inner && Dist <= R)
		{
			HoverRing = FMath::Clamp(N - 1 - FMath::FloorToInt((Dist - Inner) / Ring), 0, N - 1);
		}
	}

	for (int32 I = 0; I < N; ++I)
	{
		// First item on the outside.
		const float Outer = R - I * Ring - 2.f;
		const float InnerR = Outer - Thickness;
		const float Mid = (Outer + InnerR) * 0.5f;
		FLinearColor Color = Ctx.Series(I);
		if (HoverRing != INDEX_NONE && HoverRing != I)
		{
			Color.A *= 0.4f;
		}
		// Quiet track so a short value still reads as part of a whole.
		AshlarPaint::AnnularSector(Ctx.Out, Ctx.Layer, Ctx.Geometry, Center, InnerR, Outer, StartAngle, StartAngle + FullSweep, Ctx.L(Ctx.P.SunkLight), false);

		const float Sweep = static_cast<float>(Shown(0, I) / MaxValue) * FullSweep;
		if (Sweep <= 0.f)
		{
			continue;
		}
		const float Cap = Thickness * 0.5f;
		AshlarPaint::AnnularSector(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Center, InnerR, Outer, StartAngle, StartAngle + Sweep, Color);
		// Rounded ends (cornerRadius in the reference).
		AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, AshlarPaint::PolarPoint(Center, Mid, StartAngle), Cap, Color);
		AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, AshlarPaint::PolarPoint(Center, Mid, StartAngle + Sweep), Cap, Color);
	}

	if (Data.bShowLegend)
	{
		if (bSide)
		{
			PaintSideLegend(Ctx, FVector2f(AreaW + 20.f, 0.f), AshlarChartPaint::SideLegendWidth);
		}
		else
		{
			PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
		}
	}

	if (HoverRing != INDEX_NONE)
	{
		PaintTooltip(Ctx, Data.Categories[HoverRing], { { Ctx.Series(HoverRing), Data.Series[0].Name, AshlarChart::FormatValue(Values[HoverRing], Data.ValueFormat) } });
	}
}

// ---------------------------------------------------------------------------------------------
// Radar

void SAshlarChart::PaintRadar(FPaintContext& Ctx) const
{
	const int32 N = Data.Categories.Num();
	const int32 S = Data.Series.Num();
	const float Legend = LegendHeight(Ctx.Size.X);
	const float AreaH = Ctx.Size.Y - Legend;
	const float SizeBox = FMath::Min(Ctx.Size.X, AreaH);
	const float R = 0.38f * SizeBox;
	const FVector2f Center(Ctx.Size.X * 0.5f, AreaH * 0.5f);

	double MaxValue = 0.0;
	for (const FAshlarChartSeries& Series : Data.Series)
	{
		for (double V : Series.Values) MaxValue = FMath::Max(MaxValue, V);
	}
	const FAshlarAxisScale Scale = AshlarChart::NiceScale(0.0, MaxValue, 6);
	const double Top = Scale.Max > 0.0 ? Scale.Max : 1.0;
	auto Angle = [N](int32 I) { return 2.f * PI * I / FMath::Max(1, N); };

	// Five polygon levels and the spokes, in border-interactive.
	const FLinearColor GridColor = Ctx.L(Ctx.P.BorderInteractive);
	for (int32 Level = 1; Level <= 5; ++Level)
	{
		TArray<FVector2f> Ring;
		for (int32 I = 0; I <= N; ++I)
		{
			Ring.Add(AshlarPaint::PolarPoint(Center, R * Level / 5.f, Angle(I % N)));
		}
		AshlarPaint::Polyline(Ctx.Out, Ctx.Layer, Ctx.Geometry, Ring, GridColor, 1.f);
	}
	for (int32 I = 0; I < N; ++I)
	{
		AshlarPaint::Polyline(Ctx.Out, Ctx.Layer, Ctx.Geometry, { Center, AshlarPaint::PolarPoint(Center, R, Angle(I)) }, GridColor, 1.f);
	}

	// Axis labels.
	int32 HoverAxis = INDEX_NONE;
	if (MouseLocal.IsSet() && (*MouseLocal - Center).Size() <= R * 1.25f)
	{
		const FVector2f D = *MouseLocal - Center;
		float A = FMath::Atan2(D.X, -D.Y);
		if (A < 0.f) A += 2.f * PI;
		HoverAxis = FMath::RoundToInt(A / (2.f * PI) * N) % FMath::Max(1, N);
	}
	for (int32 I = 0; I < N; ++I)
	{
		const FVector2f Anchor = AshlarPaint::PolarPoint(Center, R + 12.f, Angle(I));
		const FVector2f Size = AshlarPaint::MeasureText(Data.Categories[I], Ctx.TickFont);
		const float Sx = FMath::Sin(Angle(I));
		const float Cy = -FMath::Cos(Angle(I));
		const FVector2f Pos(Anchor.X - Size.X * (0.5f - 0.5f * FMath::Sign(Sx) * (FMath::Abs(Sx) > 0.1f ? 1.f : 0.f)),
			Anchor.Y - Size.Y * (0.5f - 0.5f * (FMath::Abs(Cy) > 0.1f ? FMath::Sign(Cy) : 0.f)));
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, Pos, Data.Categories[I], Ctx.TickFont,
			Ctx.L(I == HoverAxis ? Ctx.P.TextNeutralPrimary : Ctx.P.TextNeutralSecondary));
	}

	for (int32 Si = 0; Si < S; ++Si)
	{
		TArray<FVector2f> Shape;
		for (int32 I = 0; I <= N; ++I)
		{
			const double V = Shown(Si, I % N);
			Shape.Add(AshlarPaint::PolarPoint(Center, R * static_cast<float>(V / Top), Angle(I % N)));
		}
		const FLinearColor Color = Ctx.Series(Si);
		if (Data.bFilled)
		{
			TArray<FVector2f> Verts = { Center };
			TArray<uint32> Indices;
			for (int32 I = 0; I < N; ++I)
			{
				Verts.Add(Shape[I]);
				Indices.Append({ 0u, static_cast<uint32>(I + 1), static_cast<uint32>((I + 1) % N + 1) });
			}
			AshlarPaint::Triangles(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, Verts, { AshlarPaint::WithAlpha(Color, 0.2f) }, Indices);
		}
		AshlarPaint::Polyline(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, Shape, Color, AshlarChartPaint::LineWidth);
		if (HoverAxis != INDEX_NONE)
		{
			AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 3, Ctx.Geometry, Shape[HoverAxis], 4.f, Color, Ctx.L(Ctx.P.Foreground), 1.5f);
		}
	}

	if (Data.bShowLegend && S > 0)
	{
		PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
	}

	if (HoverAxis != INDEX_NONE)
	{
		TArray<FTooltipRow> Rows;
		for (int32 Si = 0; Si < S; ++Si)
		{
			Rows.Add({ Ctx.Series(Si), Data.Series[Si].Name, AshlarChart::FormatValue(Data.Series[Si].Values[HoverAxis], Data.ValueFormat) });
		}
		PaintTooltip(Ctx, Data.Categories[HoverAxis], Rows);
	}
}

// ---------------------------------------------------------------------------------------------
// Scatter

void SAshlarChart::PaintScatter(FPaintContext& Ctx) const
{
	using namespace AshlarChartPaint;
	const float Legend = LegendHeight(Ctx.Size.X);
	double MinX = TNumericLimits<double>::Max(), MaxX = TNumericLimits<double>::Lowest();
	double MinY = TNumericLimits<double>::Max(), MaxY = TNumericLimits<double>::Lowest();
	for (const FAshlarScatterSeries& Series : Data.ScatterSeries)
	{
		for (const FAshlarScatterPoint& Point : Series.Points)
		{
			MinX = FMath::Min(MinX, Point.X); MaxX = FMath::Max(MaxX, Point.X);
			MinY = FMath::Min(MinY, Point.Y); MaxY = FMath::Max(MaxY, Point.Y);
		}
	}

	const float XLabelHeight = AshlarPaint::MeasureText(TEXT("Ag"), Ctx.TickFont).Y;
	const float PlotTop = TopMargin;
	const float PlotBottom = Ctx.Size.Y - Legend - XLabelHeight - XLabelGap - (Data.XLabel.IsEmpty() ? 0.f : XLabelHeight + 6.f);
	const FAshlarAxisScale YScale = AshlarChart::NiceScale(MinY, MaxY, FMath::Max(2, FMath::FloorToInt((PlotBottom - PlotTop) / 40.f) + 1), false);

	float Gutter = 0.f;
	for (double Tick : YScale.Ticks)
	{
		Gutter = FMath::Max(Gutter, AshlarPaint::MeasureText(AshlarChart::FormatValue(Tick, Data.ValueFormat), Ctx.TickFont).X);
	}
	const float PlotLeft = FMath::Clamp(Gutter, 20.f, 200.f) + TickGap;
	const float PlotRight = Ctx.Size.X - 8.f;
	const FAshlarAxisScale XScale = AshlarChart::NiceScale(MinX, MaxX, FMath::Max(2, FMath::FloorToInt((PlotRight - PlotLeft) / 80.f)), false);
	auto X = [&](double V) { return PlotLeft + static_cast<float>((V - XScale.Min) / (XScale.Max - XScale.Min)) * (PlotRight - PlotLeft); };
	auto Y = [&](double V) { return PlotBottom - static_cast<float>((V - YScale.Min) / (YScale.Max - YScale.Min)) * (PlotBottom - PlotTop); };

	for (double Tick : YScale.Ticks)
	{
		const float TickY = FMath::RoundToFloat(Y(Tick)) + 0.5f;
		AshlarPaint::DashedLine(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(PlotLeft, TickY), FVector2f(PlotRight, TickY), Ctx.L(Ctx.P.BorderDefault), 1.f, 3.f, 3.f);
		const FString Label = AshlarChart::FormatValue(Tick, Data.ValueFormat);
		const FVector2f Size = AshlarPaint::MeasureText(Label, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(PlotLeft - TickGap - Size.X, TickY - Size.Y * 0.5f), Label, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}
	for (double Tick : XScale.Ticks)
	{
		const float TickX = FMath::RoundToFloat(X(Tick)) + 0.5f;
		AshlarPaint::DashedLine(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(TickX, PlotTop), FVector2f(TickX, PlotBottom), Ctx.L(Ctx.P.BorderDefault), 1.f, 3.f, 3.f);
		const FString Label = AshlarChart::FormatCompact(Tick);
		const FVector2f Size = AshlarPaint::MeasureText(Label, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(TickX - Size.X * 0.5f, PlotBottom + XLabelGap), Label, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}
	if (!Data.XLabel.IsEmpty())
	{
		const FVector2f Size = AshlarPaint::MeasureText(Data.XLabel, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(PlotLeft + (PlotRight - PlotLeft - Size.X) * 0.5f, PlotBottom + XLabelGap + XLabelHeight + 6.f),
			Data.XLabel, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
	}

	// Nearest point under the cursor.
	int32 HotSeries = INDEX_NONE, HotPoint = INDEX_NONE;
	if (MouseLocal.IsSet())
	{
		float Best = 12.f;
		for (int32 Si = 0; Si < Data.ScatterSeries.Num(); ++Si)
		{
			for (int32 Pi = 0; Pi < Data.ScatterSeries[Si].Points.Num(); ++Pi)
			{
				const FAshlarScatterPoint& Point = Data.ScatterSeries[Si].Points[Pi];
				const float Distance = (FVector2f(X(Point.X), Y(Point.Y)) - *MouseLocal).Size();
				if (Distance < Best)
				{
					Best = Distance;
					HotSeries = Si;
					HotPoint = Pi;
				}
			}
		}
	}

	for (int32 Si = 0; Si < Data.ScatterSeries.Num(); ++Si)
	{
		for (int32 Pi = 0; Pi < Data.ScatterSeries[Si].Points.Num(); ++Pi)
		{
			const FAshlarScatterPoint& Point = Data.ScatterSeries[Si].Points[Pi];
			const bool bHot = Si == HotSeries && Pi == HotPoint;
			FLinearColor Color = Ctx.Series(Si);
			if (HotSeries != INDEX_NONE && !bHot)
			{
				Color.A *= 0.3f;
			}
			const float Radius = (bHot ? 6.f : 4.f) * Ctx.Progress;
			AshlarPaint::Circle(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, FVector2f(X(Point.X), Y(Point.Y)), Radius + 0.75f, Color, Ctx.L(Ctx.P.Foreground), 1.5f);
		}
	}

	if (Data.bShowLegend && Data.ScatterSeries.Num() > 0)
	{
		PaintLegend(Ctx, FVector2f(0.f, Ctx.Size.Y - Legend), Ctx.Size.X, false);
	}

	if (HotSeries != INDEX_NONE)
	{
		const FAshlarScatterPoint& Point = Data.ScatterSeries[HotSeries].Points[HotPoint];
		const FString XName = Data.XLabel.IsEmpty() ? TEXT("x") : Data.XLabel;
		const FString YName = Data.YLabel.IsEmpty() ? TEXT("y") : Data.YLabel;
		PaintTooltip(Ctx, Data.ScatterSeries[HotSeries].Name, {
			{ Ctx.Series(HotSeries), XName, AshlarChart::FormatCompact(Point.X) },
			{ Ctx.Series(HotSeries), YName, AshlarChart::FormatValue(Point.Y, Data.ValueFormat) } });
	}
}

// ---------------------------------------------------------------------------------------------
// Single stacked bar

void SAshlarChart::PaintStackedBar(FPaintContext& Ctx) const
{
	const int32 N = Data.Categories.Num();
	const float TrackH = 28.f;
	const float Pad = 4.f;
	const float Gap = 2.f;

	AshlarPaint::ShadowSmall(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f::ZeroVector, FVector2f(Ctx.Size.X, TrackH), AshlarTokens::RadiusS);
	AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 1, Ctx.Geometry, FVector2f::ZeroVector, FVector2f(Ctx.Size.X, TrackH), Ctx.L(Ctx.P.Background),
		AshlarTokens::RadiusS, Ctx.L(Ctx.P.BorderDefault), 1.f);

	TArray<double> Animated;
	for (int32 I = 0; I < N; ++I)
	{
		Animated.Add(Shown(0, I));
	}
	const TArray<double> Share = AshlarChart::Shares(Animated);
	int32 Visible = 0;
	for (double V : Share) Visible += V > 0.0 ? 1 : 0;

	const float Inner = Ctx.Size.X - 2.f * Pad - FMath::Max(0, Visible - 1) * Gap;
	float X = Pad;
	int32 HoverIndex = INDEX_NONE;
	TArray<TPair<float, float>> Spans;
	Spans.SetNum(N);
	for (int32 I = 0; I < N; ++I)
	{
		if (Share[I] <= 0.0)
		{
			Spans[I] = { -1.f, -1.f };
			continue;
		}
		const float W = FMath::Max(2.f, static_cast<float>(Share[I]) * Inner * Ctx.Progress);
		Spans[I] = { X, W };
		if (MouseLocal.IsSet() && MouseLocal->Y >= 0.f && MouseLocal->Y <= TrackH && MouseLocal->X >= X && MouseLocal->X <= X + W)
		{
			HoverIndex = I;
		}
		X += W + Gap;
	}
	for (int32 I = 0; I < N; ++I)
	{
		if (Spans[I].Key < 0.f)
		{
			continue;
		}
		FLinearColor Color = Ctx.Series(I);
		if (HoverIndex != INDEX_NONE && HoverIndex != I)
		{
			Color.A *= 0.4f;
		}
		AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 2, Ctx.Geometry, FVector2f(Spans[I].Key, Pad), FVector2f(Spans[I].Value, TrackH - 2.f * Pad), Color, AshlarTokens::RadiusXs);
	}

	if (Data.bShowLegend)
	{
		const float LegendTopY = TrackH + AshlarChartPaint::LegendTop;
		AshlarPaint::Rect(Ctx.Out, Ctx.Layer, Ctx.Geometry, FVector2f(0.f, LegendTopY), FVector2f(Ctx.Size.X, 1.f), Ctx.L(Ctx.P.BorderDefault));
		PaintLegend(Ctx, FVector2f(0.f, LegendTopY + 1.f), Ctx.Size.X, true);
	}

	if (HoverIndex != INDEX_NONE)
	{
		const TArray<double> TrueShare = AshlarChart::Shares(Data.Series[0].Values);
		PaintTooltip(Ctx, Data.Categories[HoverIndex], { { Ctx.Series(HoverIndex), FString::Printf(TEXT("%.1f%%"), TrueShare[HoverIndex] * 100.0),
			AshlarChart::FormatValue(Data.Series[0].Values[HoverIndex], Data.ValueFormat) } });
	}
}

// ---------------------------------------------------------------------------------------------
// Legends and tooltip

void SAshlarChart::PaintLegend(FPaintContext& Ctx, const FVector2f& Origin, float Width, bool bWithValues) const
{
	using namespace AshlarChartPaint;
	struct FItem { FString Label; FLinearColor Color; float Width; };
	TArray<FItem> Items;

	const bool bSlices = Data.Type == EAshlarChartType::Pie || Data.Type == EAshlarChartType::Radial || Data.Type == EAshlarChartType::SingleStackedBar;
	TArray<int32> ColorOrder;
	if (Data.Type == EAshlarChartType::Pie)
	{
		// Pie colors follow the descending slice order.
		const TArray<double>& Values = Data.Series[0].Values;
		for (int32 I = 0; I < Values.Num(); ++I) ColorOrder.Add(I);
		ColorOrder.Sort([&Values](int32 A, int32 B) { return Values[A] > Values[B]; });
	}
	const int32 Count = bSlices ? Data.Categories.Num() : Data.Type == EAshlarChartType::Scatter ? Data.ScatterSeries.Num() : Data.Series.Num();
	for (int32 I = 0; I < Count; ++I)
	{
		FString Label = bSlices ? Data.Categories[I] : Data.Type == EAshlarChartType::Scatter ? Data.ScatterSeries[I].Name : Data.Series[I].Name;
		if (bWithValues)
		{
			Label += TEXT("  ") + AshlarChart::FormatValue(Data.Series[0].Values[I], Data.ValueFormat);
		}
		const int32 ColorIndex = ColorOrder.Num() > 0 ? ColorOrder.IndexOfByKey(I) : I;
		Items.Add({ Label, Ctx.Series(ColorIndex), LegendSwatch + 6.f + AshlarPaint::MeasureText(Label, Ctx.TickFont).X });
	}

	// Center each row.
	const float RowHeight = 18.f;
	float Y = Origin.Y + LegendTop;
	int32 Start = 0;
	while (Start < Items.Num())
	{
		float RowWidth = 0.f;
		int32 End = Start;
		while (End < Items.Num() && (End == Start || RowWidth + LegendGap + Items[End].Width <= Width))
		{
			RowWidth += (End == Start ? 0.f : LegendGap) + Items[End].Width;
			++End;
		}
		float X = Origin.X + (Width - RowWidth) * 0.5f;
		for (int32 I = Start; I < End; ++I)
		{
			const FVector2f TextSize = AshlarPaint::MeasureText(Items[I].Label, Ctx.TickFont);
			AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(X, Y + (RowHeight - LegendSwatch) * 0.5f), FVector2f(LegendSwatch), Items[I].Color, AshlarTokens::Radius2xs);
			AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(X + LegendSwatch + 6.f, Y + (RowHeight - TextSize.Y) * 0.5f), Items[I].Label, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralPrimary));
			X += Items[I].Width + LegendGap;
		}
		Y += RowHeight + 6.f;
		Start = End;
	}
}

void SAshlarChart::PaintSideLegend(FPaintContext& Ctx, const FVector2f& Origin, float Width) const
{
	// Stacked legend (pie/radial): 32px rows, swatch, label and value; hover row sunk.
	const int32 N = Data.Categories.Num();
	const TArray<double>& Values = Data.Series[0].Values;
	TArray<int32> Order;
	for (int32 I = 0; I < N; ++I) Order.Add(I);
	if (Data.Type == EAshlarChartType::Pie)
	{
		Order.Sort([&Values](int32 A, int32 B) { return Values[A] > Values[B]; });
	}
	const float RowH = 32.f;
	const float TotalH = N * RowH;
	float Y = Origin.Y + FMath::Max(0.f, (Ctx.Size.Y - LegendHeight(Ctx.Size.X) - TotalH) * 0.5f);
	const TArray<double> Share = AshlarChart::Shares(Values);
	for (int32 Row = 0; Row < N; ++Row)
	{
		const int32 I = Order[Row];
		const bool bHot = MouseLocal.IsSet() && MouseLocal->X >= Origin.X && MouseLocal->Y >= Y && MouseLocal->Y < Y + RowH;
		if (bHot)
		{
			AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 3, Ctx.Geometry, FVector2f(Origin.X, Y), FVector2f(Width, RowH), Ctx.L(Ctx.P.Sunk), AshlarTokens::RadiusM);
		}
		const FLinearColor Color = Ctx.Series(Data.Type == EAshlarChartType::Pie ? Row : I);
		AshlarPaint::RoundedBox(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(Origin.X + 8.f, Y + (RowH - 10.f) * 0.5f), FVector2f(10.f), Color, AshlarTokens::Radius2xs);
		const FVector2f LabelSize = AshlarPaint::MeasureText(Data.Categories[I], Ctx.LabelFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(Origin.X + 26.f, Y + (RowH - LabelSize.Y) * 0.5f), Data.Categories[I], Ctx.LabelFont, Ctx.L(Ctx.P.TextNeutralPrimary));
		const FString Value = Data.Type == EAshlarChartType::Pie ? FString::Printf(TEXT("%.0f%%"), Share[I] * 100.0) : AshlarChart::FormatValue(Values[I], Data.ValueFormat);
		const FVector2f ValueSize = AshlarPaint::MeasureText(Value, Ctx.LabelFont);
		AshlarPaint::Text(Ctx.Out, Ctx.Layer + 4, Ctx.Geometry, FVector2f(Origin.X + Width - 8.f - ValueSize.X, Y + (RowH - ValueSize.Y) * 0.5f), Value, Ctx.LabelFont, Ctx.L(Ctx.P.TextNeutralSecondary));
		Y += RowH;
	}
}

void SAshlarChart::PaintTooltip(FPaintContext& Ctx, const FString& Header, const TArray<FTooltipRow>& Rows) const
{
	if (!MouseLocal.IsSet())
	{
		return;
	}
	const float Pad = 8.f;
	const float RowH = 18.f;
	const FVector2f HeaderSize = AshlarPaint::MeasureText(Header, Ctx.LabelHeavyFont);
	float NameW = 0.f, ValueW = 0.f;
	for (const FTooltipRow& Row : Rows)
	{
		NameW = FMath::Max(NameW, AshlarPaint::MeasureText(Row.Name, Ctx.TickFont).X);
		ValueW = FMath::Max(ValueW, AshlarPaint::MeasureText(Row.Value, Ctx.LabelHeavyFont).X);
	}
	const float Width = FMath::Clamp(FMath::Max(HeaderSize.X, 10.f + 6.f + NameW + 16.f + ValueW) + 2.f * Pad, 128.f, 260.f);
	const float Height = Pad + HeaderSize.Y + 6.f + 1.f + 6.f + Rows.Num() * RowH + Pad - 2.f;

	FVector2f Pos = *MouseLocal + FVector2f(20.f, 20.f);
	if (Pos.X + Width > Ctx.Size.X) Pos.X = MouseLocal->X - 20.f - Width;
	if (Pos.Y + Height > Ctx.Size.Y) Pos.Y = FMath::Max(0.f, MouseLocal->Y - 20.f - Height);

	const int32 Layer = Ctx.Layer + 10;
	AshlarPaint::ShadowSmall(Ctx.Out, Layer, Ctx.Geometry, Pos, FVector2f(Width, Height), AshlarTokens::RadiusL);
	AshlarPaint::RoundedBox(Ctx.Out, Layer + 1, Ctx.Geometry, Pos, FVector2f(Width, Height), Ctx.L(Ctx.P.Foreground), AshlarTokens::RadiusL, Ctx.L(Ctx.P.BorderDefault), 1.f);
	AshlarPaint::Text(Ctx.Out, Layer + 2, Ctx.Geometry, Pos + FVector2f(Pad, Pad), Header, Ctx.LabelHeavyFont, Ctx.L(Ctx.P.TextNeutralPrimary));
	const float SepY = Pos.Y + Pad + HeaderSize.Y + 6.f;
	AshlarPaint::Rect(Ctx.Out, Layer + 2, Ctx.Geometry, FVector2f(Pos.X + Pad, SepY), FVector2f(Width - 2.f * Pad, 1.f), Ctx.L(Ctx.P.BorderDefault));

	float Y = SepY + 7.f;
	for (const FTooltipRow& Row : Rows)
	{
		AshlarPaint::RoundedBox(Ctx.Out, Layer + 2, Ctx.Geometry, FVector2f(Pos.X + Pad, Y + (RowH - 10.f) * 0.5f), FVector2f(10.f), Row.Color, AshlarTokens::Radius2xs);
		const FVector2f NameSize = AshlarPaint::MeasureText(Row.Name, Ctx.TickFont);
		AshlarPaint::Text(Ctx.Out, Layer + 2, Ctx.Geometry, FVector2f(Pos.X + Pad + 16.f, Y + (RowH - NameSize.Y) * 0.5f), Row.Name, Ctx.TickFont, Ctx.L(Ctx.P.TextNeutralSecondary));
		const FVector2f ValueSize = AshlarPaint::MeasureText(Row.Value, Ctx.LabelHeavyFont);
		AshlarPaint::Text(Ctx.Out, Layer + 2, Ctx.Geometry, FVector2f(Pos.X + Width - Pad - ValueSize.X, Y + (RowH - ValueSize.Y) * 0.5f), Row.Value, Ctx.LabelHeavyFont, Ctx.L(Ctx.P.TextNeutralPrimary));
		Y += RowH;
	}
}
