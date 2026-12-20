#include "Widgets/AshlarText.h"

#include "Layout/ArrangedChildren.h"
#include "Styling/CoreStyle.h"
#include "Theme/AshlarIconFont.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SToolTip.h"

namespace AshlarLayout
{
	bool PushWidths(const SWidget& Widget, const FGeometry& Geometry)
	{
		FArrangedChildren Children(EVisibility::Visible);
		Widget.ArrangeChildren(Geometry, Children);
		bool bChanged = false;
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			const FArrangedWidget& Child = Children[Index];
			if (const TSharedPtr<FAshlarLayoutWidth> Width = Child.Widget->GetMetaData<FAshlarLayoutWidth>())
			{
				bChanged |= Width->SetWidth(static_cast<float>(Child.Geometry.GetLocalSize().X));
			}
			bChanged |= PushWidths(*Child.Widget, Child.Geometry);
		}
		return bChanged;
	}
}

void SAshlarWrapTextBlock::Construct(const STextBlock::FArguments& InArgs)
{
	bWrap = InArgs._AutoWrapText.Get(false);
	STextBlock::FArguments Args = InArgs;
	if (bWrap)
	{
		// The block wraps at WrapTextAt, which follows the width it is given (SetWrapWidth). Until
		// it has one it measures as one line, as an auto-wrapping block does before its first paint.
		Args._AutoWrapText = false;
		Args._WrapTextAt = 0.f;
	}
	STextBlock::Construct(Args);
	if (bWrap)
	{
		AddMetadata(MakeShared<FAshlarLayoutWidth>([this](float Width) { return SetWrapWidth(Width); }));
	}
}

bool SAshlarWrapTextBlock::SetWrapWidth(float Width)
{
	if (!bWrap || Width < 1.f || FMath::IsNearlyEqual(Width, WrapWidth, 0.25f))
	{
		return false;
	}
	WrapWidth = Width;
	SetWrapTextAt(Width);
	return true;
}

int32 SAshlarWrapTextBlock::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// Painted in a box no layout pass told it about (outside a surface, or arranged anew since):
	// wrap at the box, as AutoWrapText does, and be measured at it next frame.
	SAshlarWrapTextBlock* Self = const_cast<SAshlarWrapTextBlock*>(this);
	if (Self->SetWrapWidth(static_cast<float>(AllottedGeometry.GetLocalSize().X)))
	{
		Self->Invalidate(EInvalidateWidgetReason::Layout);
	}
	return STextBlock::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
}

void SAshlarTextBlock::Construct(const FArguments& InArgs)
{
	Style = InArgs._Style;
	SAshlarWrapTextBlock::Construct(STextBlock::FArguments()
		.Text(InArgs._Text)
		.Font(FAshlarStyle::Font(Style))
		.ColorAndOpacity(InArgs._ColorAndOpacity)
		.AutoWrapText(InArgs._Wrap)
		.LineHeightPercentage(InArgs._Wrap ? FAshlarStyle::LineHeightPercentage(Style) : 1.f)
		.ApplyLineHeightToBottomLine(false));
}

FVector2D SAshlarTextBlock::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	const FVector2D Wrapped = SAshlarWrapTextBlock::ComputeDesiredSize(LayoutScaleMultiplier);
	if (!IsWrapping())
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
