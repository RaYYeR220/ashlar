#include "Theme/AshlarStyleSets.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateTypes.h"
#include "Theme/AshlarWidgetStyles.h"

// Every value below follows the react-ui SCSS it comes from (components/<Name>/<name>.scss).
// Colors are token references only; px values are the tokens' or the SCSS literals.

namespace AshlarStyleSets
{
	static FLinearColor L(const FColor& C) { return FAshlarStyle::ToLinear(C); }

	static FSlateRoundedBoxBrush* RoundedFill(const FColor& Fill, float Radius)
	{
		return new FSlateRoundedBoxBrush(L(Fill), Radius);
	}

	static FSlateRoundedBoxBrush* RoundedBordered(const FColor& Fill, float Radius, const FColor& Border, float Width = 1.f)
	{
		return new FSlateRoundedBoxBrush(L(Fill), Radius, L(Border), Width);
	}

	void RegisterBrushes(FSlateStyleSet& Set, const FAshlarPalette& P)
	{
		using namespace AshlarTokens;

		Set.Set("Ashlar.None", new FSlateNoResource());
		Set.Set("Ashlar.Surface.Background", new FSlateColorBrush(L(P.Background)));
		Set.Set("Ashlar.Surface.Foreground", new FSlateColorBrush(L(P.Foreground)));
		Set.Set("Ashlar.Separator", new FSlateColorBrush(L(P.BorderDefault)));

		// Card (card.scss): "sunk" = bg sunk + border-default, radius-3xl. Gallery panels use
		// the foreground surface with the same hairline.
		Set.Set("Ashlar.Card", RoundedBordered(P.Foreground, Radius3xl, P.BorderDefault));
		Set.Set("Ashlar.Card.Sunk", RoundedBordered(P.Sunk, Radius3xl, P.BorderDefault));
		Set.Set("Ashlar.Card.Clear", RoundedFill(FColor::Transparent, Radius3xl));

		// TextContent sunk (textContent.scss): bg sunk, radius-m, border-default.
		Set.Set("Ashlar.TextContent.Sunk", RoundedBordered(P.Sunk, RadiusM, P.BorderDefault));

		// Menus and popovers (_menu.scss, datePicker.scss): foreground, radius-2xl.
		Set.Set("Ashlar.Popover", RoundedBordered(P.PopoverBackground, Radius2xl, P.BorderInteractive));
		Set.Set("Ashlar.Menu", RoundedBordered(P.PopoverBackground, Radius2xl, P.BorderDefault));

		// Chart tooltip: foreground, border-default, radius-l.
		Set.Set("Ashlar.Tooltip", RoundedBordered(P.Foreground, RadiusL, P.BorderDefault));

		// Modal (modal.scss): foreground panel, border-default, 12px radius; overlay token.
		Set.Set("Ashlar.Modal.Panel", RoundedBordered(P.Foreground, RadiusXl, P.BorderDefault));
		Set.Set("Ashlar.Modal.Overlay", new FSlateColorBrush(L(P.Overlay)));

		// Inline code (markdown): sunk bg, 1px border-default, 4px radius.
		Set.Set("Ashlar.InlineCode", RoundedBordered(P.Sunk, RadiusXs, P.BorderDefault));

		// One rounded box per radius token, for containers built outside the primitives:
		//   Ashlar.Box.<Radius>         foreground + border-default hairline
		//   Ashlar.Box.Sunk.<Radius>    sunk + border-default hairline
		//   Ashlar.Box.Fill.<Radius>    foreground, no border
		struct FRadius { const TCHAR* Name; float Value; };
		static const FRadius Radii[] = {
			{ TEXT("3xs"), Radius3xs }, { TEXT("2xs"), Radius2xs }, { TEXT("Xs"), RadiusXs }, { TEXT("S"), RadiusS },
			{ TEXT("M"), RadiusM }, { TEXT("L"), RadiusL }, { TEXT("Xl"), RadiusXl }, { TEXT("2xl"), Radius2xl },
			{ TEXT("3xl"), Radius3xl }, { TEXT("4xl"), Radius4xl }, { TEXT("5xl"), Radius5xl }, { TEXT("Full"), RadiusFull },
		};
		for (const FRadius& Radius : Radii)
		{
			Set.Set(FName(*FString::Printf(TEXT("Ashlar.Box.%s"), Radius.Name)), RoundedBordered(P.Foreground, Radius.Value, P.BorderDefault));
			Set.Set(FName(*FString::Printf(TEXT("Ashlar.Box.Sunk.%s"), Radius.Name)), RoundedBordered(P.Sunk, Radius.Value, P.BorderDefault));
			Set.Set(FName(*FString::Printf(TEXT("Ashlar.Box.Fill.%s"), Radius.Name)), RoundedFill(P.Foreground, Radius.Value));
		}
	}

