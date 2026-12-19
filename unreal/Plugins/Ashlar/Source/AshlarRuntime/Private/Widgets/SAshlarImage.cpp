#include "Widgets/SAshlarImage.h"

#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"

void SAshlarImage::Construct(const FArguments& InArgs)
{
	AspectRatio = FMath::Max(0.1f, InArgs._AspectRatio);
	Fit = InArgs._Fit;
	Radius = InArgs._Radius;
	DesiredWidth = InArgs._DesiredWidth;
	AltText = InArgs._AltText;
	SetUrl(InArgs._Url);
}

SAshlarImage::~SAshlarImage()
{
	Unbind();
}

void SAshlarImage::Unbind()
{
	if (Resource.IsValid() && ChangedHandle.IsValid())
	{
		Resource->OnChanged.Remove(ChangedHandle);
	}
	ChangedHandle.Reset();
	Resource.Reset();
}

void SAshlarImage::SetUrl(const FString& InUrl)
{
	if (InUrl == Url && (Resource.IsValid() || InUrl.IsEmpty()))
	{
		return;
	}
	Unbind();
	Url = InUrl;
	if (!Url.IsEmpty())
	{
		Resource = FAshlarImageCache::Get().Request(Url);
		ChangedHandle = Resource->OnChanged.AddSPLambda(this, [this]() { Invalidate(EInvalidateWidgetReason::Layout); });
	}
}

void SAshlarImage::SetAspectRatio(float InAspectRatio)
{
	AspectRatio = FMath::Max(0.1f, InAspectRatio);
	Invalidate(EInvalidateWidgetReason::Layout);
}

EAshlarImageState SAshlarImage::GetState() const
{
	return Resource.IsValid() ? Resource->GetState() : EAshlarImageState::Loading;
}

FVector2D SAshlarImage::ComputeDesiredSize(float) const
{
	const float Width = FMath::Max(1.f, static_cast<float>(GetTickSpaceGeometry().GetLocalSize().X));
	const float Basis = Width > 1.f ? Width : DesiredWidth;
	return FVector2D(DesiredWidth, Basis / AspectRatio);
}

