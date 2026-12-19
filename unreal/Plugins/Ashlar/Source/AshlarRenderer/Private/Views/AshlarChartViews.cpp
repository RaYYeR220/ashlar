// The nine charts. Their data children (Series, Slice, ScatterSeries, Point) have no widgets:
// the chart reads them from its own props and calls SAshlarChart::SetData, which animates from
// what is on screen, so a chart that fills in while the answer streams grows instead of jumping.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Charts/AshlarChartData.h"
#include "Widgets/SAshlarChart.h"

namespace
{
	/** labels + Series[] (or the tabular form: series as rows, labels as column names). */
	void ReadSeries(const FAshlarProps& Props, FAshlarChartData& Data)
	{
		const ashlar::Array& Rows = Props.Array("series");
		if (!Rows.empty() && Rows.front().isArray())
		{
			// Tabular: column 0 is the category, columns 1+ are the series named by `labels`.
			const TArray<FString> Columns = AshlarValue::ToStringArray(Props.Get("labels"));
			for (int32 Column = 1; Column < Columns.Num(); ++Column)
			{
				Data.Series.Add({ Columns[Column], {} });
			}
			for (const ashlar::Value& Row : Rows)
			{
				const ashlar::Array* Cells = Row.asArrayPtr();
				if (!Cells || Cells->empty())
				{
					continue;
				}
				Data.Categories.Add(AshlarValue::ToString(&Cells->front()));
				for (int32 Column = 1; Column < Columns.Num(); ++Column)
				{
					const ashlar::Value* Cell = static_cast<size_t>(Column) < Cells->size() ? &(*Cells)[static_cast<size_t>(Column)] : nullptr;
					Data.Series[Column - 1].Values.Add(AshlarValue::ToNumber(Cell).Get(0.0));
				}
			}
			return;
		}

		Data.Categories = AshlarValue::ToStringArray(Props.Get("labels"));
		for (const FAshlarProps& Series : Props.Items("series"))
		{
			Data.Series.Add({ Series.String("category"), AshlarValue::ToNumberArray(Series.Get("values")) });
		}
	}

	/** labels + values, or the legacy form: labels as Slice elements {category, value}. */
	void ReadSlices(const FAshlarProps& Props, FAshlarChartData& Data)
	{
		FAshlarChartSeries Series;
		const ashlar::Array& Labels = Props.Array("labels");
		if (!Labels.empty() && Labels.front().isElement())
		{
			for (const FAshlarProps& Slice : Props.Items("labels"))
			{
				Data.Categories.Add(Slice.String("category"));
				Series.Values.Add(Slice.Number("value", 0.0));
			}
		}
		else
		{
			Data.Categories = AshlarValue::ToStringArray(Props.Get("labels"));
			Series.Values = AshlarValue::ToNumberArray(Props.Get("values"));
		}
		Data.Series.Add(MoveTemp(Series));
	}

	void ReadScatter(const FAshlarProps& Props, FAshlarChartData& Data)
	{
		for (const FAshlarProps& Set : Props.Items("datasets"))
		{
			FAshlarScatterSeries Series;
			Series.Name = Set.String("name");
			for (const FAshlarProps& Point : Set.Items("points"))
			{
				// A point is drawn once both coordinates are numbers (react-ui skips it until then).
				const TOptional<double> X = Point.OptionalNumber("x");
				const TOptional<double> Y = Point.OptionalNumber("y");
				if (X.IsSet() && Y.IsSet())
				{
					Series.Points.Add({ X.GetValue(), Y.GetValue() });
				}
			}
			Data.ScatterSeries.Add(MoveTemp(Series));
		}
	}

	class FAshlarChartView : public FAshlarView
	{
	public:
		explicit FAshlarChartView(EAshlarChartType InType) : Type(InType) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Chart, SAshlarChart);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const FAshlarProps& P = Props();
			// `height` (bar, line, area) is the whole chart; a composite card's body forces 180.
			float Height = 296.f;
			if (Context.PlacementOf(Node.Key()).Is(TEXT("CompositeCardItem")))
			{
				Height = 180.f;
			}
			else if (const TOptional<double> Requested = P.OptionalNumber("height"))
			{
				Height = FMath::Clamp(static_cast<float>(Requested.GetValue()), 120.f, 1200.f);
			}
			Chart->SetHeight(Height - 40.f);
			FAshlarChartData Data;
			Data.Type = Type;
			Data.XLabel = P.String("xLabel");
			Data.YLabel = P.String("yLabel");

