// Card (chat and playground), CardHeader, Stack, Separator, Buttons.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "SAshlarNodeHost.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Views/SAshlarPressable.h"

namespace
{
	/**
	 * Stack and Card: a flex container. The chat library's Card has no layout props and gets the
	 * defaults (column, gap m, stretch); the playground's Card and Stack read all of them.
	 */
	class FAshlarFlexView : public FAshlarView
	{
	public:
		explicit FAshlarFlexView(bool bInSurface) : bSurface(bInSurface) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			SAssignNew(Flex, SAshlarFlex);
			if (!bSurface)
			{
				return Flex.ToSharedRef();
			}
			return SAssignNew(Panel, SAshlarPanel)
				.Fill_Lambda([this]() { return Colors(true); })
				.Border_Lambda([this]() { return Colors(false); })
				.Radius(AshlarTokens::Radius3xl)
				[
					Flex.ToSharedRef()
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FAshlarProps& P = Props();
			bRow = P.Enum("direction", { "column", "row" }, 0) == 1;
			const bool bWrap = P.Bool("wrap", false);
			EAshlarFlexJustify Justify = AshlarViewUtil::Justify(P, EAshlarFlexJustify::Start);
			if (bWrap && Justify == EAshlarFlexJustify::Between && !bSurface)
			{
				// Stack: a wrapping row spreads its lines from the start (react-ui coerces it).
				Justify = EAshlarFlexJustify::Start;
			}
			Flex->SetDirection(bRow ? EAshlarFlexDirection::Row : EAshlarFlexDirection::Column);
			Flex->SetGap(AshlarViewUtil::Gap(P, AshlarTokens::SpaceM));
			Flex->SetAlign(AshlarViewUtil::Align(P, EAshlarFlexAlign::Stretch));
			Flex->SetJustify(Justify);
			Flex->SetWrap(bWrap);

			if (bSurface)
			{
				Variant = AshlarViewUtil::Surface(P, "variant", EAshlarSurfaceVariant::Card);
				Panel->SetPadding(Variant == EAshlarSurfaceVariant::Clear ? FMargin(AshlarTokens::SpaceL, 0.f) : FMargin(AshlarTokens::SpaceL));
			}
			if (bSurface)
			{
				ApplySources();
			}
			SyncItems();
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			Slots = TArray<FAshlarChildSlot>(Children);
			SyncItems();
		}

	private:
		FLinearColor Colors(bool bFill) const
		{
			FLinearColor Fill, Border;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, Fill, Border);
			return bFill ? Fill : Border;
		}

		void SyncItems()
		{
			TArray<FAshlarFlexItem> Items = AshlarViewUtil::FlexItems(Slots, bRow);
			if (Sources.IsValid())
			{
				Items.Add({ Sources.ToSharedRef(), 0.f });
			}
			Flex->SetItems(Items);
		}