	static void RegisterButtonStyles(FSlateStyleSet& Set, const FAshlarPalette& P)
	{
		for (int32 V = 0; V < 3; ++V)
		{
			for (int32 D = 0; D < 2; ++D)
			{
				for (int32 S = 0; S < 4; ++S)
				{
					const EAshlarButtonVariant Variant = static_cast<EAshlarButtonVariant>(V);
					const bool bDestructive = D == 1;
					const EAshlarButtonSize Size = static_cast<EAshlarButtonSize>(S);
					const FAshlarButtonMetrics Metrics = AshlarWidgetStyles::ButtonMetrics(Size);

					auto Brush = [&](EAshlarControlState State)
					{
						const FAshlarButtonColors C = AshlarWidgetStyles::ButtonColors(P, Variant, bDestructive, State);
						return FSlateRoundedBoxBrush(C.Background, Metrics.Radius, C.Border, 1.f);
					};
					auto Text = [&](EAshlarControlState State)
					{
						return FSlateColor(AshlarWidgetStyles::ButtonColors(P, Variant, bDestructive, State).Text);
					};

					const FButtonStyle Style = FButtonStyle()
						.SetNormal(Brush(EAshlarControlState::Normal))
						.SetHovered(Brush(EAshlarControlState::Hovered))
						.SetPressed(Brush(EAshlarControlState::Pressed))
						.SetDisabled(Brush(EAshlarControlState::Disabled))
						.SetNormalForeground(Text(EAshlarControlState::Normal))
						.SetHoveredForeground(Text(EAshlarControlState::Hovered))
						.SetPressedForeground(Text(EAshlarControlState::Pressed))
						.SetDisabledForeground(Text(EAshlarControlState::Disabled))
						.SetNormalPadding(Metrics.Padding)
						.SetPressedPadding(Metrics.Padding);
					Set.Set(AshlarWidgetStyles::ButtonStyleName(Variant, bDestructive, Size), Style);
				}
			}
		}
	}

