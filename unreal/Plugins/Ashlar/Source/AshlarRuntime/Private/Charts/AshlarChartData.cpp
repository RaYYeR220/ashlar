#include "Charts/AshlarChartData.h"

namespace AshlarChart
{
	// react-ui Charts/utils/PalletUtils: OCEAN_DEFAULT, the only built-in ramp (dark to light).
	// The default themes define no chart palette, so this is what OpenUI renders.
	static const FColor OceanRamp[] = {
		FColor(0x0D, 0x47, 0xA1), FColor(0x15, 0x65, 0xC0), FColor(0x19, 0x76, 0xD2), FColor(0x1E, 0x88, 0xE5),
		FColor(0x21, 0x96, 0xF3), FColor(0x42, 0xA5, 0xF5), FColor(0x64, 0xB5, 0xF6), FColor(0x90, 0xCA, 0xF9),
		FColor(0xBB, 0xDE, 0xFB), FColor(0xE3, 0xF2, 0xFD), FColor(0xEF, 0xF8, 0xFF),
	};

	static double Clean(double Value)
	{
		return FMath::IsFinite(Value) ? Value : 0.0;
	}

	static bool IsPartOfWhole(EAshlarChartType Type)
	{
		return Type == EAshlarChartType::Pie || Type == EAshlarChartType::Radial || Type == EAshlarChartType::SingleStackedBar;
	}

	FAshlarChartData Normalize(const FAshlarChartData& In)
	{
		FAshlarChartData Out = In;
		Out.Series.Reset();

		int32 Longest = 0;
		for (const FAshlarChartSeries& Series : In.Series)
		{
			Longest = FMath::Max(Longest, Series.Values.Num());
		}
		if (Out.Categories.Num() == 0)
		{
			for (int32 Index = 0; Index < Longest; ++Index)
			{
				Out.Categories.Add(FString::FromInt(Index + 1));
			}
		}
		const int32 Count = Out.Categories.Num();

		for (const FAshlarChartSeries& Series : In.Series)
		{
			if (Series.Values.Num() == 0)
			{
				continue;
			}
			FAshlarChartSeries& Clean = Out.Series.Add_GetRef(Series);
			Clean.Values.SetNumZeroed(Count);
			for (double& Value : Clean.Values)
			{
				Value = AshlarChart::Clean(Value);
				if (IsPartOfWhole(In.Type))
				{
					Value = FMath::Max(0.0, Value);
				}
			}
			if (Clean.Name.IsEmpty())
			{
				Clean.Name = FString::Printf(TEXT("Series %d"), Out.Series.Num());
			}
		}

		for (FAshlarScatterSeries& Series : Out.ScatterSeries)
		{
			for (FAshlarScatterPoint& Point : Series.Points)
			{
				Point.X = Clean(Point.X);
				Point.Y = Clean(Point.Y);
			}
		}
		Out.ScatterSeries.RemoveAll([](const FAshlarScatterSeries& S) { return S.Points.Num() == 0; });
		return Out;
	}

	FAshlarAxisScale NiceScale(double Min, double Max, int32 MaxTicks, bool bIncludeZero)
	{
		FAshlarAxisScale Scale;
		if (bIncludeZero)
		{
			Min = FMath::Min(Min, 0.0);
			Max = FMath::Max(Max, 0.0);
		}
		if (FMath::IsNearlyEqual(Min, Max))
		{
			Max = Min + 1.0;
		}
		MaxTicks = FMath::Max(2, MaxTicks);

		const double RawStep = (Max - Min) / (MaxTicks - 1);
		const double Magnitude = FMath::Pow(10.0, FMath::FloorToDouble(FMath::LogX(10.0, RawStep)));
		const double Normalized = RawStep / Magnitude;
		const double Nice = Normalized <= 1.0 ? 1.0 : Normalized <= 2.0 ? 2.0 : Normalized <= 2.5 ? 2.5 : Normalized <= 5.0 ? 5.0 : 10.0;
		Scale.Step = Nice * Magnitude;
		Scale.Min = FMath::FloorToDouble(Min / Scale.Step + 1e-9) * Scale.Step;
		Scale.Max = FMath::CeilToDouble(Max / Scale.Step - 1e-9) * Scale.Step;
		if (Scale.Max <= Scale.Min)
		{
			Scale.Max = Scale.Min + Scale.Step;
		}
		for (double Tick = Scale.Min; Tick <= Scale.Max + Scale.Step * 0.5; Tick += Scale.Step)
		{
			Scale.Ticks.Add(FMath::Abs(Tick) < Scale.Step * 1e-9 ? 0.0 : Tick);
		}
		return Scale;
	}