		/** The chat Card's `sources`: a "Sources" strip of cited pages after the children. */
		void ApplySources()
		{
			const TArray<FAshlarProps> Items = Props().Items("sources");
			if (Items.Num() == 0)
			{
				Sources.Reset();
				return;
			}
			TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				const FString Url = Items[Index].String("url");
				const TWeakPtr<FAshlarViewContext> Weak = WeakContext;
				Row->AddSlot().AutoWidth().Padding(Index == 0 ? 0.f : AshlarTokens::SpaceM, 0.f, 0.f, 0.f)
				[
					SNew(SBox).WidthOverride(180.f)
					[
						SNew(SAshlarPressable)
						.Radius(AshlarTokens::RadiusL)
						.Clickable(!Url.IsEmpty())
						.OnClicked(FSimpleDelegate::CreateLambda([Weak, Url]()
						{
							if (const TSharedPtr<FAshlarViewContext> Pinned = Weak.Pin())
							{
								Pinned->OpenUrl(Url);
							}
						}))
						[
							SNew(SAshlarPanel)
							.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
							.Radius(AshlarTokens::RadiusL)
							.Padding(AshlarTokens::SpaceS)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
									[
										SNew(SAshlarPanel).Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault)).Radius(AshlarTokens::RadiusS)
										.HAlign(HAlign_Center).VAlign(VAlign_Center)
										[
											SNew(SBox).WidthOverride(20.f).HeightOverride(20.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
											[
												Ashlar::Glyph(TEXT("globe"), 12.f, FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
											]
										]
									]
									+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
									[
										Ashlar::Text(Items[Index].Text("sourceName"), EAshlarText::LabelSm, &FAshlarPalette::TextNeutralPrimary)
									]
								]
								+ SVerticalBox::Slot().AutoHeight().Padding(0.f, AshlarTokens::Space2xs, 0.f, 0.f)
								[
									Ashlar::Text(Items[Index].Text("title"), EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, true)
								]
							]
						]
					]
				];
			}
			Sources = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceM)
				[
					Ashlar::Text(NSLOCTEXT("Ashlar", "Sources", "Sources"), EAshlarText::LabelHeavy, &FAshlarPalette::TextNeutralSecondary)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SScrollBox).Orientation(Orient_Horizontal).ScrollBarVisibility(EVisibility::Collapsed)
					+ SScrollBox::Slot()[Row]
				];
		}

		TSharedPtr<SWidget> Sources;
		bool bSurface = false;
		bool bRow = false;
		EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Card;
		TArray<FAshlarChildSlot> Slots;
		TSharedPtr<SAshlarFlex> Flex;
		TSharedPtr<SAshlarPanel> Panel;
	};

	class FAshlarCardHeaderView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(Title, SAshlarWrapTextBlock)
					.Font(FAshlarStyle::Font(EAshlarText::HeadingSm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, AshlarTokens::SpaceXs, 0.f, AshlarTokens::Space2xs)
				[
					SAssignNew(Subtitle, SAshlarWrapTextBlock)
					.Font(FAshlarStyle::Font(EAshlarText::BodySm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					.AutoWrapText(true)
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FText TitleText = Props().Text("title");
			const FText SubtitleText = Props().Text("subtitle");
			Title->SetText(TitleText);
			Title->SetVisibility(TitleText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
			Subtitle->SetText(SubtitleText);
			Subtitle->SetVisibility(SubtitleText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
		}

	private:
		TSharedPtr<STextBlock> Title;
		TSharedPtr<STextBlock> Subtitle;
	};

	class FAshlarSeparatorView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Separator, SAshlarSeparator);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Separator->SetOrientation(Props().Enum("orientation", { "horizontal", "vertical" }, 0) == 1 ? Orient_Vertical : Orient_Horizontal);
		}

	private:
		TSharedPtr<SAshlarSeparator> Separator;
	};

	/** Buttons: a row (default) or column of Button children, gap s. */
	class FAshlarButtonsView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Flex, SAshlarFlex).Gap(AshlarTokens::SpaceS).Wrap(true).Align(EAshlarFlexAlign::Center);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const bool bColumn = Props().Enum("direction", { "row", "column" }, 0) == 1;
			Flex->SetDirection(bColumn ? EAshlarFlexDirection::Column : EAshlarFlexDirection::Row);
			Flex->SetAlign(bColumn ? EAshlarFlexAlign::Start : EAshlarFlexAlign::Center);
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			TArray<FAshlarFlexItem> Items;
			for (const TSharedRef<SWidget>& Widget : AshlarViewUtil::WidgetsOf(Children))
			{
				Items.Add({ Widget, 0.f });
			}
			Flex->SetItems(Items);
		}

	private:
		TSharedPtr<SAshlarFlex> Flex;
	};

	/** A component the registry has no view for: shown, not dropped (spec section 10). */
	class FAshlarUnknownView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Box, SBox);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FString Type = Node.Type();
			if (Type != ShownType)
			{
				ShownType = Type;
				Box->SetContent(AshlarDiagnostics::MakeChip(FText::Format(NSLOCTEXT("Ashlar", "UnknownComponent", "Unknown component {0}"),
					FText::FromString(Type)), NSLOCTEXT("Ashlar", "UnknownComponentDetail", "no view is registered for it")));
			}
		}

	private:
		TSharedPtr<SBox> Box;
		FString ShownType;
	};
}

namespace AshlarViews
{
	void RegisterLayoutViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("Card"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarFlexView>(true)); });
		Registry.Register(TEXT("Stack"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarFlexView>(false)); });
		Registry.Register<FAshlarCardHeaderView>(TEXT("CardHeader"));
		Registry.Register<FAshlarSeparatorView>(TEXT("Separator"));
		Registry.Register<FAshlarButtonsView>(TEXT("Buttons"));
	}

	TSharedRef<IAshlarComponentView> MakeUnknownView()
	{
		return MakeShared<FAshlarUnknownView>();
	}
}
