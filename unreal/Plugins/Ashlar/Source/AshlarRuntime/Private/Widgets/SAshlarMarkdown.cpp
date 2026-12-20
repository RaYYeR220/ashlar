#include "Widgets/SAshlarMarkdown.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Text/SlateHyperlinkRun.h"
#include "Framework/Text/SlateWidgetRun.h"
#include "Framework/Text/TextDecorators.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/SlateStyle.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/SAshlarContent.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SRichTextBlock.h"

/**
 * SRichTextBlock whose AutoWrapText wraps at the width the layout gives it (see
 * SAshlarWrapTextBlock): told by SAshlarSurface's layout pass before it is measured, so a
 * paragraph that streams in is measured at its real width in the frame it first paints.
 */
class SAshlarRichTextBlock : public SRichTextBlock
{
public:
	void Construct(const SRichTextBlock::FArguments& InArgs)
	{
		bWrap = InArgs._AutoWrapText.Get(false);
		SRichTextBlock::FArguments Args = InArgs;
		if (bWrap)
		{
			Args._AutoWrapText = false;
			Args._WrapTextAt = 0.f;
		}
		SRichTextBlock::Construct(Args);
		if (bWrap)
		{
			AddMetadata(MakeShared<FAshlarLayoutWidth>([this](float Width) { return SetWrapWidth(Width); }));
		}
	}

	bool SetWrapWidth(float Width)
	{
		if (!bWrap || Width < 1.f || FMath::IsNearlyEqual(Width, WrapWidth, 0.25f))
		{
			return false;
		}
		WrapWidth = Width;
		SetWrapTextAt(Width);
		return true;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		// Painted in a box no layout pass told it about: wrap at the box now, as AutoWrapText
		// does (measuring again moves the layout's wrap width), and be measured at it next frame.
		SAshlarRichTextBlock* Self = const_cast<SAshlarRichTextBlock*>(this);
		if (Self->SetWrapWidth(static_cast<float>(AllottedGeometry.GetLocalSize().X)))
		{
			SRichTextBlock::ComputeDesiredSize(GetPrepassLayoutScaleMultiplier());
			Self->Invalidate(EInvalidateWidgetReason::Layout);
		}
		return SRichTextBlock::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	}

private:
	bool bWrap = false;
	float WrapWidth = 0.f;
};

namespace AshlarMarkdownWidget
{
	/** <code>...</> inline span: sunk pill with a hairline (markdown.scss). */
	static FSlateWidgetRun::FWidgetRunInfo MakeCodeSpan(const FTextRunInfo& RunInfo, const ISlateStyle* Style)
	{
		const FSlateFontInfo Font = FAshlarStyle::Font(EAshlarText::CodeSm);
		const TSharedRef<SWidget> Widget =
			SNew(SAshlarPanel)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Sunk))
			.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
			.Radius(AshlarTokens::RadiusXs)
			.Padding(FMargin(4.f, 1.f))
			[
				SNew(STextBlock)
				.Text(RunInfo.Content)
				.Font(Font)
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
			];

		// Sit the span's text on the surrounding baseline.
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		const FSlateFontInfo BodyFont = FAshlarStyle::Font(EAshlarText::Body);
		const int16 BodyBaseline = Measure->GetBaseline(BodyFont);
		const int16 Baseline = static_cast<int16>(BodyBaseline - 2);
		return FSlateWidgetRun::FWidgetRunInfo(Widget, Baseline);
	}
}

void SAshlarMarkdown::Construct(const FArguments& InArgs)
{
	OnLinkClicked = InArgs._OnLinkClicked;
	BodyStyle = InArgs._BodyStyle;

	ChildSlot
	[
		SAssignNew(Container, SVerticalBox)
	];

	SetMarkdown(InArgs._Markdown);
	FAshlarStyle::OnThemeChanged().AddSP(this, &SAshlarMarkdown::RefreshTheme);
}

float SAshlarMarkdown::GapBefore(const FAshlarMdBlock* Previous, const FAshlarMdBlock& Block)
{
	if (!Previous)
	{
		return 0.f;
	}
	// markdown.scss: list items 8 apart, headings followed by 8, paragraphs 18 apart.
	if (Previous->Type == EAshlarMdBlockType::ListItem && Block.Type == EAshlarMdBlockType::ListItem)
	{
		return AshlarTokens::SpaceS;
	}
	if (Previous->Type == EAshlarMdBlockType::Heading)
	{
		return AshlarTokens::SpaceS;
	}
	if (Block.Type == EAshlarMdBlockType::ListItem || Previous->Type == EAshlarMdBlockType::ListItem)
	{
		return AshlarTokens::SpaceM;
	}
	return AshlarTokens::SpaceL;
}

