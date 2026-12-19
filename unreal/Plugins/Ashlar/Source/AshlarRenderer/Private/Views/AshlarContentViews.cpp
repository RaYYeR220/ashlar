// TextContent, MarkDownRenderer, Label, Callout, TextCallout, CodeBlock, Tag, TagBlock, Steps.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Markdown/AshlarMarkdown.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarContent.h"
#include "Widgets/SAshlarLayout.h"
#include "Widgets/SAshlarMarkdown.h"
#include "Widgets/SAshlarPanel.h"

namespace
{
	FOnAshlarLinkClicked LinkHandler(TWeakPtr<FAshlarViewContext> WeakContext)
	{
		return FOnAshlarLinkClicked::CreateLambda([WeakContext](const FString& Url)
		{
			if (const TSharedPtr<FAshlarViewContext> Context = WeakContext.Pin())
			{
				Context->OpenUrl(Url);
			}
		});
	}

	/** TextContent: markdown in one of five body sizes. */
	class FAshlarTextContentView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Markdown, SAshlarMarkdown).OnLinkClicked(LinkHandler(WeakContext));
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			static constexpr EAshlarText Styles[] = {
				EAshlarText::BodySm, EAshlarText::Body, EAshlarText::BodyLg, EAshlarText::BodySmHeavy, EAshlarText::BodyLgHeavy };
			const int32 Size = Props().Enum("size", { "small", "default", "large", "small-heavy", "large-heavy" }, 1);
			Markdown->SetBodyStyle(Styles[Size]);
			Markdown->SetMarkdown(Props().String("text"));
		}

	private:
		TSharedPtr<SAshlarMarkdown> Markdown;
	};

	/** MarkDownRenderer: markdown, bare (clear) or on a card or sunk surface. */
	class FAshlarMarkdownView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Panel, SAshlarPanel)
				.Fill_Lambda([this]() { return Colors(true); })
				.Border_Lambda([this]() { return Colors(false); })
				.Radius(AshlarTokens::RadiusXl)
				[
					SAssignNew(Markdown, SAshlarMarkdown).OnLinkClicked(LinkHandler(WeakContext))
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Variant = AshlarViewUtil::Surface(Props(), "variant", EAshlarSurfaceVariant::Clear);
			Panel->SetPadding(Variant == EAshlarSurfaceVariant::Clear ? FMargin(0.f) : FMargin(AshlarTokens::SpaceML));
			Markdown->SetMarkdown(Props().String("textMarkdown"));
		}

	private:
		FLinearColor Colors(bool bFill) const
		{
			FLinearColor Fill, Border;
			AshlarWidgetStyles::SurfaceColors(FAshlarStyle::Palette(), Variant, Fill, Border);
			return bFill ? Fill : Border;
		}

		EAshlarSurfaceVariant Variant = EAshlarSurfaceVariant::Clear;
		TSharedPtr<SAshlarPanel> Panel;
		TSharedPtr<SAshlarMarkdown> Markdown;
	};

	class FAshlarLabelView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			Text = Ashlar::Text(FText::GetEmpty(), EAshlarText::LabelHeavy, &FAshlarPalette::TextNeutralPrimary, true);
			return Text.ToSharedRef();
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Text->SetText(Props().Text("text"));
		}

	private:
		TSharedPtr<STextBlock> Text;
	};

	/**
	 * Callout: a toned note. With a `visible` binding it shows while the bound value is true,
	 * then dismisses itself after three seconds by writing false back (react-ui does the same).
	 */
	class FAshlarCalloutView : public FAshlarView
	{
	public:
		static constexpr float DismissSeconds = 3.f;
		static constexpr float FadeSeconds = 0.3f;

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Box, SBox)
				[
					SAssignNew(Callout, SAshlarCallout)
				];
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			// react-ui draws "error" with the warning look; anything unknown as info.
			static constexpr EAshlarTone Tones[] = { EAshlarTone::Info, EAshlarTone::Warning, EAshlarTone::Warning, EAshlarTone::Success, EAshlarTone::Neutral };
			Callout->SetTone(Tones[Props().Enum("variant", { "info", "warning", "error", "success", "neutral" }, 0)]);
			Callout->SetTitle(Props().Text("title"));
			Callout->SetDescription(FText::FromString(AshlarMarkdown::ToPlainText(Props().String("description"))));
			ApplyVisibility(Context);
		}

		virtual void OnStateChanged(FAshlarViewContext& Context) override
		{
			ApplyVisibility(Context);
		}

	private:
		void ApplyVisibility(FAshlarViewContext& Context)
		{
			const bool bBound = Props().Binding("visible") != nullptr;
			const bool bVisible = Context.ReadFlag(Node, "visible", true);
			Box->SetVisibility(bVisible ? EVisibility::Visible : EVisibility::Collapsed);
			if (bBound && bVisible && !DismissTimer.IsValid())
			{
				ShownAt = FPlatformTime::Seconds();
				Box->SetRenderOpacity(1.f);
				DismissTimer = Box->RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &FAshlarCalloutView::TickDismiss));
			}
		}

		EActiveTimerReturnType TickDismiss(double, float)
		{
			const double Elapsed = FPlatformTime::Seconds() - ShownAt;
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			if (!Context.IsValid() || !Context->ReadFlag(Node, "visible", true))
			{
				Box->SetRenderOpacity(1.f);
				DismissTimer.Reset();
				return EActiveTimerReturnType::Stop;
			}
			const float Fade = FMath::Clamp(static_cast<float>((Elapsed - (DismissSeconds - FadeSeconds)) / FadeSeconds), 0.f, 1.f);
			Box->SetRenderOpacity(1.f - Fade);
			if (Elapsed < DismissSeconds)
			{
				return EActiveTimerReturnType::Continue;
			}
			DismissTimer.Reset();
			Context->WriteFlag(Node, "visible", false);
			return EActiveTimerReturnType::Stop;
		}

		TSharedPtr<SBox> Box;
		TSharedPtr<SAshlarCallout> Callout;
		TSharedPtr<FActiveTimerHandle> DismissTimer;
		double ShownAt = 0.0;
	};

	class FAshlarTextCalloutView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Callout, SAshlarCallout);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			static constexpr EAshlarTone Tones[] = { EAshlarTone::Neutral, EAshlarTone::Info, EAshlarTone::Warning, EAshlarTone::Success, EAshlarTone::Danger };
			Callout->SetTone(Tones[Props().Enum("variant", { "neutral", "info", "warning", "success", "danger" }, 0)]);
			Callout->SetTitle(Props().Text("title"));
			Callout->SetDescription(Props().Text("description"));
		}

	private:
		TSharedPtr<SAshlarCallout> Callout;
	};

	class FAshlarCodeBlockView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Code, SAshlarCodeBlock);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Code->SetLanguage(Props().String("language"));
			Code->SetCode(Props().String("codeString"));
		}

	private:
		TSharedPtr<SAshlarCodeBlock> Code;
	};

	constexpr EAshlarTone TagTones[] = { EAshlarTone::Neutral, EAshlarTone::Info, EAshlarTone::Success, EAshlarTone::Warning, EAshlarTone::Danger };
	constexpr EAshlarTagSize TagSizes[] = { EAshlarTagSize::Small, EAshlarTagSize::Medium, EAshlarTagSize::Large };

	class FAshlarTagView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SNew(SBox).HAlign(HAlign_Left)[SAssignNew(Tag, SAshlarTag)];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Tag->SetText(Props().Text("text"));
			Tag->SetTone(TagTones[Props().Enum("variant", { "neutral", "info", "success", "warning", "danger" }, 0)]);
			Tag->SetSize(TagSizes[Props().Enum("size", { "sm", "md", "lg" }, 1)]);
			// `icon` is an Icon component (its widget arrives in SetChildren); an older string form names a glyph.
			const FString IconName = Props().String("icon");
			if (!IconName.IsEmpty())
			{
				Tag->SetLeading(Ashlar::Glyph(IconName, 14.f));
			}
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			const FAshlarChildSlot* Icon = AshlarViewUtil::SlotOf(Children, TEXT("icon"));
			Tag->SetLeading(Icon ? AshlarViewUtil::SizedIcon(Icon->Widget.ToSharedRef(), 14.f, FSlateColor::UseForeground()) : TSharedPtr<SWidget>());
		}

	private:
		TSharedPtr<SAshlarTag> Tag;
	};

	/** TagBlock: a wrapping row of neutral tags from a list of strings. */
	class FAshlarTagBlockView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Flex, SAshlarFlex).Direction(EAshlarFlexDirection::Row).Wrap(true).Gap(AshlarTokens::SpaceXs).Align(EAshlarFlexAlign::Start);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const TArray<FString> Texts = AshlarValue::ToStringArray(Props().Get("tags"));
			const TSharedPtr<FAshlarViewContext> Context = PinContext();
			const bool bComposite = Context.IsValid() && Context->PlacementOf(Node.Key()).Is(TEXT("CompositeCardItem"));
			const EAshlarTagSize Size = bComposite ? EAshlarTagSize::Small : TagSizes[Props().Enum("size", { "sm", "md", "lg" }, 1)];
			while (Tags.Num() > Texts.Num())
			{
				Tags.Pop();
			}
			for (int32 Index = 0; Index < Texts.Num(); ++Index)
			{
				if (!Tags.IsValidIndex(Index))
				{
					Tags.Add(SNew(SAshlarTag));
				}
				Tags[Index]->SetText(FText::FromString(Texts[Index]));
				Tags[Index]->SetSize(Size);
			}
			TArray<FAshlarFlexItem> Items;
			for (const TSharedRef<SAshlarTag>& Tag : Tags)
			{
				Items.Add({ Tag, 0.f });
			}
			Flex->SetItems(Items);
		}

	private:
		TSharedPtr<SAshlarFlex> Flex;
		TArray<TSharedRef<SAshlarTag>> Tags;
	};

	/** Steps: numbered rows from StepsItem children (title, details). */
	class FAshlarStepsView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Steps, SAshlarSteps);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			TArray<FAshlarStepItem> Items;
			for (const FAshlarProps& Item : Props().Items("items"))
			{
				Items.Add({ Item.Text("title"), FText::FromString(AshlarMarkdown::ToPlainText(Item.String("details"))) });
			}
			Steps->SetSteps(Items);
		}

	private:
		TSharedPtr<SAshlarSteps> Steps;
	};
}

namespace AshlarViews
{
	void RegisterContentViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarTextContentView>(TEXT("TextContent"));
		Registry.Register<FAshlarMarkdownView>(TEXT("MarkDownRenderer"));
		Registry.Register<FAshlarLabelView>(TEXT("Label"));
		Registry.Register<FAshlarCalloutView>(TEXT("Callout"));
		Registry.Register<FAshlarTextCalloutView>(TEXT("TextCallout"));
		Registry.Register<FAshlarCodeBlockView>(TEXT("CodeBlock"));
		Registry.Register<FAshlarTagView>(TEXT("Tag"));
		Registry.Register<FAshlarTagBlockView>(TEXT("TagBlock"));
		Registry.Register<FAshlarStepsView>(TEXT("Steps"));
		Registry.RegisterData(TEXT("StepsItem"));
	}
}
