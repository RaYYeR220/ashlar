// The card blocks of react-ui 0.20: SnippetCardBlock, OverviewCardBlock, ContextCardBlock,
// CompositeCardBlock and VisualCardBlock. Items are data; the widgets of their element props
// (lhs, rhs, top, bottom, header, body, tag, a Tag title) arrive through SetChildren with a
// two-step path (`items[i]` then the prop). A CompositeCardItem's footer is an object, which
// the render tree does not index, so its price and button are embedded views.
//
// Layout follows react-ui's CardBlockLayout (SAshlarCardGrid): rows of up to two (snippet,
// composite) or three (overview, context, visual) equal-height cards that drop to two columns
// and then one as the block gets narrower, or a horizontal carousel. With an action, every card is a
// button that sends the action with the card's details as context ("Selected item: {...}").

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Views/SAshlarPressable.h"
#include "Theme/AshlarIconFont.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SAshlarCardGrid.h"
#include "Widgets/SAshlarImage.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

#include <ashlar/json.h>
#include <ashlar/runtime.h>

namespace
{
	enum class EBlockKind : uint8 { Snippet, Overview, Context, Composite, Visual };

	/** react-ui withItemContext: ToAssistant steps carry the card's details as context. */
	ashlar::Value WithItemContext(const ashlar::Value* Action, const ashlar::Object& ItemContext)
	{
		const std::string Context = "Selected item: " + ashlar::json::write(ashlar::Value(ItemContext));
		if (const ashlar::ActionPlan* Plan = Action ? Action->asActionPtr() : nullptr)
		{
			ashlar::ActionPlan Copy = *Plan;
			for (ashlar::ActionStep& Step : Copy.steps)
			{
				if (Step.kind != ashlar::StepKind::ToAssistant)
				{
					continue;
				}
				if (Step.context.isNullish())
				{
					Step.context = ashlar::Value(Context);
				}
				else
				{
					const std::string* Existing = Step.context.asStringPtr();
					Step.context = ashlar::Value((Existing ? *Existing : ashlar::json::write(Step.context)) + "\n" + Context);
				}
			}
			return ashlar::Value(MoveTemp(Copy));
		}
		ashlar::Object Legacy;
		ashlar::Object Params;
		if (const ashlar::Object* Object = Action ? Action->asObjectPtr() : nullptr)
		{
			if (const ashlar::Value* Type = Object->find("type"))
			{
				Legacy.set("type", *Type);
			}
			if (const ashlar::Object* Existing = Object->find("params") ? Object->find("params")->asObjectPtr() : nullptr)
			{
				for (const auto& [Key, Value] : *Existing)
				{
					Params.set(Key, Value);
				}
			}
			for (const char* Hoisted : { "url", "context" })
			{
				if (const ashlar::Value* Value = Object->find(Hoisted))
				{
					Params.set(Hoisted, *Value);
				}
			}
		}
		if (!Legacy.contains("type"))
		{
			Legacy.set("type", ashlar::Value("continue_conversation"));
		}
		for (const auto& [Key, Value] : ItemContext)
		{
			Params.set(Key, Value);
		}
		Legacy.set("params", ashlar::Value(MoveTemp(Params)));
		return ashlar::Value(MoveTemp(Legacy));
	}

	void SetIfString(ashlar::Object& Out, const char* Key, const FString& Value)
	{
		if (!Value.IsEmpty())
		{
			Out.set(Key, ashlar::Value(AshlarLang::ToUtf8(Value)));
		}
	}

	FString FirstText(const FAshlarProps& Props, std::initializer_list<std::string_view> Names)
	{
		for (const std::string_view Name : Names)
		{
			const ashlar::Value* Value = Props.Get(Name);
			if (Value && Value->isString() && !Value->asString().empty())
			{
				return AshlarLang::ToFString(Value->asString());
			}
		}
		return FString();
	}