	void RegisterWidgetStyles(FSlateStyleSet& Set, const FAshlarPalette& P)
	{
		using namespace AshlarTokens;

		RegisterButtonStyles(Set, P);

		// Text input content (input.scss): body default, primary text.
		const FEditableTextStyle Editable = FEditableTextStyle()
			.SetFont(FAshlarStyle::Font(EAshlarText::Body))
			.SetColorAndOpacity(L(P.TextNeutralPrimary))
			.SetBackgroundImageSelected(FSlateRoundedBoxBrush(L(P.InteractiveAccentDisabled), RadiusXs))
			.SetBackgroundImageComposing(FSlateRoundedBoxBrush(FLinearColor::Transparent, 0.f, L(P.TextNeutralSecondary), 1.f))
			.SetCaretImage(FSlateColorBrush(L(P.TextNeutralPrimary)));
		Set.Set("Ashlar.EditableText", Editable);

		FEditableTextStyle EditableSmall = Editable;
		EditableSmall.SetFont(FAshlarStyle::Font(EAshlarText::BodySm));
		Set.Set("Ashlar.EditableText.Small", EditableSmall);

		const FTextBlockStyle MultiLine = FTextBlockStyle()
			.SetFont(FAshlarStyle::Font(EAshlarText::Body))
			.SetColorAndOpacity(L(P.TextNeutralPrimary))
			.SetSelectedBackgroundColor(L(P.InteractiveAccentDisabled))
			.SetHighlightColor(L(P.TextNeutralPrimary));
		Set.Set("Ashlar.MultiLineText", MultiLine);

		// Thin overlay scroll bar.
		const FSlateRoundedBoxBrush Thumb(L(P.ElevatedStrong), RadiusFull);
		const FSlateRoundedBoxBrush ThumbHot(L(P.ElevatedIntense), RadiusFull);
		const FScrollBarStyle ScrollBar = FScrollBarStyle()
			.SetVerticalBackgroundImage(FSlateNoResource())
			.SetHorizontalBackgroundImage(FSlateNoResource())
			.SetVerticalTopSlotImage(FSlateNoResource())
			.SetVerticalBottomSlotImage(FSlateNoResource())
			.SetHorizontalTopSlotImage(FSlateNoResource())
			.SetHorizontalBottomSlotImage(FSlateNoResource())
			.SetNormalThumbImage(Thumb)
			.SetDraggedThumbImage(ThumbHot)
			.SetHoveredThumbImage(ThumbHot)
			.SetThickness(6.f);
		Set.Set("Ashlar.ScrollBar", ScrollBar);

		// Markdown runs (markdown.scss). Rich text resolves these by name: <b>, <i>, <a>.
		const FTextBlockStyle Body = FTextBlockStyle()
			.SetFont(FAshlarStyle::Font(EAshlarText::Body))
			.SetColorAndOpacity(L(P.TextNeutralPrimary))
			.SetSelectedBackgroundColor(L(P.InteractiveAccentDisabled));
		Set.Set("Ashlar.Markdown.Body", Body);

		FTextBlockStyle Bold = Body;
		Bold.SetFont(FAshlarStyle::Font(EAshlarText::BodyHeavy));
		Set.Set("Ashlar.Markdown.b", Bold);

		FTextBlockStyle Italic = Body;
		FSlateFontInfo ItalicFont = FAshlarStyle::Font(EAshlarText::Body);
		ItalicFont.TypefaceFontName = TEXT("Italic");
		Italic.SetFont(ItalicFont);
		Set.Set("Ashlar.Markdown.i", Italic);

		// The same runs at the other body sizes (TextContent small and large): Ashlar.Markdown.b.Lg, ...
		for (const TPair<const TCHAR*, EAshlarText>& Size : { TPair<const TCHAR*, EAshlarText>(TEXT("Sm"), EAshlarText::BodySm), TPair<const TCHAR*, EAshlarText>(TEXT("Lg"), EAshlarText::BodyLg) })
		{
			FTextBlockStyle SizedBold = Body;
			SizedBold.SetFont(FAshlarStyle::Font(Size.Value == EAshlarText::BodySm ? EAshlarText::BodySmHeavy : EAshlarText::BodyLgHeavy));
			Set.Set(FName(*FString::Printf(TEXT("Ashlar.Markdown.b.%s"), Size.Key)), SizedBold);
			FTextBlockStyle SizedItalic = Body;
			FSlateFontInfo SizedItalicFont = FAshlarStyle::Font(Size.Value);
			SizedItalicFont.TypefaceFontName = TEXT("Italic");
			SizedItalic.SetFont(SizedItalicFont);
			Set.Set(FName(*FString::Printf(TEXT("Ashlar.Markdown.i.%s"), Size.Key)), SizedItalic);
		}

		// Links: text-info-primary, no underline at rest.
		FTextBlockStyle Link = Body;
		Link.SetColorAndOpacity(L(P.TextInfoPrimary));
		Set.Set("Ashlar.Markdown.a", Link);
		const FHyperlinkStyle Hyperlink = FHyperlinkStyle()
			.SetUnderlineStyle(FButtonStyle()
				.SetNormal(FSlateNoResource())
				.SetHovered(FSlateColorBrush(L(P.TextInfoPrimary)))
				.SetPressed(FSlateColorBrush(L(P.TextInfoPrimary))))
			.SetTextStyle(Link)
			.SetPadding(FMargin(0.f));
		Set.Set("Ashlar.Markdown.Hyperlink", Hyperlink);

		FTextBlockStyle Heading = Body;
		Heading.SetFont(FAshlarStyle::Font(EAshlarText::HeadingXs));
		Set.Set("Ashlar.Markdown.Heading", Heading);
	}
}
