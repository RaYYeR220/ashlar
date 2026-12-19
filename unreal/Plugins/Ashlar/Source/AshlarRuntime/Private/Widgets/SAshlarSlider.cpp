#include "Widgets/SAshlarSlider.h"

#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"

namespace AshlarSlider
{
	static constexpr float RootHeight = 20.f;
	static constexpr float TrackHeight = 10.f;
	static constexpr float TrackInset = 10.f;
	static constexpr float Thumb = 20.f;
	static constexpr float LabelGap = 8.f;
	static constexpr int32 MaxMarks = 24;
}

void SAshlarSlider::Construct(const FArguments& InArgs)
{
	Min = InArgs._Min;
	Max = InArgs._Max > InArgs._Min ? InArgs._Max : InArgs._Min + 1.f;
	Step = FMath::Max(0.f, InArgs._Step);
	bShowLabels = InArgs._ShowLabels;
	Format = InArgs._Format;
	OnValuesChanged = InArgs._OnValuesChanged;
	OnValuesCommitted = InArgs._OnValuesCommitted;
	Values = InArgs._Values.Num() > 0 ? InArgs._Values : TArray<float> { Min };
	for (float& V : Values)
	{
		V = Snap(V);
	}
	Values.Sort();
}

void SAshlarSlider::SetValues(const TArray<float>& InValues)
{
	if (DragThumb != INDEX_NONE || InValues.Num() == 0)
	{
		return;
	}
	TArray<float> Snapped;
	for (float V : InValues)
	{
		Snapped.Add(Snap(V));
	}
	Snapped.Sort();
	Values = MoveTemp(Snapped);
}

void SAshlarSlider::SetRange(float InMin, float InMax, float InStep)
{
	Min = InMin;
	Max = InMax > InMin ? InMax : InMin + 1.f;
	Step = FMath::Max(0.f, InStep);
	for (float& V : Values)
	{
		V = Snap(V);
	}
}

float SAshlarSlider::Snap(float Value) const
{
	Value = FMath::Clamp(Value, Min, Max);
	if (Step > 0.f)
	{
		Value = Min + FMath::RoundToFloat((Value - Min) / Step) * Step;
		Value = FMath::Clamp(Value, Min, Max);
	}
	return Value;
}

FString SAshlarSlider::FormatValue(float Value) const
{
	const bool bIntegral = Step >= 1.f || (Step == 0.f && Max - Min > 20.f);
	FString Number;
	if (bIntegral)
	{
		Number = FString::FromInt(FMath::RoundToInt(Value));
	}
	else
	{
		const int32 Decimals = Step > 0.f ? FMath::Clamp(FMath::CeilToInt(-FMath::LogX(10.f, Step) - 1e-4f), 1, 3) : 2;
		Number = FString::SanitizeFloat(FMath::RoundToFloat(Value * FMath::Pow(10.f, Decimals)) / FMath::Pow(10.f, Decimals), 0);
	}
	return Format.IsEmpty() ? Number : Format.Replace(TEXT("{0}"), *Number);
}

FVector2D SAshlarSlider::ComputeDesiredSize(float) const
{
	const float LabelHeight = bShowLabels ? AshlarSlider::LabelGap + FAshlarStyle::TextToken(EAshlarText::LabelSm).SizePx * 1.25f : 0.f;
	return FVector2D(200.f, AshlarSlider::RootHeight + LabelHeight);
}

float SAshlarSlider::ValueToX(float Value, float Width) const
{
	const float Usable = FMath::Max(1.f, Width - 2.f * AshlarSlider::TrackInset);
	return AshlarSlider::TrackInset + (Value - Min) / (Max - Min) * Usable;
}

float SAshlarSlider::XToValue(float X, float Width) const
{
	const float Usable = FMath::Max(1.f, Width - 2.f * AshlarSlider::TrackInset);
	return Snap(Min + (X - AshlarSlider::TrackInset) / Usable * (Max - Min));
}

int32 SAshlarSlider::NearestThumb(float X, float Width) const
{
	int32 Best = 0;
	float BestDistance = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < Values.Num(); ++Index)
	{
		const float Distance = FMath::Abs(ValueToX(Values[Index], Width) - X);
		if (Distance < BestDistance || (Distance == BestDistance && X > ValueToX(Values[Index], Width)))
		{
			Best = Index;
			BestDistance = Distance;
		}
	}
	return Best;
}