	FAshlarProps ElementProps(const FAshlarProps& Item, std::string_view Prop)
	{
		const ashlar::Element* Element = Item.Element(Prop);
		return FAshlarProps(Element);
	}

	TSharedRef<SWidget> Chevron(float Size, FAshlarColorToken Color)
	{
		return Ashlar::Glyph(TEXT("chevron-right"), Size, FAshlarStyle::ColorAttr(Color));
	}

	// -----------------------------------------------------------------------------------------

	class FAshlarCardBlockView : public FAshlarView
	{
	public:
		explicit FAshlarCardBlockView(EBlockKind InKind) : Kind(InKind) {}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext& Context) override
		{
			Slots = TArray<FAshlarChildSlot>(Children);
			Refresh(Context);
		}

		virtual void OnStreamingChanged(bool, FAshlarViewContext& Context) override
		{
			Refresh(Context);
		}

		virtual void OnRemoved(FAshlarViewContext& Context) override
		{
			for (FCard& Card : Cards)
			{
				Context.Embed(Card.Price, nullptr, std::string());
				Context.Embed(Card.Button, nullptr, std::string());
			}
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Root, SBox);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			Refresh(Context);
		}

	private:
		struct FCard
		{
			TSharedPtr<SAshlarPressable> Pressable;
			TSharedPtr<SBox> Content;
			FAshlarEmbeddedView Price;
			FAshlarEmbeddedView Button;
		};

		int32 MaxPerRow() const { return Kind == EBlockKind::Snippet || Kind == EBlockKind::Composite ? 2 : 3; }

		/** react-ui carousel item widths (15, 20 or 17.5rem), one step narrower in a block of 30rem or less. */
		float CarouselWidth() const
		{
			const bool bNarrow = Root.IsValid() && Root->GetCachedGeometry().GetLocalSize().X > 0.f
				&& Root->GetCachedGeometry().GetLocalSize().X <= AshlarCardGrid::OneColumnWidth;
			if (Kind == EBlockKind::Overview)
			{
				return bNarrow ? 200.f : 240.f;
			}
			if (Kind == EBlockKind::Composite || Kind == EBlockKind::Visual)
			{
				return bNarrow ? 280.f : 320.f;
			}
			return bNarrow ? 240.f : 280.f;
		}

		/** The widgets of item `Index`'s element props, by prop name (lists in order). */
		TMultiMap<FString, TSharedRef<SWidget>> ItemWidgets(int32 Index) const
		{
			TMultiMap<FString, TSharedRef<SWidget>> Out;
			for (const FAshlarChildSlot& Slot : Slots)
			{
				const FAshlarSlotStep* Item = Slot.StepAt(0);
				const FAshlarSlotStep* Prop = Slot.StepAt(1);
				if (Item && Prop && Item->Prop == TEXT("items") && Item->Index() == Index && Slot.Widget.IsValid())
				{
					Out.Add(Prop->Prop, Slot.Widget.ToSharedRef());
				}
			}
			return Out;
		}

		static TSharedPtr<SWidget> One(const TMultiMap<FString, TSharedRef<SWidget>>& Widgets, const TCHAR* Prop)
		{
			const TSharedRef<SWidget>* Found = Widgets.Find(Prop);
			return Found ? TSharedPtr<SWidget>(*Found) : TSharedPtr<SWidget>();
		}

		void Refresh(FAshlarViewContext& Context)
		{
			const TArray<FAshlarProps> Items = Props().Items("items");
			const bool bClickable = Props().Has("action") && !Context.IsStreaming();
			const bool bCarousel = Kind != EBlockKind::Snippet && Props().Enum("layout", { "grid", "carousel" }, 0) == 1;
			const ashlar::Value* GapValue = Props().Get("gap");
			const float Gap = GapValue ? static_cast<float>(AshlarValue::ToNumber(GapValue).Get(AshlarTokens::SpaceM)) : AshlarTokens::SpaceM;

			while (Cards.Num() < Items.Num())
			{
				const int32 Index = Cards.Num();
				FCard& Card = Cards.AddDefaulted_GetRef();
				SAssignNew(Card.Pressable, SAshlarPressable)
				.Radius(Kind == EBlockKind::Context ? AshlarTokens::RadiusXl : (Kind == EBlockKind::Snippet || Kind == EBlockKind::Overview ? AshlarTokens::Radius2xl : AshlarTokens::Radius3xl))
				.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarCardBlockView::Click, Index))
				[
					SAssignNew(Card.Content, SBox)
				];
			}
			while (Cards.Num() > Items.Num())
			{
				Context.Embed(Cards.Last().Price, nullptr, std::string());
				Context.Embed(Cards.Last().Button, nullptr, std::string());
				Cards.Pop();
			}

			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				Cards[Index].Content->SetContent(BuildCard(Items[Index], Index, bClickable, Context));
				Cards[Index].Pressable->SetClickable(bClickable);
			}

			// Grid rows (react-ui row configuration) or one scrolling row.
			if (bCarousel)
			{
				TSharedRef<SScrollBox> Scroll = SNew(SScrollBox).Orientation(Orient_Horizontal).ScrollBarVisibility(EVisibility::Collapsed);
				for (int32 Index = 0; Index < Cards.Num(); ++Index)
				{
					Scroll->AddSlot().Padding(Index == 0 ? 0.f : Gap, 4.f, 0.f, 4.f)
					[
						SNew(SBox).WidthOverride_Lambda([this]() { return FOptionalSize(CarouselWidth()); })[Cards[Index].Pressable.ToSharedRef()]
					];
				}
				Grid.Reset();
				Root->SetContent(Scroll);
				return;
			}
			if (!Grid.IsValid())
			{
				SAssignNew(Grid, SAshlarCardGrid);
				Root->SetContent(Grid.ToSharedRef());
			}
			Grid->SetMaxPerRow(MaxPerRow());
			Grid->SetGap(Gap);
			TArray<TSharedRef<SWidget>> GridItems;
			for (const FCard& Card : Cards)
			{
				GridItems.Add(Card.Pressable.ToSharedRef());
			}
			Grid->SetItems(GridItems);
		}

		/** A cover image that fills the card without making it taller (it asks for no size). */
		static TSharedRef<SWidget> Background(const FString& Url, float Radius, const FText& Alt)
		{
			return SNew(SBox)
				.WidthOverride(0.f)
				.HeightOverride(0.f)
				[
					SNew(SAshlarImage).Url(Url).AspectRatio(1.f).DesiredWidth(1.f).Radius(Radius).AltText(Alt)
				];
		}

		/** The card surface: fill and border per kind and clickability (react-ui card scss). */
		TSharedRef<SWidget> Surface(const TSharedRef<SWidget>& Content, bool bClickable, const FMargin& Padding, float Radius)
		{
			return SNew(SAshlarPanel)
				.Fill(FAshlarStyle::LinearColorAttr(bClickable ? &FAshlarPalette::Foreground : &FAshlarPalette::SunkLight))
				.Border(FAshlarStyle::LinearColorAttr(bClickable ? &FAshlarPalette::BorderInteractive : &FAshlarPalette::BorderDefault))
				.Shadow(bClickable ? EAshlarShadow::Small : EAshlarShadow::None)
				.Radius(Radius)
				.Padding(Padding)
				[
					Content
				];
		}

		TSharedRef<SWidget> BuildCard(const FAshlarProps& Item, int32 Index, bool bClickable, FAshlarViewContext& Context)
		{
			const TMultiMap<FString, TSharedRef<SWidget>> Widgets = ItemWidgets(Index);
			auto Slot = [&Widgets](const TCHAR* Prop) -> TSharedRef<SWidget>
			{
				const TSharedPtr<SWidget> Widget = One(Widgets, Prop);
				return Widget.IsValid() ? Widget.ToSharedRef() : SNullWidget::NullWidget;
			};

			switch (Kind)
			{
			case EBlockKind::Snippet:
			{
				const TSharedPtr<SWidget> Rhs = One(Widgets, TEXT("rhs"));
				return Surface(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Slot(TEXT("lhs"))]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(AshlarTokens::SpaceM, 0.f, 0.f, 0.f)
					[
						Rhs.IsValid() ? Rhs.ToSharedRef() : (bClickable ? Chevron(14.f, &FAshlarPalette::TextNeutralSecondary) : SNullWidget::NullWidget)
					], bClickable, FMargin(AshlarTokens::SpaceSM), AshlarTokens::Radius2xl);
			}
			case EBlockKind::Overview:
				return SNew(SBox).MinDesiredWidth(158.f)
				[
					Surface(SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(SBox).MinDesiredHeight(24.f)[Slot(TEXT("top"))]]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
							[
								bClickable ? Chevron(14.f, &FAshlarPalette::TextNeutralSecondary) : SNullWidget::NullWidget
							]
						]
						// justify-content: space-between: the metric sits at the bottom of a stretched card.
						+ SVerticalBox::Slot().FillHeight(1.f)[SNullWidget::NullWidget]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::SpaceL, 0.f, 0.f)[Slot(TEXT("bottom"))],
						bClickable, FMargin(AshlarTokens::SpaceSM), AshlarTokens::Radius2xl)
				];
			case EBlockKind::Context:
				return BuildContextCard(Item, Widgets, bClickable);
			case EBlockKind::Composite:
				return BuildCompositeCard(Item, Index, Widgets, bClickable, Context);
			case EBlockKind::Visual:
				return BuildVisualCard(Item, Widgets, bClickable);
			}
			return SNullWidget::NullWidget;
		}

		TSharedRef<SWidget> BuildContextCard(const FAshlarProps& Item, const TMultiMap<FString, TSharedRef<SWidget>>& Widgets, bool bClickable)
		{
			const FString Image = AshlarViewUtil::StableUrl(Item, "bgImageSrc");
			const bool bImage = !Item.String("bgImageSrc").IsEmpty();
			const bool bGray = Item.Enum("bgColor", { "gray" }, INDEX_NONE) == 0;
			const FAshlarColorToken TitleColor = &FAshlarPalette::TextNeutralSecondary;
			const TSharedPtr<SWidget> TagTitle = One(Widgets, TEXT("title"));
			const TSharedRef<SWidget> Title = TagTitle.IsValid() ? TagTitle.ToSharedRef()
				: StaticCastSharedRef<SWidget>(bImage ? SNew(SAshlarWrapTextBlock).Text(Item.Text("title")).Font(FAshlarStyle::Font(EAshlarText::BodySm))
					.ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.6f)).AutoWrapText(true)
					: Ashlar::Text(Item.Text("title"), EAshlarText::BodySm, TitleColor, true));
			const TSharedRef<STextBlock> Body = bImage
				? SNew(SAshlarWrapTextBlock).Text(Item.Text("body")).Font(FAshlarStyle::Font(EAshlarText::BodyHeavy)).ColorAndOpacity(FLinearColor::White).AutoWrapText(true)
				: Ashlar::Text(Item.Text("body"), EAshlarText::BodyHeavy, &FAshlarPalette::TextNeutralPrimary, true);

			const TSharedRef<SWidget> Content = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[SNew(SBox).MinDesiredHeight(24.f).VAlign(VAlign_Center).HAlign(HAlign_Left)[Title]]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						bClickable ? Ashlar::Glyph(TEXT("chevron-right"), 16.f, bImage ? FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.7f)) : FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary)) : SNullWidget::NullWidget
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)[SNullWidget::NullWidget]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::SpaceL, 0.f, 0.f)[Body];

			if (!bImage)
			{
				return SNew(SBox).MinDesiredWidth(196.f)
				[
					SNew(SAshlarPanel)
					.Fill(FAshlarStyle::LinearColorAttr(bClickable || bGray ? &FAshlarPalette::Highlight : &FAshlarPalette::HighlightSubtle))
					.Radius(AshlarTokens::RadiusXl)
					.Padding(AshlarTokens::SpaceM)
					[
						Content
					]
				];
			}
			return SNew(SBox).MinDesiredWidth(196.f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[Background(Image, AshlarTokens::RadiusXl, Item.Text("bgImageAlt"))]
				+ SOverlay::Slot()[SNew(SAshlarPanel).Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Overlay)).Radius(AshlarTokens::RadiusXl)]
				+ SOverlay::Slot().Padding(AshlarTokens::SpaceM)[Content]
			];
		}

		TSharedRef<SWidget> BuildCompositeCard(const FAshlarProps& Item, int32 Index, const TMultiMap<FString, TSharedRef<SWidget>>& Widgets,
			bool bClickable, FAshlarViewContext& Context)
		{
			TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
			if (const TSharedPtr<SWidget> Header = One(Widgets, TEXT("header")))
			{
				Column->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceM)[Header.ToSharedRef()];
			}
			TArray<TSharedRef<SWidget>> Body;
			Widgets.MultiFind(TEXT("body"), Body, true);
			for (const TSharedRef<SWidget>& Widget : Body)
			{
				Column->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceM)[Widget];
			}

			// The footer is an object; its price and button are embedded views. It sits at the
			// bottom of a stretched card (margin-top: auto).
			Column->AddSlot().FillHeight(1.f)[SNullWidget::NullWidget];
			FCard& Card = Cards[Index];
			const ashlar::Value* Footer = Item.Get("footer");
			const FAshlarProps FooterProps = Footer ? FAshlarProps::Of(*Footer) : FAshlarProps();
			const std::string Base = Node.Key() + "/items[" + std::to_string(Index) + "]/footer";
			const TSharedPtr<SWidget> Price = Context.Embed(Card.Price, FooterProps.Get("price"), Base + ".price");
			const TSharedPtr<SWidget> Button = Context.Embed(Card.Button, FooterProps.Get("button"), Base + ".button");
			if (Price.IsValid())
			{
				Column->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceS)[Price.ToSharedRef()];
			}
			if (Button.IsValid())
			{
				Column->AddSlot().AutoHeight()[Button.ToSharedRef()];
			}
			return SNew(SBox).MinDesiredWidth(240.f)
			[
				Surface(Column, bClickable, FMargin(AshlarTokens::SpaceM), AshlarTokens::Radius3xl)
			];
		}

		TSharedRef<SWidget> BuildVisualCard(const FAshlarProps& Item, const TMultiMap<FString, TSharedRef<SWidget>>& Widgets, bool bClickable)
		{
			const FString Image = AshlarViewUtil::StableUrl(Item, "bgImageSrc");
			const TSharedPtr<SWidget> Tag = One(Widgets, TEXT("tag"));
			return SNew(SBox)
				.MinDesiredHeight(280.f)
				[
					SNew(SOverlay)
					+ SOverlay::Slot()
					[
						SNew(SAshlarPanel)
						.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::HighlightSubtle))
						.Border(FAshlarStyle::LinearColorAttr(bClickable ? &FAshlarPalette::BorderInteractive : &FAshlarPalette::BorderDefault))
						.Radius(AshlarTokens::Radius3xl)
					]
					+ SOverlay::Slot()
					[
						Image.IsEmpty() ? SNullWidget::NullWidget : Background(Image, AshlarTokens::Radius3xl, Item.Text("bgImageAlt"))
					]
					+ SOverlay::Slot()
					[
						// react-ui's gradient: darker toward the bottom panel.
						SNew(SAshlarPanel).Fill(FLinearColor(0.f, 0.f, 0.f, Image.IsEmpty() ? 0.f : 0.25f)).Radius(AshlarTokens::Radius3xl)
					]
					+ SOverlay::Slot()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(AshlarTokens::SpaceM)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Left).VAlign(VAlign_Center)
							[
								SNew(SBox).MinDesiredHeight(24.f)[Tag.IsValid() ? Tag.ToSharedRef() : SNullWidget::NullWidget]
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								bClickable
									? StaticCastSharedRef<SWidget>(SNew(SAshlarPanel).Fill(FLinearColor(0.f, 0.f, 0.f, 0.4f)).Radius(AshlarTokens::RadiusS).Padding(4.f)
										[
											Ashlar::Glyph(TEXT("chevron-right"), 16.f, FSlateColor(FLinearColor::White))
										])
									: SNullWidget::NullWidget
							]
						]
						+ SVerticalBox::Slot().FillHeight(1.f)[SNullWidget::NullWidget]
						+ SVerticalBox::Slot().AutoHeight().Padding(AshlarTokens::SpaceM, 0.f, AshlarTokens::SpaceM, AshlarTokens::SpaceM)
						[
							SNew(SAshlarPanel)
							.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Foreground))
							.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
							.Radius(AshlarTokens::RadiusL)
							.Padding(FMargin(AshlarTokens::SpaceSM, AshlarTokens::SpaceS))
							[
								One(Widgets, TEXT("body")).IsValid() ? One(Widgets, TEXT("body")).ToSharedRef() : SNullWidget::NullWidget
							]
						]
					]
				];
		}

		/** The card's label and details for the action (react-ui cardActionUtils). */
		void Click(int32 Index)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			const FAshlarNode Latest = LatestNode();
			const TArray<FAshlarProps> Items = Latest.Props().Items("items");
			if (!Context.IsValid() || !Items.IsValidIndex(Index) || Context->IsStreaming())
			{
				return;
			}
			const FAshlarProps& Item = Items[Index];
			const FString Id = Item.String("id");
			ashlar::Object Details;
			Details.set("itemIndex", ashlar::Value(Index));
			SetIfString(Details, "itemId", Id);
			FString Label;
			switch (Kind)
			{
			case EBlockKind::Snippet:
			{
				const FAshlarProps Lhs = ElementProps(Item, "lhs");
				const FAshlarProps Rhs = ElementProps(Item, "rhs");
				Label = FirstText(Lhs, { "title" });
				SetIfString(Details, "itemTitle", Lhs.String("title"));
				SetIfString(Details, "itemSubtitle", Lhs.String("subtitle"));
				SetIfString(Details, "itemValue", Rhs.String("value"));
				Label = !Label.IsEmpty() ? Label : (!Id.IsEmpty() ? Id : FString::Printf(TEXT("Snippet card %d"), Index + 1));
				break;
			}
			case EBlockKind::Overview:
			{
				const FAshlarProps Top = ElementProps(Item, "top");
				Label = FirstText(Top, { "title", "value" });
				SetIfString(Details, "itemTitle", Label);
				SetIfString(Details, "itemSubtitle", FirstText(Top, { "subtitle", "subtext" }));
				SetIfString(Details, "itemMetricValue", ElementProps(Item, "bottom").String("value"));
				Label = !Label.IsEmpty() ? Label : (!Id.IsEmpty() ? Id : FString::Printf(TEXT("Overview card %d"), Index + 1));
				break;
			}
			case EBlockKind::Context:
			{
				const ashlar::Element* TagTitle = Item.Element("title");
				Label = TagTitle ? FAshlarProps(TagTitle).String("text") : Item.String("title");
				SetIfString(Details, "itemTitle", Label);
				SetIfString(Details, "itemBody", Item.String("body"));
				SetIfString(Details, "itemBgColor", Item.String("bgColor"));
				SetIfString(Details, "itemBgImageSrc", Item.String("bgImageSrc"));
				SetIfString(Details, "itemBgImageAlt", Item.String("bgImageAlt"));
				Label = !Label.IsEmpty() ? Label : (!Id.IsEmpty() ? Id : FString::Printf(TEXT("Context card %d"), Index + 1));
				break;
			}
			case EBlockKind::Composite:
			{
				const FAshlarProps Header = ElementProps(Item, "header");
				const FString Title = FirstText(Header, { "title", "value" });
				SetIfString(Details, "itemHeaderTitle", Title);
				SetIfString(Details, "itemHeaderSubtitle", FirstText(Header, { "subtitle", "subtext" }));
				SetIfString(Details, "itemHeaderAlt", Header.String("alt"));
				Details.set("itemBodyCount", ashlar::Value(static_cast<int>(Item.Array("body").size())));
				const ashlar::Value* Footer = Item.Get("footer");
				const FAshlarProps FooterProps = Footer ? FAshlarProps::Of(*Footer) : FAshlarProps();
				const ashlar::Value* Price = FooterProps.Get("price");
				const ashlar::Value* Button = FooterProps.Get("button");
				SetIfString(Details, "itemFooterPrice", Price ? FAshlarProps::Of(*Price).String("value") : FString());
				SetIfString(Details, "itemFooterButtonLabel", Button ? FAshlarProps::Of(*Button).String("label") : FString());
				Label = !Title.IsEmpty() ? Title : (!Header.String("alt").IsEmpty() ? Header.String("alt") : (!Id.IsEmpty() ? Id : FString::Printf(TEXT("Composite card %d"), Index + 1)));
				break;
			}
			case EBlockKind::Visual:
			{
				const FAshlarProps Body = ElementProps(Item, "body");
				const FAshlarProps Tag = ElementProps(Item, "tag");
				SetIfString(Details, "itemTag", Tag.String("text"));
				SetIfString(Details, "itemBody", Body.String("value"));
				SetIfString(Details, "itemBodySubtext", Body.String("subtext"));
				SetIfString(Details, "itemBgImageSrc", Item.String("bgImageSrc"));
				SetIfString(Details, "itemBgImageAlt", Item.String("bgImageAlt"));
				Label = !Body.String("value").IsEmpty() ? Body.String("value") : (!Tag.String("text").IsEmpty() ? Tag.String("text") : (!Id.IsEmpty() ? Id : FString::Printf(TEXT("Visual card %d"), Index + 1)));
				break;
			}
			}
			Context->TriggerAction(AshlarViewUtil::Utf8(Label), Context->FormNameOf(Latest.Key()), WithItemContext(Latest.Props().Get("action"), Details));
		}

		EBlockKind Kind;
		TSharedPtr<SBox> Root;
		TSharedPtr<SAshlarCardGrid> Grid;
		TArray<FCard> Cards;
		TArray<FAshlarChildSlot> Slots;
	};

	FAshlarViewFactory BlockFactory(EBlockKind Kind)
	{
		return [Kind] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarCardBlockView>(Kind)); };
	}
}

namespace AshlarViews
{
	void RegisterCardBlockViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("SnippetCardBlock"), BlockFactory(EBlockKind::Snippet));
		Registry.Register(TEXT("OverviewCardBlock"), BlockFactory(EBlockKind::Overview));
		Registry.Register(TEXT("ContextCardBlock"), BlockFactory(EBlockKind::Context));
		Registry.Register(TEXT("CompositeCardBlock"), BlockFactory(EBlockKind::Composite));
		Registry.Register(TEXT("VisualCardBlock"), BlockFactory(EBlockKind::Visual));
		Registry.RegisterData(TEXT("SnippetCardItem"));
		Registry.RegisterData(TEXT("OverviewCardItem"));
		Registry.RegisterData(TEXT("ContextCardItem"));
		Registry.RegisterData(TEXT("CompositeCardItem"));
		Registry.RegisterData(TEXT("VisualCardItem"));
	}
}