	void ValueRange(const FAshlarChartData& Data, double& OutMin, double& OutMax)
	{
		OutMin = 0.0;
		OutMax = 0.0;
		const int32 Count = Data.Categories.Num();
		if (Data.bStacked && (Data.Type == EAshlarChartType::Bar || Data.Type == EAshlarChartType::HorizontalBar || Data.Type == EAshlarChartType::Area))
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				double Positive = 0.0, Negative = 0.0;
				for (const FAshlarChartSeries& Series : Data.Series)
				{
					const double V = Series.Values.IsValidIndex(Index) ? Series.Values[Index] : 0.0;
					(V >= 0.0 ? Positive : Negative) += V;
				}
				OutMax = FMath::Max(OutMax, Positive);
				OutMin = FMath::Min(OutMin, Negative);
			}
			return;
		}
		for (const FAshlarChartSeries& Series : Data.Series)
		{
			for (double V : Series.Values)
			{
				OutMax = FMath::Max(OutMax, V);
				OutMin = FMath::Min(OutMin, V);
			}
		}
	}

	TArray<FLinearColor> SeriesColors(int32 Count, EAshlarChartType Type)
	{
		const int32 N = UE_ARRAY_COUNT(OceanRamp);
		const int32 Mid = N / 2;
		TArray<FLinearColor> Colors;
		if (Count <= 0)
		{
			return Colors;
		}
		auto At = [N](int32 Index) { return FLinearColor(OceanRamp[((Index % N) + N) % N]); };

		if (Type == EAshlarChartType::SingleStackedBar)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Colors.Add(At(Index));
			}
			return Colors;
		}
		if (Count == 1)
		{
			Colors.Add(At(Mid));
			return Colors;
		}
		if (Count == 2)
		{
			Colors.Add(At(FMath::Max(Mid - 1, 0)));
			Colors.Add(At(FMath::Min(Mid + 1, N - 1)));
			return Colors;
		}
		const int32 Offset = (Count - 1) / 2;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Colors.Add(At(Mid + Index - Offset));
		}
		return Colors;
	}

	FString FormatCompact(double Value)
	{
		const double Abs = FMath::Abs(Value);
		struct FUnit { double Size; const TCHAR* Suffix; };
		static const FUnit Units[] = { { 1e12, TEXT("T") }, { 1e9, TEXT("B") }, { 1e6, TEXT("M") }, { 1e3, TEXT("K") } };
		for (const FUnit& Unit : Units)
		{
			if (Abs >= Unit.Size)
			{
				const double Scaled = Value / Unit.Size;
				FString Text = FString::Printf(TEXT("%.1f"), Scaled);
				Text.RemoveFromEnd(TEXT(".0"));
				return Text + Unit.Suffix;
			}
		}
		if (FMath::IsNearlyEqual(Value, FMath::RoundToDouble(Value)))
		{
			return FString::Printf(TEXT("%lld"), static_cast<long long>(FMath::RoundToDouble(Value)));
		}
		FString Text = FString::Printf(TEXT("%.2f"), Value);
		Text.RemoveFromEnd(TEXT("0"));
		return Text;
	}

	FString FormatValue(double Value, const FString& Template)
	{
		if (Template.IsEmpty())
		{
			return FormatCompact(Value);
		}
		// A negative value keeps its sign in front of a prefix: -$1.2M, not $-1.2M.
		const int32 Slot = Template.Find(TEXT("{0}"));
		if (Value < 0.0 && Slot > 0)
		{
			return TEXT("-") + Template.Replace(TEXT("{0}"), *FormatCompact(-Value));
		}
		return Template.Replace(TEXT("{0}"), *FormatCompact(Value));
	}

	FAshlarCategoryLabelLayout LayoutCategoryLabels(int32 Count, float SlotWidth, float WidestLabel)
	{
		FAshlarCategoryLabelLayout Layout;
		if (Count <= 0 || SlotWidth <= 0.f)
		{
			return Layout;
		}
		const float Needed = FMath::Min(WidestLabel, MinCategoryLabelWidth) + CategoryLabelGap;
		Layout.Interval = FMath::Clamp(FMath::CeilToInt(Needed / SlotWidth), 1, Count);
		Layout.LabelWidth = FMath::Max(0.f, SlotWidth * Layout.Interval - CategoryLabelGap);
		return Layout;
	}

	void CategoryLabelSpan(float Center, float LabelWidth, float Min, float Max, float& OutLeft, float& OutRight)
	{
		OutLeft = FMath::Max(Min, Center - LabelWidth * 0.5f);
		OutRight = FMath::Max(OutLeft, FMath::Min(Max, Center + LabelWidth * 0.5f));
	}

	TArray<double> Shares(const TArray<double>& Values)
	{
		double Total = 0.0;
		for (double V : Values)
		{
			Total += FMath::Max(0.0, V);
		}
		TArray<double> Out;
		for (double V : Values)
		{
			Out.Add(Total > 0.0 ? FMath::Max(0.0, V) / Total : 0.0);
		}
		return Out;
	}

	TArray<FVector2f> MonotoneCurve(const TArray<FVector2f>& P, int32 SamplesPerSegment)
	{
		const int32 N = P.Num();
		if (N < 3)
		{
			return P;
		}

		// Fritsch-Carlson tangents.
		TArray<float> Delta, Tangent;
		Delta.SetNum(N - 1);
		Tangent.SetNum(N);
		for (int32 I = 0; I < N - 1; ++I)
		{
			const float Dx = P[I + 1].X - P[I].X;
			Delta[I] = Dx != 0.f ? (P[I + 1].Y - P[I].Y) / Dx : 0.f;
		}
		Tangent[0] = Delta[0];
		Tangent[N - 1] = Delta[N - 2];
		for (int32 I = 1; I < N - 1; ++I)
		{
			Tangent[I] = (Delta[I - 1] * Delta[I] <= 0.f) ? 0.f : (Delta[I - 1] + Delta[I]) * 0.5f;
		}
		for (int32 I = 0; I < N - 1; ++I)
		{
			if (Delta[I] == 0.f)
			{
				Tangent[I] = Tangent[I + 1] = 0.f;
				continue;
			}
			const float A = Tangent[I] / Delta[I];
			const float B = Tangent[I + 1] / Delta[I];
			const float H = A * A + B * B;
			if (H > 9.f)
			{
				const float T = 3.f / FMath::Sqrt(H);
				Tangent[I] = T * A * Delta[I];
				Tangent[I + 1] = T * B * Delta[I];
			}
		}

		TArray<FVector2f> Out;
		Out.Reserve((N - 1) * SamplesPerSegment + 1);
		for (int32 I = 0; I < N - 1; ++I)
		{
			const float Dx = P[I + 1].X - P[I].X;
			for (int32 S = 0; S < SamplesPerSegment; ++S)
			{
				const float T = static_cast<float>(S) / SamplesPerSegment;
				const float T2 = T * T, T3 = T2 * T;
				const float H00 = 2.f * T3 - 3.f * T2 + 1.f;
				const float H10 = T3 - 2.f * T2 + T;
				const float H01 = -2.f * T3 + 3.f * T2;
				const float H11 = T3 - T2;
				const float Y = H00 * P[I].Y + H10 * Dx * Tangent[I] + H01 * P[I + 1].Y + H11 * Dx * Tangent[I + 1];
				Out.Add(FVector2f(P[I].X + Dx * T, Y));
			}
		}
		Out.Add(P.Last());
		return Out;
	}

	TArray<FVector2f> StepCurve(const TArray<FVector2f>& P)
	{
		if (P.Num() < 2)
		{
			return P;
		}
		TArray<FVector2f> Out;
		Out.Add(P[0]);
		for (int32 I = 0; I < P.Num() - 1; ++I)
		{
			const float MidX = (P[I].X + P[I + 1].X) * 0.5f;
			Out.Add(FVector2f(MidX, P[I].Y));
			Out.Add(FVector2f(MidX, P[I + 1].Y));
		}
		Out.Add(P.Last());
		return Out;
	}
}