int32 SAshlarSlider::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace AshlarSlider;
	const FAshlarPalette& P = FAshlarStyle::Palette();
	auto L = [&InWidgetStyle, bParentEnabled, this](const FColor& C)
	{
		FLinearColor Color = FAshlarStyle::ToLinear(C) * InWidgetStyle.GetColorAndOpacityTint();
		if (!ShouldBeEnabled(bParentEnabled))
		{
			Color.A *= 0.5f;
		}
		return Color;
	};

	const float Width = AllottedGeometry.GetLocalSize().X;
	const float TrackY = (RootHeight - TrackHeight) * 0.5f;

	// Track.
	AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, FVector2f(0.f, TrackY), FVector2f(Width, TrackHeight), L(P.Sunk), AshlarTokens::RadiusS);

	// Range: from the start (or the first thumb) to the last thumb.
	const float FromX = Values.Num() > 1 ? ValueToX(Values[0], Width) - TrackInset : 0.f;
	const float ToX = ValueToX(Values.Last(), Width) + TrackInset - 2.f;
	if (Values.Last() > Min || Values.Num() > 1)
	{
		AshlarPaint::RoundedBox(Out, LayerId + 1, AllottedGeometry, FVector2f(FromX, TrackY), FVector2f(FMath::Max(0.f, ToX - FromX), TrackHeight),
			L(P.InteractiveAccentDefault), AshlarTokens::RadiusS);
	}

	// Step marks.
	if (Step > 0.f)
	{
		const int32 Count = FMath::RoundToInt((Max - Min) / Step);
		if (Count > 0 && Count <= MaxMarks)
		{
			for (int32 Mark = 1; Mark < Count; ++Mark)
			{
				const float MarkValue = Min + Mark * Step;
				const bool bActive = Values.Num() > 1 ? (MarkValue >= Values[0] && MarkValue <= Values.Last()) : MarkValue <= Values[0];
				AshlarPaint::Circle(Out, LayerId + 2, AllottedGeometry, FVector2f(ValueToX(MarkValue, Width), RootHeight * 0.5f), 2.f,
					bActive ? L(P.Foreground) : L(P.TextNeutralTertiary));
			}
		}
	}

	// Thumbs.
	const FSlateFontInfo LabelFont = FAshlarStyle::Font(EAshlarText::LabelSm);
	for (int32 Index = 0; Index < Values.Num(); ++Index)
	{
		const float CenterX = ValueToX(Values[Index], Width);
		const FVector2f ThumbPos(CenterX - Thumb * 0.5f, 0.f);
		const bool bHot = Index == DragThumb || Index == HoverThumb;
		AshlarPaint::ShadowSmall(Out, LayerId + 3, AllottedGeometry, ThumbPos, FVector2f(Thumb), AshlarTokens::RadiusS);
		AshlarPaint::RoundedBox(Out, LayerId + 4, AllottedGeometry, ThumbPos, FVector2f(Thumb),
			L(bHot ? P.Foreground : P.Foreground), AshlarTokens::RadiusS, L(P.BorderDefault), 1.f);
		if (bHot)
		{
			AshlarPaint::RoundedBox(Out, LayerId + 4, AllottedGeometry, ThumbPos + FVector2f(1.f), FVector2f(Thumb - 2.f), L(P.Sunk), AshlarTokens::RadiusS - 1.f);
		}
		AshlarPaint::RoundedBox(Out, LayerId + 5, AllottedGeometry, FVector2f(CenterX - 3.f, RootHeight * 0.5f - 3.f), FVector2f(6.f),
			L(P.InteractiveAccentDefault), 1.f);

		// Value bubble above the thumb while hovered or dragged.
		if (bHot)
		{
			const FString Text = FormatValue(Values[Index]);
			const FVector2f TextSize = AshlarPaint::MeasureText(Text, LabelFont);
			const FVector2f BubbleSize = TextSize + FVector2f(2.f * 6.f, 2.f * 4.f);
			const FVector2f BubblePos(CenterX - BubbleSize.X * 0.5f, -BubbleSize.Y - 10.f);
			AshlarPaint::ShadowSmall(Out, LayerId + 6, AllottedGeometry, BubblePos, BubbleSize, AshlarTokens::RadiusS);
			AshlarPaint::RoundedBox(Out, LayerId + 7, AllottedGeometry, BubblePos, BubbleSize, L(P.Foreground), AshlarTokens::RadiusS, L(P.BorderInteractive), 1.f);
			AshlarPaint::Text(Out, LayerId + 8, AllottedGeometry, BubblePos + FVector2f(6.f, 4.f), Text, LabelFont, L(P.TextNeutralPrimary));
		}
	}

	if (bShowLabels)
	{
		const FString MinText = FormatValue(Min);
		const FString MaxText = FormatValue(Max);
		const float LabelY = RootHeight + LabelGap;
		AshlarPaint::Text(Out, LayerId + 2, AllottedGeometry, FVector2f(4.f, LabelY), MinText, LabelFont, L(P.TextNeutralSecondary));
		const float MaxWidth = AshlarPaint::MeasureText(MaxText, LabelFont).X;
		AshlarPaint::Text(Out, LayerId + 2, AllottedGeometry, FVector2f(Width - 4.f - MaxWidth, LabelY), MaxText, LabelFont, L(P.TextNeutralSecondary));
	}
	return LayerId + 8;
}

