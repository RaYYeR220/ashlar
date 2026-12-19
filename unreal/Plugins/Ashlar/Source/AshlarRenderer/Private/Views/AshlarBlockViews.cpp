// Inline building blocks (react-ui 0.20): Text, BoldText, Icon, IconButton, IconText, ImageText,
// ImageTextLarge, InlineHeader, MetricIndicatorInline, MetricIndicatorWithStrikethrough and
// EntityList. Most live inside card items; where react-ui resizes them for a slot (text in a
// composite card's body, a snippet's right-hand side), the view reads its placement.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Markdown/AshlarMarkdown.h"
#include "Theme/AshlarIconFont.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarImage.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#include <ashlar/js.h>

namespace
{
	TSharedRef<STextBlock> MakeText(EAshlarText Style, FAshlarColorToken Color, bool bWrap = true)
	{
		return Ashlar::Text(FText::GetEmpty(), Style, Color, bWrap);
	}

	void SetText(const TSharedPtr<STextBlock>& Block, const FString& Text)
	{
		const FString Plain = AshlarMarkdown::ToPlainText(Text);
		if (!Block->GetText().ToString().Equals(Plain, ESearchCase::CaseSensitive))
		{
			Block->SetText(FText::FromString(Plain));
		}
		Block->SetVisibility(Plain.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}

	void SetStyle(const TSharedPtr<STextBlock>& Block, EAshlarText Style)
	{
		Block->SetFont(FAshlarStyle::Font(Style));
		Block->SetLineHeightPercentage(FAshlarStyle::LineHeightPercentage(Style));
	}

	// -----------------------------------------------------------------------------------------
	// Text and BoldText (react-ui TextBlock)

	class FAshlarTextBlockView : public FAshlarView
	{
	public:
		explicit FAshlarTextBlockView(bool bInBold) : bBold(bInBold) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			Primary = MakeText(EAshlarText::Body, &FAshlarPalette::TextNeutralPrimary);
			Secondary = MakeText(EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary);
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Primary.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight()[Secondary.ToSharedRef()];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			// size: xs | sm (default) | md | lg; react-ui forces xs inside composite bodies and snippet values.
			int32 Size = Props().Enum("size", { "xs", "sm", "md", "lg" }, 1);
			const FAshlarPlacement Placement = Context.PlacementOf(Node.Key());
			if (Placement.Is(TEXT("CompositeCardItem"), TEXT("body")) || Placement.Is(TEXT("SnippetCardItem"), TEXT("rhs")))
			{
				Size = 0;
			}
			const FString Subtext = Props().String("subtext");
			static constexpr EAshlarText Plain[] = { EAshlarText::BodySm, EAshlarText::Body, EAshlarText::Body, EAshlarText::BodyLg };
			static constexpr EAshlarText Heavy[] = { EAshlarText::BodySmHeavy, EAshlarText::BodyHeavy, EAshlarText::BodyHeavy, EAshlarText::BodyLgHeavy };
			static constexpr EAshlarText Sub[] = { EAshlarText::BodySm, EAshlarText::BodySm, EAshlarText::Body, EAshlarText::Body };
			SetStyle(Primary, bBold ? Heavy[Size] : Plain[Size]);
			SetStyle(Secondary, Sub[Size]);
			SetText(Primary, Props().String("value"));
			SetText(Secondary, Subtext);

			// subtextVariant "metric": a leading + is good news, a leading - bad news.
			FAshlarColorToken Color = &FAshlarPalette::TextNeutralSecondary;
			if (Props().Enum("subtextVariant", { "text", "number", "metric" }, 0) == 2)
			{
				const FString Trimmed = Subtext.TrimStart();
				Color = Trimmed.StartsWith(TEXT("+")) ? &FAshlarPalette::TextSuccessPrimary
					: (Trimmed.StartsWith(TEXT("-")) ? &FAshlarPalette::TextDangerPrimary : Color);
			}
			Secondary->SetColorAndOpacity(FAshlarStyle::ColorAttr(Color));

			const bool bRight = Placement.Is(TEXT("SnippetCardItem"), TEXT("rhs"));
			Primary->SetJustification(bRight ? ETextJustify::Right : ETextJustify::Left);
			Secondary->SetJustification(bRight ? ETextJustify::Right : ETextJustify::Left);
		}

	private:
		bool bBold = false;
		TSharedPtr<STextBlock> Primary;
		TSharedPtr<STextBlock> Secondary;
	};