SAshlarMarkdown::FBlockWidget SAshlarMarkdown::MakeBlock(const FAshlarMdBlock& Block)
{
	++BlockWidgetsCreated;
	FBlockWidget Out;
	Out.Block = Block;

	auto MakeRich = [this](const FString& Inline, const FName& StyleName, EAshlarText LineStyle) -> TSharedRef<SRichTextBlock>
	{
		const bool bBody = StyleName == FName("Ashlar.Markdown.Body") && BodyStyle != EAshlarText::Body;
		if (bBody)
		{
			LineStyle = BodyStyle;
		}
		TSharedRef<SRichTextBlock> Rich = SNew(SAshlarRichTextBlock)
			.Text(FText::FromString(RunMarkup(Inline)))
			.TextStyle(&FAshlarStyle::Get().GetWidgetStyle<FTextBlockStyle>(StyleName))
			.DecoratorStyleSet(&FAshlarStyle::Get())
			.AutoWrapText(true)
			.LineHeightPercentage(FAshlarStyle::LineHeightPercentage(LineStyle))
			.ApplyLineHeightToBottomLine(false)
			+ SRichTextBlock::HyperlinkDecorator(TEXT("a"), FSlateHyperlinkRun::FOnClick::CreateSP(this, &SAshlarMarkdown::HandleLink))
			+ SRichTextBlock::WidgetDecorator(TEXT("code"), FWidgetDecorator::FCreateWidget::CreateStatic(&AshlarMarkdownWidget::MakeCodeSpan));
		if (bBody)
		{
			FTextBlockStyle Style = FAshlarStyle::Get().GetWidgetStyle<FTextBlockStyle>(StyleName);
			Style.SetFont(FAshlarStyle::Font(BodyStyle));
			Rich->SetTextStyle(Style);
		}
		return Rich;
	};

	switch (Block.Type)
	{
	case EAshlarMdBlockType::Heading:
	{
		// react-ui renders every heading level as heading-xs; the first level gets one step up.
		const TSharedRef<SRichTextBlock> Rich = MakeRich(Block.Text, "Ashlar.Markdown.Heading", EAshlarText::HeadingXs);
		if (Block.Level <= 1)
		{
			FTextBlockStyle Style = FAshlarStyle::Get().GetWidgetStyle<FTextBlockStyle>("Ashlar.Markdown.Heading");
			Style.SetFont(FAshlarStyle::Font(EAshlarText::HeadingSm));
			Rich->SetTextStyle(Style);
		}
		const TWeakPtr<SRichTextBlock> Weak = Rich;
		Out.Widget = Rich;
		Out.Update = [Weak, Self = this](const FAshlarMdBlock& Updated)
		{
			if (const TSharedPtr<SRichTextBlock> Pinned = Weak.Pin()) Pinned->SetText(FText::FromString(Self->RunMarkup(Updated.Text)));
		};
		break;
	}
	case EAshlarMdBlockType::ListItem:
	{
		const TSharedRef<SRichTextBlock> Rich = MakeRich(Block.Text, "Ashlar.Markdown.Body", EAshlarText::Body);
		const TSharedRef<STextBlock> Marker = SNew(STextBlock)
			.Text(FText::FromString(Block.bOrdered ? FString::Printf(TEXT("%d."), Block.Number) : FString(TEXT("\u2022"))))
			.Font(FAshlarStyle::Font(EAshlarText::Body))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary));
		Out.Widget =
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(Block.Level * 20.f + 4.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(Block.bOrdered ? 22.f : 16.f)
				[
					Marker
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				Rich
			];
		const TWeakPtr<SRichTextBlock> WeakRich = Rich;
		const TWeakPtr<STextBlock> WeakMarker = Marker;
		Out.Update = [WeakRich, WeakMarker, Self = this](const FAshlarMdBlock& Updated)
		{
			if (const TSharedPtr<SRichTextBlock> Pinned = WeakRich.Pin()) Pinned->SetText(FText::FromString(Self->RunMarkup(Updated.Text)));
			if (const TSharedPtr<STextBlock> Pinned = WeakMarker.Pin()) Pinned->SetText(FText::FromString(Updated.bOrdered ? FString::Printf(TEXT("%d."), Updated.Number) : FString(TEXT("\u2022"))));
		};
		break;
	}
	case EAshlarMdBlockType::Code:
	{
		const TSharedRef<SAshlarCodeBlock> Code = SNew(SAshlarCodeBlock).Code(Block.Text).Language(Block.Language);
		const TWeakPtr<SAshlarCodeBlock> Weak = Code;
		Out.Widget = Code;
		Out.Update = [Weak, Self = this](const FAshlarMdBlock& Updated)
		{
			if (const TSharedPtr<SAshlarCodeBlock> Pinned = Weak.Pin())
			{
				Pinned->SetCode(Updated.Text);
				Pinned->SetLanguage(Updated.Language);
			}
		};
		break;
	}
	case EAshlarMdBlockType::Quote:
	{
		const TSharedRef<SRichTextBlock> Rich = MakeRich(Block.Text, "Ashlar.Markdown.i", EAshlarText::Body);
		Out.Widget =
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SAshlarPanel)
				.Fill_Lambda([]() { return AshlarPaint::WithAlpha(FAshlarStyle::Color(&FAshlarPalette::TextNeutralPrimary), 0.7f); })
				.Radius(0.f)
				[
					SNew(SBox).WidthOverride(4.f)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.Padding(AshlarTokens::SpaceML, 0.f, 0.f, 0.f)
			[
				Rich
			];
		const TWeakPtr<SRichTextBlock> Weak = Rich;
		Out.Update = [Weak, Self = this](const FAshlarMdBlock& Updated)
		{
			if (const TSharedPtr<SRichTextBlock> Pinned = Weak.Pin()) Pinned->SetText(FText::FromString(Self->RunMarkup(Updated.Text)));
		};
		break;
	}
	case EAshlarMdBlockType::Rule:
		Out.Widget = SNew(SBox).Padding(0.f, AshlarTokens::SpaceS)[SNew(SAshlarSeparator)];
		Out.Update = [](const FAshlarMdBlock&) {};
		break;
	default:
	{
		const TSharedRef<SRichTextBlock> Rich = MakeRich(Block.Text, "Ashlar.Markdown.Body", EAshlarText::Body);
		const TWeakPtr<SRichTextBlock> Weak = Rich;
		Out.Widget = Rich;
		Out.Update = [Weak, Self = this](const FAshlarMdBlock& Updated)
		{
			if (const TSharedPtr<SRichTextBlock> Pinned = Weak.Pin()) Pinned->SetText(FText::FromString(Self->RunMarkup(Updated.Text)));
		};
		break;
	}
	}
	return Out;
}