void SAshlarSlider::UpdateDrag(const FGeometry& Geometry, const FVector2D& ScreenPosition)
{
	if (DragThumb == INDEX_NONE)
	{
		return;
	}
	const float Width = Geometry.GetLocalSize().X;
	const float X = Geometry.AbsoluteToLocal(ScreenPosition).X;
	float NewValue = XToValue(X, Width);
	if (Values.Num() > 1)
	{
		// Thumbs never cross.
		NewValue = DragThumb == 0 ? FMath::Min(NewValue, Values[1]) : FMath::Max(NewValue, Values[DragThumb - 1]);
	}
	if (Values[DragThumb] != NewValue)
	{
		Values[DragThumb] = NewValue;
		OnValuesChanged.ExecuteIfBound(Values);
	}
}

FReply SAshlarSlider::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !IsEnabled())
	{
		return FReply::Unhandled();
	}
	const float X = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()).X;
	DragThumb = NearestThumb(X, MyGeometry.GetLocalSize().X);
	FocusThumb = DragThumb;
	UpdateDrag(MyGeometry, MouseEvent.GetScreenSpacePosition());
	return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this), EFocusCause::Mouse);
}

FReply SAshlarSlider::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (DragThumb == INDEX_NONE)
	{
		return FReply::Unhandled();
	}
	DragThumb = INDEX_NONE;
	OnValuesCommitted.ExecuteIfBound(Values);
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SAshlarSlider::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (DragThumb != INDEX_NONE)
	{
		UpdateDrag(MyGeometry, MouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}
	const float X = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()).X;
	const int32 Nearest = NearestThumb(X, MyGeometry.GetLocalSize().X);
	HoverThumb = FMath::Abs(ValueToX(Values[Nearest], MyGeometry.GetLocalSize().X) - X) <= AshlarSlider::Thumb ? Nearest : INDEX_NONE;
	return FReply::Unhandled();
}

void SAshlarSlider::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseLeave(MouseEvent);
	HoverThumb = INDEX_NONE;
}

FReply SAshlarSlider::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	const float Delta = Step > 0.f ? Step : (Max - Min) / 100.f;
	float Direction = 0.f;
	if (Key == EKeys::Left || Key == EKeys::Down) Direction = -1.f;
	if (Key == EKeys::Right || Key == EKeys::Up) Direction = 1.f;
	if (Direction == 0.f || !Values.IsValidIndex(FocusThumb))
	{
		return FReply::Unhandled();
	}
	float NewValue = Snap(Values[FocusThumb] + Direction * Delta);
	if (Values.Num() > 1)
	{
		NewValue = FocusThumb == 0 ? FMath::Min(NewValue, Values[1]) : FMath::Max(NewValue, Values[FocusThumb - 1]);
	}
	Values[FocusThumb] = NewValue;
	OnValuesChanged.ExecuteIfBound(Values);
	OnValuesCommitted.ExecuteIfBound(Values);
	return FReply::Handled();
}

FCursorReply SAshlarSlider::OnCursorQuery(const FGeometry&, const FPointerEvent&) const
{
	return FCursorReply::Cursor(EMouseCursor::Hand);
}
