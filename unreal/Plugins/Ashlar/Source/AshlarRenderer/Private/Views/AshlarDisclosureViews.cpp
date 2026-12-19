// Tabs (TabItem), Accordion (AccordionItem), SectionBlock (SectionItem), Carousel and Modal.
// The items are data: their content widgets reach the container through SetChildren with a
// two-step path (`items[1]` then `content[0]`), and each item gets one content column that is
// kept for the item's lifetime, so content keeps its state when tabs switch or sections fold.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarLayout.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	/** One content column per item id, filled from slots grouped by item index. */
	class FAshlarItemBodies
	{
	public:
		struct FItem
		{
			FString Id;
			FText Label;
			int32 ContentCount = 0;
		};

		/** Items of `Prop` with a non-empty `IdProp` ({value, trigger, content} items). */
		static TArray<FItem> Read(const FAshlarProps& Props, std::string_view Prop)
		{
			TArray<FItem> Items;
			for (const FAshlarProps& Item : Props.Items(Prop))
			{
				const FString Id = Item.String("value");
				if (!Id.IsEmpty())
				{
					Items.Add({ Id, Item.Text("trigger"), static_cast<int32>(Item.Array("content").size()) });
				}
				else
				{
					Items.Add({ FString(), FText::GetEmpty(), 0 });
				}
			}
			return Items;
		}

		TSharedRef<SAshlarFlex> Body(const FString& Id)
		{
			if (const TSharedRef<SAshlarFlex>* Existing = Bodies.Find(Id))
			{
				return *Existing;
			}
			const TSharedRef<SAshlarFlex> Created = SNew(SAshlarFlex).Gap(AshlarTokens::SpaceM);
			Bodies.Add(Id, Created);
			return Created;
		}

		/** Hands each item's content widgets to its column. */
		void Fill(const TArray<FItem>& Items, TConstArrayView<FAshlarChildSlot> Slots, const TCHAR* ItemProp)
		{
			TArray<TArray<FAshlarFlexItem>> PerItem;
			PerItem.SetNum(Items.Num());
			for (const FAshlarChildSlot& Slot : Slots)
			{
				const FAshlarSlotStep* ItemStep = Slot.StepAt(0);
				if (ItemStep && ItemStep->Prop == ItemProp && PerItem.IsValidIndex(ItemStep->Index()) && Slot.Widget.IsValid())
				{
					PerItem[ItemStep->Index()].Add({ Slot.Widget.ToSharedRef(), 0.f });
				}
			}
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				if (!Items[Index].Id.IsEmpty())
				{
					Body(Items[Index].Id)->SetItems(PerItem[Index]);
				}
			}
		}

		void Forget(const FString& Id) { Bodies.Remove(Id); }

	private:
		TMap<FString, TSharedRef<SAshlarFlex>> Bodies;
	};

	// -----------------------------------------------------------------------------------------
	// Tabs: the first tab starts active; while streaming, until the user picks a tab, the view
	// follows the tab whose content is growing (react-ui does the same).

	class FAshlarTabsView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Tabs, SAshlarTabs)
				.OnTabChanged(FOnAshlarTabChanged::CreateSP(this, &FAshlarTabsView::HandleTabChanged));
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const TArray<FAshlarItemBodies::FItem> Items = FAshlarItemBodies::Read(Props(), "items");
			TSet<FString> Present;
			FString Grew;
			for (const FAshlarItemBodies::FItem& Item : Items)
			{
				if (Item.Id.IsEmpty())
				{
					continue;
				}
				Present.Add(Item.Id);
				Tabs->SetTab(Item.Id, Item.Label, Bodies.Body(Item.Id));
				const int32* Before = ContentCounts.Find(Item.Id);
				if ((!Before && Item.ContentCount > 0) || (Before && Item.ContentCount > *Before))
				{
					Grew = Item.Id;
				}
				ContentCounts.Add(Item.Id, Item.ContentCount);
			}
			for (const FString& Id : Shown)
			{
				if (!Present.Contains(Id))
				{
					Tabs->RemoveTab(Id);
					Bodies.Forget(Id);
					ContentCounts.Remove(Id);
				}
			}
			Shown = Present;
			if (Context.IsStreaming() && !bUserPicked && !Grew.IsEmpty())
			{
				TGuardValue<bool> Guard(bSwitching, true);
				Tabs->SetActiveTab(Grew);
			}
			Bodies.Fill(Items, Slots, TEXT("items"));
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			Slots = TArray<FAshlarChildSlot>(Children);
			Bodies.Fill(FAshlarItemBodies::Read(Props(), "items"), Slots, TEXT("items"));
		}

	private:
		void HandleTabChanged(const FString&)
		{
			if (!bSwitching)
			{
				bUserPicked = true;
			}
		}

		TSharedPtr<SAshlarTabs> Tabs;
		FAshlarItemBodies Bodies;
		TArray<FAshlarChildSlot> Slots;
		TSet<FString> Shown;
		TMap<FString, int32> ContentCounts;
		bool bUserPicked = false;
		bool bSwitching = false;
	};

	// -----------------------------------------------------------------------------------------
	// Accordion (one open at a time) and SectionBlock (several; or flat when not foldable).

	class FAshlarFoldView : public FAshlarView
	{
	public:
		/** Accordion: items, single open. SectionBlock: sections, several open, settles at stream end. */
		explicit FAshlarFoldView(bool bInSections) : bSections(bInSections) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Root, SBox);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			const bool bFoldable = !bSections || Props().Bool("isFoldable", true);
			if ((!Accordion.IsValid() && !Flat.IsValid()) || bFoldable != Accordion.IsValid())
			{
				Rebuild(bFoldable);
			}

			const TArray<FAshlarItemBodies::FItem> Items = FAshlarItemBodies::Read(Props(), ItemProp());
			int32 Count = 0;
			FString Newest;
			for (const FAshlarItemBodies::FItem& Item : Items)
			{
				if (!Item.Id.IsEmpty())
				{
					++Count;
					Newest = Item.Id;
				}
			}

			if (Accordion.IsValid())
			{
				TSet<FString> Present;
				FString First;
				for (const FAshlarItemBodies::FItem& Item : Items)
				{
					if (Item.Id.IsEmpty())
					{
						continue;
					}
					First = First.IsEmpty() ? Item.Id : First;
					Present.Add(Item.Id);
					Accordion->SetItem(Item.Id, Item.Label, Bodies.Body(Item.Id));
				}
				for (const FString& Id : Shown)
				{
					if (!Present.Contains(Id))
					{
						Accordion->RemoveItem(Id);
						Bodies.Forget(Id);
					}
				}
				Shown = Present;

				if (!bUserInteracted && Count > LastCount)
				{
					if (bSections)
					{
						// Sections open as they stream in; outside a stream only the first opens.
						if (Context.IsStreaming())
						{
							int32 Position = 0;
							for (const FAshlarItemBodies::FItem& Item : Items)
							{
								if (!Item.Id.IsEmpty() && Position++ >= LastCount)
								{
									Accordion->SetOpen(Item.Id, true);
								}
							}
						}
						else if (LastCount == 0 && !First.IsEmpty())
						{
							Accordion->SetOpen(First, true);
						}
					}
					else
					{
						// Accordion: the first item on mount, then the newest as items arrive.
						Accordion->SetOpen(LastCount == 0 ? First : Newest, true);
					}
				}
			}
			else
			{
				RebuildFlat(Items);
			}
			LastCount = Count;
			Bodies.Fill(Items, Slots, ItemPropName());
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			Slots = TArray<FAshlarChildSlot>(Children);
			Bodies.Fill(FAshlarItemBodies::Read(Props(), ItemProp()), Slots, ItemPropName());
		}

		virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext&) override
		{
			// SectionBlock: when the answer is complete, fold back to the first section.
			if (bSections && !bIsStreaming && !bUserInteracted && Accordion.IsValid())
			{
				bool bFirst = true;
				for (const FAshlarItemBodies::FItem& Item : FAshlarItemBodies::Read(Props(), ItemProp()))
				{
					if (!Item.Id.IsEmpty())
					{
						Accordion->SetOpen(Item.Id, bFirst);
						bFirst = false;
					}
				}
			}
		}

	private:
		std::string_view ItemProp() const { return bSections ? "sections" : "items"; }
		const TCHAR* ItemPropName() const { return bSections ? TEXT("sections") : TEXT("items"); }

		void Rebuild(bool bFoldable)
		{
			Shown.Reset();
			LastCount = 0;
			Accordion.Reset();
			Flat.Reset();
			if (bFoldable)
			{
				Root->SetContent(SAssignNew(Accordion, SAshlarAccordion)
					.AllowMultiple(bSections)
					.OnToggled(FOnAshlarAccordionToggled::CreateSP(this, &FAshlarFoldView::HandleToggled)));
			}
			else
			{
				Root->SetContent(SAssignNew(Flat, SAshlarFlex).Gap(AshlarTokens::SpaceL));
			}
		}

		/** Not foldable: every section as a heading over its content. */
		void RebuildFlat(const TArray<FAshlarItemBodies::FItem>& Items)
		{
			TArray<FAshlarFlexItem> Sections;
			for (const FAshlarItemBodies::FItem& Item : Items)
			{
				if (Item.Id.IsEmpty())
				{
					continue;
				}
				TSharedPtr<STextBlock>& Heading = Headings.FindOrAdd(Item.Id);
				TSharedPtr<SWidget>& Section = FlatSections.FindOrAdd(Item.Id);
				if (!Section.IsValid())
				{
					Heading = Ashlar::Text(Item.Label, EAshlarText::HeadingXs, &FAshlarPalette::TextNeutralPrimary, true);
					Section = SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceS)[Heading.ToSharedRef()]
						+ SVerticalBox::Slot().AutoHeight()[Bodies.Body(Item.Id)];
				}
				Heading->SetText(Item.Label);
				Sections.Add({ Section.ToSharedRef(), 0.f });
			}
			Flat->SetItems(Sections);
		}

		void HandleToggled(const FString&, bool)
		{
			bUserInteracted = true;
		}

		bool bSections = false;
		TSharedPtr<SBox> Root;
		TSharedPtr<SAshlarAccordion> Accordion;
		TSharedPtr<SAshlarFlex> Flat;
		TMap<FString, TSharedPtr<STextBlock>> Headings;
		TMap<FString, TSharedPtr<SWidget>> FlatSections;
		FAshlarItemBodies Bodies;
		TArray<FAshlarChildSlot> Slots;
		TSet<FString> Shown;
		int32 LastCount = 0;
		bool bUserInteracted = false;
	};

	// -----------------------------------------------------------------------------------------
	// Carousel: children is a list of slides, each a list of components.

	class FAshlarCarouselView : public FAshlarView
	{
	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Carousel, SAshlarCarousel);
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Carousel->SetVariant(AshlarViewUtil::Surface(Props(), "variant", EAshlarSurfaceVariant::Card) == EAshlarSurfaceVariant::Sunk
				? EAshlarSurfaceVariant::Sunk : EAshlarSurfaceVariant::Card);
			SyncSlides(static_cast<int32>(Props().Array("children").size()));
		}

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			int32 SlideCount = static_cast<int32>(Props().Array("children").size());
			TArray<TArray<FAshlarFlexItem>> PerSlide;
			for (const FAshlarChildSlot& Slot : Children)
			{
				const int32 Slide = Slot.Index(0);
				if (Slide == INDEX_NONE || !Slot.Widget.IsValid())
				{
					continue;
				}
				SlideCount = FMath::Max(SlideCount, Slide + 1);
				if (PerSlide.Num() <= Slide)
				{
					PerSlide.SetNum(Slide + 1);
				}
				PerSlide[Slide].Add({ Slot.Widget.ToSharedRef(), 0.f });
			}
			SyncSlides(SlideCount);
			for (int32 Slide = 0; Slide < Slides.Num(); ++Slide)
			{
				Slides[Slide]->SetItems(PerSlide.IsValidIndex(Slide) ? PerSlide[Slide] : TArray<FAshlarFlexItem>());
			}
		}

	private:
		void SyncSlides(int32 Count)
		{
			if (Count == Slides.Num())
			{
				return;
			}
			while (Slides.Num() < Count)
			{
				const TSharedRef<SAshlarFlex> Slide = SNew(SAshlarFlex).Gap(AshlarTokens::SpaceS);
				Slides.Add(Slide);
				if (Carousel->Num() == Slides.Num() - 1)
				{
					Carousel->AddItem(Slide);
				}
			}
			if (Slides.Num() > Count)
			{
				Slides.RemoveAt(Count, Slides.Num() - Count);
			}
			if (Carousel->Num() != Slides.Num())
			{
				Carousel->ClearItems();
				for (const TSharedRef<SAshlarFlex>& Slide : Slides)
				{
					Carousel->AddItem(Slide);
				}
			}
		}

		TSharedPtr<SAshlarCarousel> Carousel;
		TArray<TSharedRef<SAshlarFlex>> Slides;
	};

	// -----------------------------------------------------------------------------------------
	// Modal: lives on the surface's overlay layer; `open` is a binding the program sets
	// (`@Set($show, true)`), and closing (X, Escape, backdrop) writes false back.

	class FAshlarModalView : public FAshlarView
	{
	public:
		virtual ~FAshlarModalView() override = default;

		virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext&) override
		{
			Content->SetItems(AshlarViewUtil::FlexItems(Children, false));
		}

		virtual void OnStateChanged(FAshlarViewContext& Context) override
		{
			Modal->SetOpen(Context.ReadFlag(Node, "open", false));
		}

		virtual void OnRemoved(FAshlarViewContext& Context) override
		{
			Context.SetOverlay(OverlayId, nullptr);
		}

		virtual void GetDetachedWidgets(TArray<TSharedRef<SWidget>>& OutWidgets) const override
		{
			OutWidgets.Add(Modal.ToSharedRef());
		}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext& Context) override
		{
			OverlayId = Node.Key();
			SAssignNew(Modal, SAshlarModal)
			.Open(false)
			.OnClosed(FSimpleDelegate::CreateSP(this, &FAshlarModalView::HandleClosed))
			[
				SAssignNew(Content, SAshlarFlex).Gap(AshlarTokens::SpaceM)
			];
			Context.SetOverlay(OverlayId, Modal);
			return SNew(SBox).Visibility(EVisibility::Collapsed);
		}

		virtual void Apply(FAshlarViewContext& Context) override
		{
			static constexpr EAshlarModalSize Sizes[] = { EAshlarModalSize::Small, EAshlarModalSize::Medium, EAshlarModalSize::Large };
			Modal->SetTitle(Props().Text("title"));
			Modal->SetSize(Sizes[Props().Enum("size", { "sm", "md", "lg" }, 1)]);
			Modal->SetOpen(Context.ReadFlag(Node, "open", false));
		}

	private:
		void HandleClosed()
		{
			if (const TSharedPtr<FAshlarViewContext> Context = PinContext())
			{
				Context->WriteFlag(LatestNode(), "open", false);
			}
		}

		std::string OverlayId;
		TSharedPtr<SAshlarModal> Modal;
		TSharedPtr<SAshlarFlex> Content;
	};
}

namespace AshlarViews
{
	void RegisterDisclosureViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarTabsView>(TEXT("Tabs"));
		Registry.RegisterData(TEXT("TabItem"));
		Registry.Register(TEXT("Accordion"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarFoldView>(false)); });
		Registry.RegisterData(TEXT("AccordionItem"));
		Registry.Register(TEXT("SectionBlock"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarFoldView>(true)); });
		Registry.RegisterData(TEXT("SectionItem"));
		Registry.Register<FAshlarCarouselView>(TEXT("Carousel"));
		Registry.Register<FAshlarModalView>(TEXT("Modal"));
	}
}