void SAshlarMarkdown::SetMarkdown(const FString& InMarkdown)
{
	if (InMarkdown.Equals(Markdown, ESearchCase::CaseSensitive) && BlockWidgets.Num() == Blocks.Num() && (Blocks.Num() > 0 || InMarkdown.IsEmpty()))
	{
		return;
	}
	Markdown = InMarkdown;
	Blocks = AshlarMarkdown::Parse(Markdown);

	// Keep every leading block whose kind still matches; update text in place.
	int32 FirstChanged = 0;
	for (; FirstChanged < Blocks.Num() && FirstChanged < BlockWidgets.Num(); ++FirstChanged)
	{
		FBlockWidget& Existing = BlockWidgets[FirstChanged];
		const FAshlarMdBlock& Next = Blocks[FirstChanged];
		const bool bSameKind = Existing.Block.Type == Next.Type && Existing.Block.Level == Next.Level && Existing.Block.bOrdered == Next.bOrdered;
		if (!bSameKind)
		{
			break;
		}
		if (!(Existing.Block == Next))
		{
			Existing.Update(Next);
			Existing.Block = Next;
		}
	}
	Rebuild(FirstChanged);
}

FString SAshlarMarkdown::RunMarkup(const FString& Inline) const
{
	FString Markup = AshlarMarkdown::ToRichText(Inline);
	// Bold and italic runs at the paragraph's size (small and large body text).
	const TCHAR* Suffix = BodyStyle == EAshlarText::BodySm || BodyStyle == EAshlarText::BodySmHeavy ? TEXT(".Sm")
		: (BodyStyle == EAshlarText::BodyLg || BodyStyle == EAshlarText::BodyLgHeavy ? TEXT(".Lg") : nullptr);
	if (Suffix)
	{
		Markup.ReplaceInline(TEXT("<Ashlar.Markdown.b>"), *FString::Printf(TEXT("<Ashlar.Markdown.b%s>"), Suffix), ESearchCase::CaseSensitive);
		Markup.ReplaceInline(TEXT("<Ashlar.Markdown.i>"), *FString::Printf(TEXT("<Ashlar.Markdown.i%s>"), Suffix), ESearchCase::CaseSensitive);
	}
	return Markup;
}

void SAshlarMarkdown::SetBodyStyle(EAshlarText InStyle)
{
	if (BodyStyle == InStyle)
	{
		return;
	}
	BodyStyle = InStyle;
	BlockWidgets.Reset();
	Container->ClearChildren();
	Rebuild(0);
}

void SAshlarMarkdown::Rebuild(int32 FirstChanged)
{
	// Drop widgets from the first structural change on, then append the rest.
	while (BlockWidgets.Num() > FirstChanged)
	{
		Container->RemoveSlot(BlockWidgets.Last().Widget.ToSharedRef());
		BlockWidgets.Pop();
	}
	for (int32 Index = FirstChanged; Index < Blocks.Num(); ++Index)
	{
		FBlockWidget Entry = MakeBlock(Blocks[Index]);
		const FAshlarMdBlock* Previous = Index > 0 ? &Blocks[Index - 1] : nullptr;
		Container->AddSlot()
		.AutoHeight()
		.Padding(0.f, GapBefore(Previous, Blocks[Index]), 0.f, 0.f)
		[
			Entry.Widget.ToSharedRef()
		];
		BlockWidgets.Add(MoveTemp(Entry));
	}
}

void SAshlarMarkdown::HandleLink(const TMap<FString, FString>& LinkData)
{
	if (const FString* Url = LinkData.Find(TEXT("href")))
	{
		OnLinkClicked.ExecuteIfBound(*Url);
	}
}

void SAshlarMarkdown::RefreshTheme()
{
	// Rich text caches resolved styles; rebuilding is cheap and keeps the code path simple.
	BlockWidgets.Reset();
	Container->ClearChildren();
	Rebuild(0);
}
