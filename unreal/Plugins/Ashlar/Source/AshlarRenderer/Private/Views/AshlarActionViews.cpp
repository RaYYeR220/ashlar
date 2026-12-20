// Button, ListBlock (ListItem) and FollowUpBlock (FollowUpItem): everything that sends an action.
// Actions wait while the answer streams (language.md section 4, rule 6), so buttons are
// disabled until the stream ends.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Views/SAshlarPressable.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarImage.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"

#include <ashlar/runtime.h>

namespace
{
	/**
	 * Whether a primary button in a form validates before running its action (react-ui Button):
	 * a plan validates when it sends something (a message, a custom action, a mutation); a
	 * legacy action object or no action always validates.
	 */
	bool ValidatesBeforeAction(const ashlar::Value& Action)
	{
		const ashlar::ActionPlan* Plan = Action.asActionPtr();
		if (!Plan)
		{
			return true;
		}
		for (const ashlar::ActionStep& Step : Plan->steps)
		{
			if (Step.kind == ashlar::StepKind::ToAssistant || Step.kind == ashlar::StepKind::Custom
				|| (Step.kind == ashlar::StepKind::Run && Step.refType == ashlar::RefType::Mutation))
			{
				return true;
			}
		}
		return false;
	}

	class FAshlarButtonView : public FAshlarView
	{
	public:
		/** Runs what a click runs (tests and keyboard activation use it too). */
		void Click()
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->HasRuntime() || Context->IsStreaming())
			{
				return;
			}
			const FAshlarNode Latest = LatestNode();
			const FAshlarProps& P = Latest.Props();
			const ashlar::Value* ActionProp = P.Get("action");
			const ashlar::Value Action = ActionProp ? *ActionProp : ashlar::Value();
			const std::optional<std::string> Form = Context->FormNameOf(Latest.Key());
			const bool bPrimary = P.Enum("variant", { "primary", "secondary", "tertiary", "ghost" }, 0) == 0;
			if (Form && bPrimary && ValidatesBeforeAction(Action) && !Context->Validation().ValidateForm(*Form))
			{
				return;
			}
			Context->TriggerAction(AshlarViewUtil::Utf8(P.String("label")), Form, Action);
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SBox)
				.HAlign(HAlign_Left)
				[
					SAssignNew(Button, SAshlarButton)
					.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarButtonView::Click))
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			static constexpr EAshlarButtonVariant Variants[] = {
				EAshlarButtonVariant::Primary, EAshlarButtonVariant::Secondary, EAshlarButtonVariant::Tertiary, EAshlarButtonVariant::Tertiary };
			static constexpr EAshlarButtonSize Sizes[] = {
				EAshlarButtonSize::ExtraSmall, EAshlarButtonSize::Small, EAshlarButtonSize::Medium, EAshlarButtonSize::Large };
			Button->SetText(Props().Text("label"));
			Button->SetVariant(Variants[Props().Enum("variant", { "primary", "secondary", "tertiary", "ghost" }, 0)]);
			Button->SetDestructive(Props().Enum("type", { "normal", "destructive" }, 0) == 1);
			// A composite card's footer button is small (react-ui resizes it there).
			const bool bFooter = Node.Key().find("/footer.button") != std::string::npos;
			Button->SetSize(bFooter ? EAshlarButtonSize::Small : Sizes[Props().Enum("size", { "extra-small", "small", "medium", "large" }, 2)]);
			Button->SetEnabled(!Context.IsStreaming());
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext&) override
		{
			Button->SetEnabled(!bIsStreaming);
		}

	private:
		TSharedPtr<SAshlarButton> Button;
	};

	// -----------------------------------------------------------------------------------------
	// ListBlock

	class FAshlarListBlockView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(List, SVerticalBox);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const TArray<FAshlarProps> Items = Props().Items("items");
			const bool bImages = Props().Enum("variant", { "number", "image" }, 0) == 1;
			// size small (also inside a composite card's body, as react-ui renders it there).
			const bool bSmall = Props().Enum("size", { "default", "small" }, 0) == 1 || Context.PlacementOf(Node.Key()).Is(TEXT("CompositeCardItem"));
			if (bImages != bImageVariant || bSmall != bSmallSize)
			{
				bImageVariant = bImages;
				bSmallSize = bSmall;
				Rows.Reset();
				List->ClearChildren();
			}
			while (Rows.Num() > Items.Num())
			{
				List->RemoveSlot(Rows.Last().Row.ToSharedRef());
				Rows.Pop();
			}
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (!Rows.IsValidIndex(Index))
				{
					AddRow(Index);
				}
				FillRow(Rows[Index], Items[Index], Index, Context);
			}
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext&) override
		{
			for (FRow& Row : Rows)
			{
				Row.Row->SetEnabled(!bIsStreaming);
			}
		}

	private:
		struct FRow
		{
			TSharedPtr<SAshlarPressable> Row;
			TSharedPtr<STextBlock> Number;
			TSharedPtr<SAshlarImage> Image;
			TSharedPtr<STextBlock> Title;
			TSharedPtr<STextBlock> Subtitle;
			TSharedPtr<STextBlock> ActionLabel;
			TSharedPtr<SAshlarIcon> Chevron;
		};

		void AddRow(int32 Index)
		{
			FRow& Row = Rows.AddDefaulted_GetRef();
			TSharedRef<SWidget> Indicator = bImageVariant
				? StaticCastSharedRef<SWidget>(SAssignNew(Row.Image, SAshlarImage).AspectRatio(1.f).DesiredWidth(40.f).Radius(AshlarTokens::RadiusS))
				: StaticCastSharedRef<SWidget>(SNew(SAshlarPanel)
					.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Sunk))
					.Radius(AshlarTokens::RadiusFull)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(24.f).HeightOverride(24.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SAssignNew(Row.Number, STextBlock)
							.Font(FAshlarStyle::Font(EAshlarText::LabelSmHeavy))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
						]
					]);

			List->AddSlot()
			.AutoHeight()
			[
				SAssignNew(Row.Row, SAshlarPressable)
				.Padding(FMargin(AshlarTokens::SpaceS, bSmallSize ? AshlarTokens::SpaceXs : AshlarTokens::SpaceS))
				.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarListBlockView::Click, Index))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, AshlarTokens::SpaceM, 0.f)
					[
						SNew(SBox).WidthOverride(bImageVariant ? 40.f : 24.f)[Indicator]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Row.Title, SAshlarWrapTextBlock)
							.Font(FAshlarStyle::Font(bSmallSize ? EAshlarText::BodySmHeavy : EAshlarText::BodyHeavy))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
						[
							SAssignNew(Row.Subtitle, SAshlarWrapTextBlock)
							.Font(FAshlarStyle::Font(EAshlarText::BodySm))
							.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
							.AutoWrapText(true)
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
					[
						SAssignNew(Row.ActionLabel, STextBlock)
						.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
						.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(AshlarTokens::Space2xs, 0.f, 0.f, 0.f)
					[
						SAssignNew(Row.Chevron, SAshlarIcon)
						.Icon(EAshlarIcon::ChevronRight)
						.Size(16.f)
						.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					]
				]
			];
		}

		void FillRow(FRow& Row, const FAshlarProps& Item, int32 Index, FAshlarViewContext& Context)
		{
			const bool bAction = Item.Has("action");
			if (Row.Number.IsValid())
			{
				Row.Number->SetText(FText::AsNumber(Index + 1));
			}
			if (Row.Image.IsValid())
			{
				const ashlar::Value* Image = Item.Get("image");
				Row.Image->SetUrl(Image && !Item.IsPartial() ? FAshlarProps::Of(*Image).String("src") : FString());
			}
			Row.Title->SetText(Item.Text("title"));
			const FText Subtitle = Item.Text("subtitle");
			Row.Subtitle->SetText(Subtitle);
			Row.Subtitle->SetVisibility(Subtitle.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
			const FText ActionLabel = Item.Text("actionLabel");
			Row.ActionLabel->SetText(ActionLabel);
			Row.ActionLabel->SetVisibility(bAction && !ActionLabel.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed);
			Row.Chevron->SetVisibility(bAction ? EVisibility::Visible : EVisibility::Collapsed);
			Row.Row->SetClickable(bAction);
			Row.Row->SetEnabled(!Context.IsStreaming());
		}

		/** A list item is clickable only with an action: triggerAction(title, no form, action). */
		void Click(int32 Index)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			const FAshlarNode Latest = LatestNode();
			const TArray<FAshlarProps> Items = Latest.Props().Items("items");
			if (!Context.IsValid() || !Items.IsValidIndex(Index))
			{
				return;
			}
			const ashlar::Value* Action = Items[Index].Get("action");
			if (Action && !Action->isNullish())
			{
				Context->TriggerAction(AshlarViewUtil::Utf8(Items[Index].String("title")), std::nullopt, *Action);
			}
		}

		TSharedPtr<SVerticalBox> List;
		TArray<FRow> Rows;
		bool bImageVariant = false;
		bool bSmallSize = false;
	};

	// -----------------------------------------------------------------------------------------
	// FollowUpBlock

	class FAshlarFollowUpBlockView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceXs)
				[
					Ashlar::Text(NSLOCTEXT("Ashlar", "RelatedQueries", "Related Queries"), EAshlarText::LabelSmHeavy, &FAshlarPalette::TextNeutralSecondary)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(List, SVerticalBox)
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const TArray<FAshlarProps> Items = Props().Items("items");
			while (Rows.Num() > Items.Num())
			{
				List->RemoveSlot(Rows.Last().Row.ToSharedRef());
				Rows.Pop();
			}
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (!Rows.IsValidIndex(Index))
				{
					FRow& Row = Rows.AddDefaulted_GetRef();
					List->AddSlot()
					.AutoHeight()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[SNew(SAshlarSeparator)]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(Row.Row, SAshlarPressable)
							.Padding(FMargin(AshlarTokens::SpaceXs, AshlarTokens::SpaceS))
							.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarFollowUpBlockView::Click, Index))
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.FillWidth(1.f)
								.VAlign(VAlign_Center)
								[
									SAssignNew(Row.Text, SAshlarWrapTextBlock)
									.Font(FAshlarStyle::Font(EAshlarText::Body))
									.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
									.AutoWrapText(true)
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(SAshlarIcon)
									.Icon(EAshlarIcon::Plus)
									.Size(16.f)
									.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
								]
							]
						]
					];
				}
				Rows[Index].Text->SetText(Items[Index].Text("text"));
				Rows[Index].Row->SetEnabled(!Context.IsStreaming());
			}
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext&) override
		{
			for (FRow& Row : Rows)
			{
				Row.Row->SetEnabled(!bIsStreaming);
			}
		}

	private:
		struct FRow
		{
			TSharedPtr<SAshlarPressable> Row;
			TSharedPtr<STextBlock> Text;
		};

		/** A follow-up sends its text as the user's next message (continue_conversation). */
		void Click(int32 Index)
		{
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			const TArray<FAshlarProps> Items = LatestNode().Props().Items("items");
			if (Context.IsValid() && Items.IsValidIndex(Index))
			{
				Context->TriggerAction(AshlarViewUtil::Utf8(Items[Index].String("text")), std::nullopt, ashlar::Value());
			}
		}

		TSharedPtr<SVerticalBox> List;
		TArray<FRow> Rows;
	};
}

namespace AshlarViews
{
	void RegisterActionViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarButtonView>(TEXT("Button"));
		Registry.Register<FAshlarListBlockView>(TEXT("ListBlock"));
		Registry.RegisterData(TEXT("ListItem"));
		Registry.Register<FAshlarFollowUpBlockView>(TEXT("FollowUpBlock"));
		Registry.RegisterData(TEXT("FollowUpItem"));
	}
}