int32 SAshlarImage::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAshlarPalette& P = FAshlarStyle::Palette();
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	auto L = [Opacity](const FColor& C) { return AshlarPaint::WithAlpha(FAshlarStyle::ToLinear(C), Opacity); };
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const double Now = FSlateApplication::Get().GetCurrentTime();
	const EAshlarImageState State = GetState();

	if (State == EAshlarImageState::Ready)
	{
		const FIntPoint ImageSize = Resource->GetSize();
		const float ImageAspect = static_cast<float>(ImageSize.X) / FMath::Max(1, ImageSize.Y);
		const float BoxAspect = Size.X / FMath::Max(1.f, Size.Y);

		FSlateBrush Brush = *Resource->GetBrush();
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radius, FSlateColor(L(P.BorderDefault)), 1.f);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;

		FVector2f DrawPos = FVector2f::ZeroVector;
		FVector2f DrawSize = Size;
		if (Fit == EAshlarImageFit::Cover)
		{
			// Crop the texture to the box aspect, centered.
			FBox2f UV(FVector2f(0.f), FVector2f(1.f));
			if (ImageAspect > BoxAspect)
			{
				const float Visible = BoxAspect / ImageAspect;
				UV = FBox2f(FVector2f((1.f - Visible) * 0.5f, 0.f), FVector2f((1.f + Visible) * 0.5f, 1.f));
			}
			else
			{
				const float Visible = ImageAspect / BoxAspect;
				UV = FBox2f(FVector2f(0.f, (1.f - Visible) * 0.5f), FVector2f(1.f, (1.f + Visible) * 0.5f));
			}
			Brush.SetUVRegion(UV);
		}
		else
		{
			// Contain: letterbox on the foreground surface.
			AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, L(P.Foreground), Radius, L(P.BorderDefault), 1.f);
			DrawSize = ImageAspect > BoxAspect ? FVector2f(Size.X, Size.X / ImageAspect) : FVector2f(Size.Y * ImageAspect, Size.Y);
			DrawPos = (Size - DrawSize) * 0.5f;
		}

		const float FadeIn = FMath::Clamp(static_cast<float>((Now - Resource->GetReadyTime()) / 0.2), 0.f, 1.f);
		FSlateDrawElement::MakeBox(Out, LayerId + 1, AllottedGeometry.ToPaintGeometry(DrawSize, FSlateLayoutTransform(DrawPos)),
			&Brush, ESlateDrawEffect::None, FLinearColor(1.f, 1.f, 1.f, Opacity * FadeIn));
		return LayerId + 1;
	}

	if (State == EAshlarImageState::Failed)
	{
		AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, L(P.Sunk), Radius, L(P.BorderDefault), 1.f);
		const FSlateFontInfo Font = FAshlarStyle::Font(EAshlarText::LabelXs);
		const FString Message = AltText.IsEmpty() ? FString(TEXT("Image unavailable")) : AltText.ToString();
		const FVector2f TextSize = AshlarPaint::MeasureText(Message, Font);
		const float Block = 20.f + 8.f + TextSize.Y;
		const FVector2f Top((Size.X - 20.f) * 0.5f, (Size.Y - Block) * 0.5f);
		AshlarPaint::Icon(Out, LayerId + 1, AllottedGeometry, Top, 20.f, EAshlarIcon::Image, L(P.TextNeutralTertiary), 1.75f);
		AshlarPaint::Text(Out, LayerId + 1, AllottedGeometry, FVector2f((Size.X - TextSize.X) * 0.5f, Top.Y + 28.f), Message, Font, L(P.TextNeutralSecondary));
		return LayerId + 1;
	}

	// Loading: skeleton.scss pulse (0.3 -> 0.85 -> 0.3 over 1.2 s) plus a soft travelling sheen.
	const float Phase = static_cast<float>(FMath::Fmod(Now, 1.2) / 1.2);
	const float Pulse = FMath::Lerp(0.3f, 0.85f, 0.5f - 0.5f * FMath::Cos(Phase * 2.f * PI));
	AshlarPaint::RoundedBox(Out, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, AshlarPaint::WithAlpha(L(P.Elevated), Pulse), Radius);

	const float SweepPhase = static_cast<float>(FMath::Fmod(Now, 1.6) / 1.6);
	const float BandWidth = Size.X * 0.35f;
	const float BandX = FMath::Lerp(-BandWidth, Size.X, SweepPhase);
	const FLinearColor Sheen = AshlarPaint::WithAlpha(L(P.Foreground), 0.35f);
	const FLinearColor Clear = AshlarPaint::WithAlpha(Sheen, 0.f);
	const float X0 = FMath::Max(0.f, BandX);
	const float X1 = FMath::Clamp(BandX + BandWidth * 0.5f, X0, Size.X);
	const float X2 = FMath::Min(Size.X, BandX + BandWidth);
	const float Inset = FMath::Min(Radius, Size.Y * 0.5f);
	if (X2 > X0)
	{
		auto Lerp = [&](float X) { return X <= BandX + BandWidth * 0.5f ? FMath::Lerp(Clear, Sheen, (X - BandX) / (BandWidth * 0.5f)) : FMath::Lerp(Sheen, Clear, (X - BandX - BandWidth * 0.5f) / (BandWidth * 0.5f)); };
		const TArray<FVector2f> Points = { { X0, Inset }, { X0, Size.Y - Inset }, { X1, Inset }, { X1, Size.Y - Inset }, { X2, Inset }, { X2, Size.Y - Inset } };
		const TArray<FLinearColor> Colors = { Lerp(X0), Lerp(X0), Lerp(X1), Lerp(X1), Lerp(X2), Lerp(X2) };
		AshlarPaint::Triangles(Out, LayerId + 1, AllottedGeometry, Points, Colors, { 0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4 });
	}
	return LayerId + 1;
}
