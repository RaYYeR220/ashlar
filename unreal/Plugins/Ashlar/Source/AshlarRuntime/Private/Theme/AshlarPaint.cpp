#include "Theme/AshlarPaint.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Theme/AshlarStyle.h"

namespace AshlarPaint
{
	static FPaintGeometry Paint(const FGeometry& Geometry, const FVector2f& Position, const FVector2f& Size)
	{
		return Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position));
	}

	void RoundedBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, const FLinearColor& Fill, const FVector4f& Radii, const FLinearColor& Outline, float OutlineWidth)
	{
		if (Size.X <= 0.f || Size.Y <= 0.f || (Fill.A <= 0.f && (Outline.A <= 0.f || OutlineWidth <= 0.f)))
		{
			return;
		}
		const float MaxRadius = 0.5f * FMath::Min(Size.X, Size.Y);
		const FVector4f Clamped(FMath::Min(Radii.X, MaxRadius), FMath::Min(Radii.Y, MaxRadius), FMath::Min(Radii.Z, MaxRadius), FMath::Min(Radii.W, MaxRadius));
		const FSlateRoundedBoxBrush Brush(Fill, FVector4(Clamped.X, Clamped.Y, Clamped.Z, Clamped.W), Outline, OutlineWidth);
		FSlateDrawElement::MakeBox(Out, Layer, Paint(Geometry, Position, Size), &Brush, ESlateDrawEffect::None, Fill);
	}

	void RoundedBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, const FLinearColor& Fill, float Radius, const FLinearColor& Outline, float OutlineWidth)
	{
		RoundedBox(Out, Layer, Geometry, Position, Size, Fill, FVector4f(Radius, Radius, Radius, Radius), Outline, OutlineWidth);
	}

	void Circle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Center, float Radius,
		const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth)
	{
		RoundedBox(Out, Layer, Geometry, Center - FVector2f(Radius), FVector2f(Radius * 2.f), Fill, Radius, Outline, OutlineWidth);
	}

	void Rect(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, const FLinearColor& Fill)
	{
		if (Size.X <= 0.f || Size.Y <= 0.f || Fill.A <= 0.f)
		{
			return;
		}
		static const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		FSlateDrawElement::MakeBox(Out, Layer, Paint(Geometry, Position, Size), White, ESlateDrawEffect::None, Fill);
	}

	void Shadow(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, float Radius, const FAshlarShadow& InShadow)
	{
		if (InShadow.Color.A <= 0.f)
		{
			return;
		}
		// A gaussian blur of the box is approximated by nested boxes growing across the blur
		// radius, each adding a slice of the opacity: dense at the core, fading at the rim.
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(InShadow.Blur / 2.f), 1, 8);
		const float SliceAlpha = InShadow.Color.A / static_cast<float>(Steps);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float T = Steps == 1 ? 0.5f : static_cast<float>(Step) / static_cast<float>(Steps - 1);
			const float Grow = InShadow.Spread + InShadow.Blur * (T - 0.5f);
			const FVector2f Pos = Position + FVector2f(-Grow, InShadow.OffsetY - Grow);
			const FVector2f Dim = Size + FVector2f(2.f * Grow);
			if (Dim.X <= 0.f || Dim.Y <= 0.f)
			{
				continue;
			}
			FLinearColor Color = InShadow.Color;
			Color.A = SliceAlpha;
			RoundedBox(Out, Layer, Geometry, Pos, Dim, Color, FMath::Max(0.f, Radius + Grow));
		}
	}

	void ShadowSmall(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, float Radius)
	{
		// --openui-shadow-s: 0 1px 3px -2px (2% / 6% dark), 0 2px 5px -2px (4% / 10% dark)
		const bool bDark = FAshlarStyle::GetTheme() == EAshlarTheme::Dark;
		Shadow(Out, Layer, Geometry, Position, Size, Radius, { 1.f, 3.f, -2.f, FLinearColor(0, 0, 0, bDark ? 0.06f : 0.02f) });
		Shadow(Out, Layer, Geometry, Position, Size, Radius, { 2.f, 5.f, -2.f, FLinearColor(0, 0, 0, bDark ? 0.10f : 0.04f) });
	}

	void ShadowPopover(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FVector2f& Size, float Radius)
	{
		// react-ui menu surface: 0 4px 12px -2px black 5%, 0 16px 32px -8px black 8%
		const bool bDark = FAshlarStyle::GetTheme() == EAshlarTheme::Dark;
		const float Boost = bDark ? 2.5f : 1.f;
		Shadow(Out, Layer, Geometry, Position, Size, Radius, { 4.f, 12.f, -2.f, FLinearColor(0, 0, 0, 0.05f * Boost) });
		Shadow(Out, Layer, Geometry, Position, Size, Radius, { 16.f, 32.f, -8.f, FLinearColor(0, 0, 0, 0.08f * Boost) });
	}

	void Triangles(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const TArray<FVector2f>& Points,
		const TArray<FLinearColor>& Colors, const TArray<uint32>& Indices)
	{
		if (Points.Num() < 3 || Indices.Num() < 3 || !FSlateApplication::IsInitialized())
		{
			return;
		}
		static const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();

		TArray<FSlateVertex> Verts;
		Verts.Reserve(Points.Num());
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FLinearColor& Color = Colors.IsValidIndex(Index) ? Colors[Index] : Colors.Last();
			Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Points[Index], FVector2f(0.5f, 0.5f), Color.ToFColor(true)));
		}
		TArray<SlateIndex> SlateIndices;
		SlateIndices.Reserve(Indices.Num());
		for (uint32 Index : Indices)
		{
			SlateIndices.Add(static_cast<SlateIndex>(Index));
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Verts, SlateIndices, nullptr, 0, 0);
	}

	void AnnularSector(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Center,
		float InnerRadius, float OuterRadius, float StartAngle, float EndAngle, const FLinearColor& Color, bool bSmoothEdges)
	{
		const float Sweep = EndAngle - StartAngle;
		if (Sweep <= 1e-4f || OuterRadius <= InnerRadius || Color.A <= 0.f)
		{
			return;
		}
		const int32 Segments = FMath::Clamp(FMath::CeilToInt(Sweep / (2.f * PI) * 128.f), 2, 128);
		TArray<FVector2f> Points;
		TArray<uint32> Indices;
		Points.Reserve((Segments + 1) * 2);
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const float A = StartAngle + Sweep * Step / Segments;
			Points.Add(PolarPoint(Center, OuterRadius, A));
			Points.Add(PolarPoint(Center, InnerRadius, A));
			if (Step > 0)
			{
				const uint32 Base = (Step - 1) * 2;
				Indices.Append({ Base, Base + 1, Base + 2, Base + 1, Base + 3, Base + 2 });
			}
		}
		Triangles(Out, Layer, Geometry, Points, { Color }, Indices);

		if (bSmoothEdges)
		{
			// Hairline outlines along the curved edges hide the aliasing of the triangle mesh.
			TArray<FVector2f> Outer, Inner;
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				Outer.Add(Points[Step * 2]);
				Inner.Add(Points[Step * 2 + 1]);
			}
			Polyline(Out, Layer, Geometry, Outer, Color, 1.f);
			if (InnerRadius > 0.5f)
			{
				Polyline(Out, Layer, Geometry, Inner, Color, 1.f);
			}
			Polyline(Out, Layer, Geometry, { Points[0], Points[1] }, Color, 1.f);
			Polyline(Out, Layer, Geometry, { Points[Segments * 2], Points[Segments * 2 + 1] }, Color, 1.f);
		}
	}

	void Polyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const TArray<FVector2f>& Points,
		const FLinearColor& Color, float Thickness)
	{
		if (Points.Num() < 2 || Color.A <= 0.f)
		{
			return;
		}
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true, Thickness);
	}

	void DashedLine(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& From,
		const FVector2f& To, const FLinearColor& Color, float Thickness, float Dash, float Gap)
	{
		const FVector2f Delta = To - From;
		const float Length = Delta.Size();
		if (Length <= 0.f || Dash <= 0.f)
		{
			return;
		}
		const FVector2f Dir = Delta / Length;
		const bool bAxisAligned = FMath::IsNearlyZero(Dir.X) || FMath::IsNearlyZero(Dir.Y);
		for (float Start = 0.f; Start < Length; Start += Dash + Gap)
		{
			const float End = FMath::Min(Start + Dash, Length);
			const FVector2f A = From + Dir * Start;
			const FVector2f B = From + Dir * End;
			if (bAxisAligned)
			{
				// Axis-aligned dashes as boxes stay pixel crisp.
				const FVector2f Min(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y));
				const FVector2f Size = FMath::IsNearlyZero(Dir.Y) ? FVector2f(FMath::Abs(B.X - A.X), Thickness) : FVector2f(Thickness, FMath::Abs(B.Y - A.Y));
				Rect(Out, Layer, Geometry, Min - (FMath::IsNearlyZero(Dir.Y) ? FVector2f(0.f, Thickness * 0.5f) : FVector2f(Thickness * 0.5f, 0.f)), Size, Color);
			}
			else
			{
				Polyline(Out, Layer, Geometry, { A, B }, Color, Thickness);
			}
		}
	}

	void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position,
		const FString& InText, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		if (InText.IsEmpty() || Color.A <= 0.f)
		{
			return;
		}
		const FVector2f Size = MeasureText(InText, Font);
		FSlateDrawElement::MakeText(Out, Layer, Paint(Geometry, Position, Size), InText, Font, ESlateDrawEffect::None, Color);
	}

	FVector2f MeasureText(const FString& InText, const FSlateFontInfo& Font)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return FVector2f::ZeroVector;
		}
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		return FVector2f(Measure->Measure(InText, Font));
	}

	static const TCHAR* const Ellipsis = TEXT("\u2026");

	FString FitText(const FString& InText, const FSlateFontInfo& Font, float MaxWidth)
	{
		if (InText.IsEmpty() || MeasureText(InText, Font).X <= MaxWidth)
		{
			return InText;
		}
		if (MeasureText(Ellipsis, Font).X > MaxWidth)
		{
			return FString();
		}
		// The longest prefix that still fits with the ellipsis.
		int32 Low = 0;
		int32 High = InText.Len() - 1;
		while (Low < High)
		{
			const int32 Mid = (Low + High + 1) / 2;
			if (MeasureText(InText.Left(Mid).TrimEnd() + Ellipsis, Font).X <= MaxWidth)
			{
				Low = Mid;
			}
			else
			{
				High = Mid - 1;
			}
		}
		return InText.Left(Low).TrimEnd() + Ellipsis;
	}

	TArray<FString> WrapText(const FString& InText, const FSlateFontInfo& Font, float MaxWidth, int32 MaxLines)
	{
		TArray<FString> Lines;
		if (InText.IsEmpty() || MaxWidth <= 0.f)
		{
			Lines.Add(InText);
			return Lines;
		}

		TArray<FString> Words;
		InText.ParseIntoArrayWS(Words);
		FString Line;
		auto Fits = [&](const FString& Candidate) { return MeasureText(Candidate, Font).X <= MaxWidth; };
		for (const FString& Word : Words)
		{
			if (!Fits(Word))
			{
				// Longer than a line: break it character by character.
				for (const TCHAR Char : Word)
				{
					const FString Next = Line + Char;
					if (!Line.IsEmpty() && !Fits(Next))
					{
						Lines.Add(Line);
						Line = FString::Chr(Char);
					}
					else
					{
						Line = Next;
					}
				}
				continue;
			}
			const FString Candidate = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && !Fits(Candidate))
			{
				Lines.Add(Line);
				Line = Word;
			}
			else
			{
				Line = Candidate;
			}
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
		if (Lines.Num() == 0)
		{
			Lines.Add(InText);
		}
		if (MaxLines > 0 && Lines.Num() > MaxLines)
		{
			Lines.SetNum(MaxLines);
			// Force the ellipsis on the last kept line: drop characters until it fits with one.
			FString& Last = Lines.Last();
			while (!Last.IsEmpty() && !Fits(Last + Ellipsis))
			{
				Last.LeftChopInline(1);
			}
			Last = Last.TrimEnd() + Ellipsis;
		}
		return Lines;
	}

	float CubicBezier(float X1, float Y1, float X2, float Y2, float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		auto Sample = [](float A1, float A2, float S) { const float U = 1.f - S; return 3.f * U * U * S * A1 + 3.f * U * S * S * A2 + S * S * S; };
		auto Slope = [](float A1, float A2, float S) { const float U = 1.f - S; return 3.f * U * U * A1 + 6.f * U * S * (A2 - A1) + 3.f * S * S * (1.f - A2); };
		// Solve x(s) = T for s with Newton steps, then evaluate y(s).
		float S = T;
		for (int32 Iteration = 0; Iteration < 6; ++Iteration)
		{
			const float Error = Sample(X1, X2, S) - T;
			const float D = Slope(X1, X2, S);
			if (FMath::Abs(Error) < 1e-4f || FMath::Abs(D) < 1e-6f)
			{
				break;
			}
			S = FMath::Clamp(S - Error / D, 0.f, 1.f);
		}
		return Sample(Y1, Y2, S);
	}

	// ---------------------------------------------------------------------------------------
	// Icons, authored on Lucide's 24 x 24 grid.

	struct FIconPen
	{
		FSlateWindowElementList& Out;
		int32 Layer;
		const FGeometry& Geometry;
		FVector2f Origin;
		float Scale;
		FLinearColor Color;
		float Stroke;

		FVector2f P(float X, float Y) const { return Origin + FVector2f(X, Y) * Scale; }

		void Line(std::initializer_list<FVector2f> Grid) const
		{
			TArray<FVector2f> Points;
			for (const FVector2f& G : Grid)
			{
				Points.Add(P(G.X, G.Y));
			}
			Polyline(Out, Layer, Geometry, Points, Color, Stroke * Scale);
		}

		void Box(float X, float Y, float W, float H, float R) const
		{
			const float Half = 0.5f * Stroke * Scale;
			RoundedBox(Out, Layer, Geometry, P(X, Y) - FVector2f(Half), FVector2f(W, H) * Scale + FVector2f(2.f * Half),
				FLinearColor::Transparent, (R + Stroke * 0.5f) * Scale, Color, Stroke * Scale);
		}

		void Ring(float X, float Y, float R) const
		{
			const float Outer = R * Scale + 0.5f * Stroke * Scale;
			Circle(Out, Layer, Geometry, P(X, Y), Outer, FLinearColor::Transparent, Color, Stroke * Scale);
		}

		void Dot(float X, float Y, float R) const
		{
			Circle(Out, Layer, Geometry, P(X, Y), R * Scale, Color);
		}
	};

	void Icon(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2f& Position, float Size,
		EAshlarIcon InIcon, const FLinearColor& Color, float StrokeWidth)
	{
		const FIconPen Pen { Out, Layer, Geometry, Position, Size / 24.f, Color, StrokeWidth };
		switch (InIcon)
		{
		case EAshlarIcon::ChevronDown: Pen.Line({ { 6, 9 }, { 12, 15 }, { 18, 9 } }); break;
		case EAshlarIcon::ChevronUp: Pen.Line({ { 18, 15 }, { 12, 9 }, { 6, 15 } }); break;
		case EAshlarIcon::ChevronLeft: Pen.Line({ { 15, 18 }, { 9, 12 }, { 15, 6 } }); break;
		case EAshlarIcon::ChevronRight: Pen.Line({ { 9, 18 }, { 15, 12 }, { 9, 6 } }); break;
		case EAshlarIcon::Check: Pen.Line({ { 20, 6 }, { 9, 17 }, { 4, 12 } }); break;
		case EAshlarIcon::Close:
			Pen.Line({ { 18, 6 }, { 6, 18 } });
			Pen.Line({ { 6, 6 }, { 18, 18 } });
			break;
		case EAshlarIcon::Copy:
			Pen.Box(8, 8, 14, 14, 2);
			Pen.Line({ { 4, 16 }, { 4, 4 }, { 16, 4 } });
			break;
		case EAshlarIcon::Calendar:
			Pen.Box(3, 4, 18, 18, 2);
			Pen.Line({ { 16, 2 }, { 16, 6 } });
			Pen.Line({ { 8, 2 }, { 8, 6 } });
			Pen.Line({ { 3, 10 }, { 21, 10 } });
			break;
		case EAshlarIcon::Info:
			Pen.Ring(12, 12, 10);
			Pen.Line({ { 12, 16 }, { 12, 12 } });
			Pen.Dot(12, 8, 1.1f);
			break;
		case EAshlarIcon::AlertTriangle:
			Pen.Line({ { 12, 3 }, { 22, 20 }, { 2, 20 }, { 12, 3 } });
			Pen.Line({ { 12, 9 }, { 12, 13 } });
			Pen.Dot(12, 17, 1.1f);
			break;
		case EAshlarIcon::CircleCheck:
			Pen.Ring(12, 12, 10);
			Pen.Line({ { 9, 12 }, { 11, 14 }, { 15, 10 } });
			break;
		case EAshlarIcon::CircleX:
			Pen.Ring(12, 12, 10);
			Pen.Line({ { 15, 9 }, { 9, 15 } });
			Pen.Line({ { 9, 9 }, { 15, 15 } });
			break;
		case EAshlarIcon::Image:
			Pen.Box(3, 3, 18, 18, 2);
			Pen.Ring(9, 9, 2);
			Pen.Line({ { 21, 15 }, { 16, 10 }, { 5, 21 } });
			break;
		case EAshlarIcon::Plus:
			Pen.Line({ { 5, 12 }, { 19, 12 } });
			Pen.Line({ { 12, 5 }, { 12, 19 } });
			break;
		case EAshlarIcon::Minus: Pen.Line({ { 5, 12 }, { 19, 12 } }); break;
		case EAshlarIcon::Sun:
			Pen.Ring(12, 12, 4);
			Pen.Line({ { 12, 2 }, { 12, 4 } });
			Pen.Line({ { 12, 20 }, { 12, 22 } });
			Pen.Line({ { 2, 12 }, { 4, 12 } });
			Pen.Line({ { 20, 12 }, { 22, 12 } });
			Pen.Line({ { 4.93f, 4.93f }, { 6.34f, 6.34f } });
			Pen.Line({ { 17.66f, 17.66f }, { 19.07f, 19.07f } });
			Pen.Line({ { 4.93f, 19.07f }, { 6.34f, 17.66f } });
			Pen.Line({ { 17.66f, 6.34f }, { 19.07f, 4.93f } });
			break;
		case EAshlarIcon::Moon:
		{
			// Lucide "moon": M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z. A 270 degree arc of the outer
			// circle, closed by the inner bite (a half circle centered on (16.5, 7.5)).
			TArray<FVector2f> Points;
			for (int32 I = 0; I <= 36; ++I)
			{
				const float A = FMath::DegreesToRadians(270.f * I / 36.f);
				Points.Add(Pen.P(12.f + 9.f * FMath::Cos(A), 12.f + 9.f * FMath::Sin(A)));
			}
			const float BiteRadius = 6.364f;
			for (int32 I = 1; I <= 18; ++I)
			{
				const float A = FMath::DegreesToRadians(225.f - 180.f * I / 18.f);
				Points.Add(Pen.P(16.5f + BiteRadius * FMath::Cos(A), 7.5f + BiteRadius * FMath::Sin(A)));
			}
			Polyline(Out, Layer, Geometry, Points, Color, StrokeWidth * Pen.Scale);
			break;
		}
		case EAshlarIcon::ExternalLink:
			Pen.Line({ { 15, 3 }, { 21, 3 }, { 21, 9 } });
			Pen.Line({ { 10, 14 }, { 21, 3 } });
			Pen.Line({ { 18, 13 }, { 18, 19 }, { 17.4f, 20.4f }, { 16, 21 }, { 5, 21 }, { 3.6f, 20.4f }, { 3, 19 }, { 3, 8 }, { 3.6f, 6.6f }, { 5, 6 }, { 11, 6 } });
			break;
		default:
			break;
		}
	}
}