	// -----------------------------------------------------------------------------------------
	// Icon: a Lucide glyph by name (with react-ui's fallbacks), drawn in the foreground color.

	class FAshlarIconView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Glyph, STextBlock)
				.Font(AshlarIconFont::Font(14.f))
				.ColorAndOpacity(FSlateColor::UseForeground());
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FString Name = Props().String("name");
			Glyph->SetText(FText::FromString(AshlarIconFont::Glyph(AshlarIconFont::Resolve(Name, Props().String("category")))));
			Glyph->SetVisibility(Name.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		}

	private:
		TSharedPtr<STextBlock> Glyph;
	};

	// -----------------------------------------------------------------------------------------
	// IconButton: an icon-only button, square or circle; `name` is its label and tooltip.

	class FAshlarIconButtonView : public FAshlarView
	{
	public:
		void Click()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime() || Context->IsStreaming())
			{
				return;
			}
			const FAshlarNode Latest = LatestNode();
			const ashlar::Value* Action = Latest.Props().Get("action");
			Context->TriggerAction(AshlarViewUtil::Utf8(Latest.Props().String("name")), Context->FormNameOf(Latest.Key()),
				Action ? *Action : ashlar::Value());
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			const FAshlarChildSlot* Icon = AshlarViewUtil::SlotOf(Children, TEXT("icon"));
			// react-ui iconButton.scss: a 14px icon in the extra-small button, 16px otherwise.
			const float IconSize = Button->GetSize() == EAshlarButtonSize::ExtraSmall ? 14.f : 16.f;
			Button->SetCustomIcon(Icon ? AshlarViewUtil::SizedIcon(Icon->Widget.ToSharedRef(), IconSize, FSlateColor::UseForeground()) : TSharedPtr<SWidget>());
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext&) override
		{
			Button->SetEnabled(!bIsStreaming);
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SBox)
				.HAlign(HAlign_Left)
				[
					SAssignNew(Button, SAshlarButton)
					.IconOnly(true)
					.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarIconButtonView::Click))
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			static constexpr EAshlarButtonVariant Variants[] = { EAshlarButtonVariant::Primary, EAshlarButtonVariant::Secondary, EAshlarButtonVariant::Tertiary };
			static constexpr EAshlarButtonSize Sizes[] = { EAshlarButtonSize::ExtraSmall, EAshlarButtonSize::Small, EAshlarButtonSize::Medium, EAshlarButtonSize::Large };
			Button->SetText(Props().Text("name"));
			Button->SetToolTipText(Props().Text("name"));
			Button->SetVariant(Variants[Props().Enum("variant", { "primary", "secondary", "tertiary" }, 1)]);
			Button->SetSize(Sizes[Props().Enum("size", { "extra-small", "small", "medium", "large" }, 2)]);
			Button->SetCircle(Props().Enum("shape", { "square", "circle" }, 0) == 1);
			Button->SetEnabled(!Context.IsStreaming());
		}

	private:
		TSharedPtr<SAshlarButton> Button;
	};

	// -----------------------------------------------------------------------------------------
	// IconText and ImageText: a badge (icon or picture) beside or above a title and subtitle.

	FAshlarToneColors IconBadgeColors(int32 Variant)
	{
		const FAshlarPalette& P = FAshlarStyle::Palette();
		switch (Variant)
		{
		case 1: return AshlarWidgetStyles::ToneColors(P, EAshlarTone::Info);
		case 2: return AshlarWidgetStyles::ToneColors(P, EAshlarTone::Success);
		case 3: return AshlarWidgetStyles::ToneColors(P, EAshlarTone::Warning);
		case 4: return AshlarWidgetStyles::ToneColors(P, EAshlarTone::Danger);
		case 5: return { FAshlarStyle::ToLinear(P.InvertedBackground), FAshlarStyle::ToLinear(P.Background), FAshlarStyle::ToLinear(P.Background) };
		default: return { FAshlarStyle::ToLinear(P.Highlight), FAshlarStyle::ToLinear(P.TextNeutralPrimary), FAshlarStyle::ToLinear(P.TextNeutralPrimary) };
		}
	}

	class FAshlarMediaTextView : public FAshlarView
	{
	public:
		enum class EKind : uint8 { Icon, Image, ImageLarge };
		explicit FAshlarMediaTextView(EKind InKind) : Kind(InKind) {}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			if (Kind != EKind::Icon)
			{
				return;
			}
			const FAshlarChildSlot* Icon = AshlarViewUtil::SlotOf(Children, TEXT("icon"));
			Badge->SetContent(Icon ? AshlarViewUtil::SizedIcon(Icon->Widget.ToSharedRef(), 16.f,
				TAttribute<FSlateColor>::CreateLambda([this]() { return FSlateColor(IconBadgeColors(BadgeVariant).Text); })) : SNullWidget::NullWidget);
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			Title = MakeText(EAshlarText::BodySmHeavy, &FAshlarPalette::TextNeutralPrimary);
			Subtitle = MakeText(EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary);
			TSharedRef<SWidget> Media = SNullWidget::NullWidget;
			if (Kind == EKind::Icon)
			{
				Media = SNew(SAshlarPanel)
					.Fill_Lambda([this]() { return IconBadgeColors(BadgeVariant).Background; })
					.Radius(AshlarTokens::RadiusM)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(36.f).HeightOverride(36.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SAssignNew(Badge, SBox)
						]
					];
			}
			else
			{
				SAssignNew(Image, SAshlarImage)
					.AspectRatio(Kind == EKind::ImageLarge ? 3.f : 1.f)
					.DesiredWidth(Kind == EKind::ImageLarge ? 540.f : 40.f)
					.Radius(AshlarTokens::RadiusM);
				Media = SAssignNew(MediaBox, SBox)[Image.ToSharedRef()];
			}
			TSharedRef<SVerticalBox> Texts = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Title.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight()[Subtitle.ToSharedRef()];
			SAssignNew(Root, SBox);
			MediaWidget = Media;
			TextWidget = Texts;
			return Root.ToSharedRef();
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const bool bVertical = Kind == EKind::ImageLarge || Props().Enum("layout", { "horizontal", "vertical" }, 0) == 1;
			const bool bBold = Props().Bool("bold", false) && Kind != EKind::ImageLarge;
			if (Kind == EKind::Icon)
			{
				BadgeVariant = Props().Enum("iconVariant", { "neutral", "info", "success", "warning", "danger", "inverted", "filled", "soft" }, 0);
				BadgeVariant = BadgeVariant > 5 ? 0 : BadgeVariant;
			}
			else
			{
				Image->SetUrl(AshlarViewUtil::StableUrl(Props()));
				Image->SetToolTipText(Props().Text("alt", Props().String("title")));
				const float Side = Kind == EKind::Image ? static_cast<float>(Props().Number("imageSize", 40.0)) : 0.f;
				if (Kind == EKind::Image)
				{
					MediaBox->SetWidthOverride(Side);
					MediaBox->SetHeightOverride(Side);
				}
				else
				{
					MediaBox->SetHeightOverride(180.f);
				}
			}
			// Horizontal: title body-sm heavy over body-sm; vertical: body (heavy when bold) over body-sm.
			SetStyle(Title, bVertical ? (bBold || Kind == EKind::ImageLarge ? EAshlarText::BodyHeavy : EAshlarText::Body) : EAshlarText::BodySmHeavy);
			SetText(Title, Props().String("title"));
			SetText(Subtitle, Props().String("subtitle"));

			if (bVertical != bLaidVertical || !bLaidOut)
			{
				bLaidOut = true;
				bLaidVertical = bVertical;
				if (bVertical)
				{
					Root->SetContent(SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(Kind == EKind::ImageLarge ? HAlign_Fill : HAlign_Left)[MediaWidget.ToSharedRef()]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::SpaceM, 0.f, 0.f)[TextWidget.ToSharedRef()]);
				}
				else
				{
					Root->SetContent(SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(Kind == EKind::Icon ? VAlign_Top : VAlign_Center)
							.Padding(0.f, Kind == EKind::Icon ? 2.f : 0.f, AshlarTokens::SpaceM, 0.f)[MediaWidget.ToSharedRef()]
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[TextWidget.ToSharedRef()]);
				}
			}
		}

	private:
		EKind Kind;
		int32 BadgeVariant = 0;
		bool bLaidOut = false;
		bool bLaidVertical = false;
		TSharedPtr<SBox> Root;
		TSharedPtr<SBox> Badge;
		TSharedPtr<SBox> MediaBox;
		TSharedPtr<SAshlarImage> Image;
		TSharedPtr<SWidget> MediaWidget;
		TSharedPtr<SWidget> TextWidget;
		TSharedPtr<STextBlock> Title;
		TSharedPtr<STextBlock> Subtitle;
	};

	// -----------------------------------------------------------------------------------------
	// InlineHeader

	class FAshlarInlineHeaderView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			Heading = MakeText(EAshlarText::BodyHeavy, &FAshlarPalette::TextNeutralPrimary);
			Description = MakeText(EAshlarText::Body, &FAshlarPalette::TextNeutralSecondary);
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Heading.ToSharedRef()]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)[Description.ToSharedRef()];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			SetText(Heading, Props().String("heading"));
			SetText(Description, Props().String("description"));
		}

	private:
		TSharedPtr<STextBlock> Heading;
		TSharedPtr<STextBlock> Description;
	};

	// -----------------------------------------------------------------------------------------
	// Metric indicators: value, optional struck-through previous value, trend "+12%" / "-3.5%".

	class FAshlarMetricView : public FAshlarView
	{
	public:
		explicit FAshlarMetricView(bool bInStrikethrough) : bStrikethrough(bInStrikethrough) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			Value = MakeText(EAshlarText::BodyHeavy, &FAshlarPalette::TextNeutralPrimary, false);
			Previous = MakeText(EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, false);
			Trend = MakeText(EAshlarText::BodySm, &FAshlarPalette::TextSuccessPrimary, false);
			Subtext = MakeText(EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, !bStrikethrough);
			// The previous value, struck through with a 1 px rule in its own color.
			const TSharedRef<SWidget> Struck = SNew(SOverlay)
				+ SOverlay::Slot()[Previous.ToSharedRef()]
				+ SOverlay::Slot()
				.VAlign(VAlign_Center)
				.Padding(0.f, 1.f, 0.f, 0.f)
				[
					SNew(SBox)
					.HeightOverride(1.f)
					.Visibility_Lambda([this]() { return Previous->GetVisibility(); })
					[
						SNew(SAshlarPanel).Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::TextNeutralSecondary)).Radius(0.f)
					]
				];

			TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Value.ToSharedRef()]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(bStrikethrough ? 6.f : 0.f, 0.f, 0.f, 1.f)[Struck]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(bStrikethrough ? 6.f : 4.f, 0.f, 0.f, 1.f)[Trend.ToSharedRef()];
			if (!bStrikethrough)
			{
				Row->AddSlot().FillWidth(1.f).VAlign(VAlign_Bottom).Padding(4.f, 0.f, 0.f, 1.f)[Subtext.ToSharedRef()];
				return Row;
			}
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Row]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)[Subtext.ToSharedRef()];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			SetText(Value, Props().String("value"));
			SetText(Previous, bStrikethrough ? Props().String("previousValue") : FString());
			SetText(Subtext, Props().String("subtext"));
			const ashlar::Value* TrendValue = Props().Get("trend");
			const FAshlarProps TrendProps = TrendValue ? FAshlarProps::Of(*TrendValue) : FAshlarProps();
			const TOptional<double> Amount = TrendProps.OptionalNumber("value");
			if (TrendProps.IsValid() && Amount.IsSet())
			{
				const bool bUp = TrendProps.Enum("direction", { "up", "down" }, 0) == 0;
				SetText(Trend, FString::Printf(TEXT("%s%s%%"), bUp ? TEXT("+") : TEXT("-"),
					*AshlarLang::ToFString(ashlar::js::numberToString(Amount.GetValue()))));
				Trend->SetColorAndOpacity(FAshlarStyle::ColorAttr(bUp ? &FAshlarPalette::TextSuccessPrimary : &FAshlarPalette::TextDangerPrimary));
			}
			else
			{
				SetText(Trend, FString());
			}
		}

	private:
		bool bStrikethrough = false;
		TSharedPtr<STextBlock> Value;
		TSharedPtr<STextBlock> Previous;
		TSharedPtr<STextBlock> Trend;
		TSharedPtr<STextBlock> Subtext;
	};

	// -----------------------------------------------------------------------------------------
	// EntityList: label/value rows with an optional header and footer.

	class FAshlarEntityListView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(List, SVerticalBox);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			// size small (and no header or footer) inside a composite card, as react-ui renders it.
			const bool bComposite = Context.PlacementOf(Node.Key()).Is(TEXT("CompositeCardItem"));
			const bool bSmall = bComposite || Props().Enum("size", { "default", "small" }, 0) == 1;
			TArray<TPair<FAshlarProps, int32>> Rows; // 0 header, 1 row, 2 footer
			const ashlar::Value* Header = bSmall ? nullptr : Props().Get("header");
			const ashlar::Value* Footer = bSmall ? nullptr : Props().Get("footer");
			if (Header && Header->isObject())
			{
				Rows.Add({ FAshlarProps::Of(*Header), 0 });
			}
			for (const FAshlarProps& Row : Props().Items("rows"))
			{
				Rows.Add({ Row, 1 });
			}
			if (Footer && Footer->isObject())
			{
				Rows.Add({ FAshlarProps::Of(*Footer), 2 });
			}

			List->ClearChildren();
			for (int32 Index = 0; Index < Rows.Num(); ++Index)
			{
				const FAshlarProps& Row = Rows[Index].Key;
				const int32 Role = Rows[Index].Value;
				const EAshlarText LeftStyle = bSmall ? EAshlarText::BodySm : EAshlarText::Body;
				const EAshlarText RightStyle = Role == 2 ? EAshlarText::BodyLgHeavy : (bSmall ? EAshlarText::BodySmHeavy : EAshlarText::BodyHeavy);
				const FAshlarColorToken Color = Role == 0 ? &FAshlarPalette::TextNeutralSecondary : &FAshlarPalette::TextNeutralPrimary;
				const TSharedRef<STextBlock> Right = Ashlar::Text(Row.Text("right"), Role == 0 ? LeftStyle : RightStyle, Color, true);
				Right->SetJustification(ETextJustify::Right);
				List->AddSlot()
				.AutoHeight()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.f, AshlarTokens::SpaceM)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, AshlarTokens::SpaceM, 0.f)
						[
							Ashlar::Text(Row.Text("left"), LeftStyle, Color, true)
						]
						+ SHorizontalBox::Slot().FillWidth(1.f)
						[
							Right
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SAshlarSeparator).Visibility(Index + 1 < Rows.Num() ? EVisibility::Visible : EVisibility::Collapsed)
					]
				];
			}
		}

	private:
		TSharedPtr<SVerticalBox> List;
	};
}

namespace AshlarViews
{
	void RegisterBlockViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("Text"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarTextBlockView>(false)); });
		Registry.Register(TEXT("BoldText"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarTextBlockView>(true)); });
		Registry.Register<FAshlarIconView>(TEXT("Icon"));
		Registry.Register<FAshlarIconButtonView>(TEXT("IconButton"));
		Registry.Register(TEXT("IconText"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarMediaTextView>(FAshlarMediaTextView::EKind::Icon)); });
		Registry.Register(TEXT("ImageText"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarMediaTextView>(FAshlarMediaTextView::EKind::Image)); });
		Registry.Register(TEXT("ImageTextLarge"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarMediaTextView>(FAshlarMediaTextView::EKind::ImageLarge)); });
		Registry.Register<FAshlarInlineHeaderView>(TEXT("InlineHeader"));
		Registry.Register(TEXT("MetricIndicatorInline"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarMetricView>(false)); });
		Registry.Register(TEXT("MetricIndicatorWithStrikethrough"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarMetricView>(true)); });
		Registry.Register<FAshlarEntityListView>(TEXT("EntityList"));
	}
}
