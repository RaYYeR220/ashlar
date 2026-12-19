#include "Widgets/AshlarText.h"

#include "Styling/CoreStyle.h"
#include "Theme/AshlarIconFont.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SToolTip.h"

void SAshlarTextBlock::Construct(const FArguments& InArgs)
{
	Style = InArgs._Style;
	bWrap = InArgs._Wrap;
	STextBlock::Construct(STextBlock::FArguments()
		.Text(InArgs._Text)
		.Font(FAshlarStyle::Font(Style))
		.ColorAndOpacity(InArgs._ColorAndOpacity)
		.AutoWrapText(bWrap)
		.LineHeightPercentage(bWrap ? FAshlarStyle::LineHeightPercentage(Style) : 1.f)
		.ApplyLineHeightToBottomLine(false));
}

FVector2D SAshlarTextBlock::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	const FVector2D Wrapped = STextBlock::ComputeDesiredSize(LayoutScaleMultiplier);
	if (!bWrap)
	{
		return Wrapped;
	}
	const FString& Current = GetText().ToString();
	if (Current != MeasuredText)
	{
		MeasuredText = Current;
		MeasuredWidth = AshlarPaint::MeasureText(Current, FAshlarStyle::Font(Style)).X;
	}
	return FVector2D(FMath::Max(Wrapped.X, static_cast<double>(MeasuredWidth)), Wrapped.Y);
}

namespace
{
	/** SToolTip whose Ashlar-styled content counts as empty while its text is. */
	class SAshlarToolTip : public SToolTip
	{
	public:
		SLATE_BEGIN_ARGS(SAshlarToolTip) {}
			SLATE_ATTRIBUTE(FText, Text)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Label = InArgs._Text;
			SToolTip::Construct(SToolTip::FArguments()
				.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
				.TextMargin(FMargin(0.f))
				[
					// react-ui tooltip content: elevated surface, hairline, radius s, body-sm, 248px max.
					SNew(SBox)
					.MaxDesiredWidth(248.f)
					[
						SNew(SAshlarPanel)
						.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::PopoverBackground))
						.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderInteractive))
						.Radius(AshlarTokens::RadiusS)
						.Padding(FMargin(AshlarTokens::SpaceS, AshlarTokens::SpaceXs))
						[
							SNew(STextBlock)
							.Text(Label)
							.Font(FAshlarStyle::Font(EAshlarText::BodySm))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
							.AutoWrapText(true)
						]
					]
				]);
		}

		virtual bool IsEmpty() const override
		{
			return Label.Get().IsEmpty();
		}

	private:
		TAttribute<FText> Label;
	};
}

namespace Ashlar
{
	TSharedRef<STextBlock> Text(const TAttribute<FText>& InText, EAshlarText Style, FAshlarColorToken Color, bool bWrap)
	{
		return SNew(SAshlarTextBlock)
			.Text(InText)
			.Style(Style)
			.ColorAndOpacity(FAshlarStyle::ColorAttr(Color))
			.Wrap(bWrap);
	}

	TSharedRef<STextBlock> FittedText(const TAttribute<FText>& InText, EAshlarText Style, FAshlarColorToken Color)
	{
		TSharedRef<STextBlock> Block = SNew(STextBlock)
			.Text(InText)
			.Font(FAshlarStyle::Font(Style))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(Color))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
		const TWeakPtr<STextBlock> Weak = Block;
		Block->SetToolTip(Tooltip(TAttribute<FText>::CreateLambda([Weak]()
		{
			const TSharedPtr<STextBlock> Pinned = Weak.Pin();
			const bool bCut = Pinned.IsValid() && Pinned->GetDesiredSize().X > Pinned->GetCachedGeometry().GetLocalSize().X + 0.5;
			return bCut ? Pinned->GetText() : FText::GetEmpty();
		})));
		return Block;
	}

	TSharedRef<SToolTip> Tooltip(const TAttribute<FText>& InText)
	{
		return SNew(SAshlarToolTip).Text(InText);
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
