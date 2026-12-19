#include "Widgets/AshlarText.h"

#include "Theme/AshlarIconFont.h"

namespace Ashlar
{
	TSharedRef<STextBlock> Text(const TAttribute<FText>& InText, EAshlarText Style, FAshlarColorToken Color, bool bWrap)
	{
		return SNew(STextBlock)
			.Text(InText)
			.Font(FAshlarStyle::Font(Style))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(Color))
			.AutoWrapText(bWrap)
			.LineHeightPercentage(bWrap ? FAshlarStyle::LineHeightPercentage(Style) : 1.f)
			.ApplyLineHeightToBottomLine(false);
	}

	TSharedRef<STextBlock> Glyph(const FString& IconName, float SizePx, const TAttribute<FSlateColor>& Color)
	{
		return SNew(STextBlock)
			.Text(FText::FromString(AshlarIconFont::Glyph(IconName)))
			.Font(AshlarIconFont::Font(SizePx))
			.ColorAndOpacity(Color);
	}

	TSharedRef<STextBlock> ForegroundText(const TAttribute<FText>& InText, EAshlarText Style)
	{
		return SNew(STextBlock)
			.Text(InText)
			.Font(FAshlarStyle::Font(Style))
			.ColorAndOpacity(FSlateColor::UseForeground());
	}
}

void SAshlarIcon::Construct(const FArguments& InArgs)
{
	Icon = InArgs._Icon;
	Color = InArgs._Color;
	Size = InArgs._Size;
	StrokeWidth = InArgs._StrokeWidth;
}

int32 SAshlarIcon::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FLinearColor Tint = Color.Get().GetColor(InWidgetStyle) * InWidgetStyle.GetColorAndOpacityTint();
	const FVector2f Local = FVector2f(AllottedGeometry.GetLocalSize());
	const float Side = FMath::Min(Local.X, Local.Y);
	AshlarPaint::Icon(OutDrawElements, LayerId, AllottedGeometry, (Local - FVector2f(Side)) * 0.5f, Side, Icon.Get(), Tint, StrokeWidth);
	return LayerId;
}