			switch (Type)
			{
			case EAshlarChartType::Bar:
			case EAshlarChartType::HorizontalBar:
				ReadSeries(P, Data);
				// stackGroups (grouped bars stacked per group id) is drawn as one stack.
				Data.bStacked = P.Enum("variant", { "grouped", "stacked" }, 0) == 1
					|| (Type == EAshlarChartType::Bar && P.Get("stackGroups") && P.Get("stackGroups")->isObject() && !P.Get("stackGroups")->asObjectPtr()->empty());
				break;
			case EAshlarChartType::Line:
			case EAshlarChartType::Area:
			{
				ReadSeries(P, Data);
				static constexpr EAshlarCurve Curves[] = { EAshlarCurve::Linear, EAshlarCurve::Natural, EAshlarCurve::Step };
				Data.Curve = Curves[P.Enum("variant", { "linear", "natural", "step" }, 1)];
				Data.bShowDots = Type == EAshlarChartType::Line;
				break;
			}
			case EAshlarChartType::Radar:
				ReadSeries(P, Data);
				Data.bFilled = true;
				break;
			case EAshlarChartType::Pie:
				ReadSlices(P, Data);
				Data.bDonut = P.Enum("variant", { "pie", "donut" }, 0) == 1;
				Data.bSemicircle = P.Enum("appearance", { "circular", "semiCircular" }, 0) == 1;
				break;
			case EAshlarChartType::Radial:
			case EAshlarChartType::SingleStackedBar:
				ReadSlices(P, Data);
				break;
			case EAshlarChartType::Scatter:
				ReadScatter(P, Data);
				break;
			}

			const FAshlarChartData Normalized = AshlarChart::Normalize(Data);
			if (!SameData(Normalized, Chart->GetData()))
			{
				Chart->SetData(Normalized);
			}
		}

	private:
		static bool SameData(const FAshlarChartData& A, const FAshlarChartData& B)
		{
			if (A.Type != B.Type || A.Categories != B.Categories || A.Series.Num() != B.Series.Num() || A.ScatterSeries.Num() != B.ScatterSeries.Num()
				|| A.bStacked != B.bStacked || A.Curve != B.Curve || A.bDonut != B.bDonut || A.bSemicircle != B.bSemicircle
				|| A.XLabel != B.XLabel || A.YLabel != B.YLabel)
			{
				return false;
			}
			for (int32 Index = 0; Index < A.Series.Num(); ++Index)
			{
				if (A.Series[Index].Name != B.Series[Index].Name || A.Series[Index].Values != B.Series[Index].Values)
				{
					return false;
				}
			}
			for (int32 Index = 0; Index < A.ScatterSeries.Num(); ++Index)
			{
				const FAshlarScatterSeries& SA = A.ScatterSeries[Index];
				const FAshlarScatterSeries& SB = B.ScatterSeries[Index];
				if (SA.Name != SB.Name || SA.Points.Num() != SB.Points.Num())
				{
					return false;
				}
				for (int32 Point = 0; Point < SA.Points.Num(); ++Point)
				{
					if (SA.Points[Point].X != SB.Points[Point].X || SA.Points[Point].Y != SB.Points[Point].Y)
					{
						return false;
					}
				}
			}
			return true;
		}

		EAshlarChartType Type;
		TSharedPtr<SAshlarChart> Chart;
	};

	FAshlarViewFactory ChartFactory(EAshlarChartType Type)
	{
		return [Type] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarChartView>(Type)); };
	}
}

namespace AshlarViews
{
	void RegisterChartViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("BarChart"), ChartFactory(EAshlarChartType::Bar));
		Registry.Register(TEXT("HorizontalBarChart"), ChartFactory(EAshlarChartType::HorizontalBar));
		Registry.Register(TEXT("LineChart"), ChartFactory(EAshlarChartType::Line));
		Registry.Register(TEXT("AreaChart"), ChartFactory(EAshlarChartType::Area));
		Registry.Register(TEXT("RadarChart"), ChartFactory(EAshlarChartType::Radar));
		Registry.Register(TEXT("PieChart"), ChartFactory(EAshlarChartType::Pie));
		Registry.Register(TEXT("RadialChart"), ChartFactory(EAshlarChartType::Radial));
		Registry.Register(TEXT("SingleStackedBarChart"), ChartFactory(EAshlarChartType::SingleStackedBar));
		Registry.Register(TEXT("ScatterChart"), ChartFactory(EAshlarChartType::Scatter));
		Registry.RegisterData(TEXT("Series"));
		Registry.RegisterData(TEXT("Slice"));
		Registry.RegisterData(TEXT("ScatterSeries"));
		Registry.RegisterData(TEXT("Point"));
	}
}
