// Shared plumbing for the standard views.
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentView.h"
#include "AshlarLang.h"
#include "AshlarViewContext.h"
#include "Styling/CoreStyle.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SAshlarFlex.h"

#include <ashlar/validation.h>

/**
 * A view that keeps its node and builds its widget once: Build() makes the widget, Apply()
 * writes the current props onto it (at creation and after every update).
 */
class FAshlarView : public IAshlarComponentView
{
public:
	virtual TSharedRef<SWidget> Create(const FAshlarNode& InNode, FAshlarViewContext& InContext) override final
	{
		Node = InNode;
		WeakContext = InContext.AsShared();
		TSharedRef<SWidget> Widget = Build(InContext);
		Apply(InContext);
		return Widget;
	}

	virtual void Update(const FAshlarNode& InNode, FAshlarViewContext& InContext) override
	{
		Node = InNode;
		Apply(InContext);
	}

protected:
	virtual TSharedRef<SWidget> Build(FAshlarViewContext& Context) = 0;
	virtual void Apply(FAshlarViewContext& Context) {}

	const FAshlarProps& Props() const { return Node.Props(); }
	/** The context, for event handlers that run outside a reconcile pass. */
	TSharedPtr<FAshlarViewContext> PinContext() const { return WeakContext.Pin(); }
	/** The node as the latest render has it (props of children included). */
	FAshlarNode LatestNode() const
	{
		const TSharedPtr<FAshlarViewContext> Context = PinContext();
		const FAshlarNode Latest = Context.IsValid() ? Context->LatestNode(Node.Key()) : FAshlarNode();
		return Latest.IsValid() ? Latest : Node;
	}

	FAshlarNode Node;
	TWeakPtr<FAshlarViewContext> WeakContext;
};

namespace AshlarViewUtil
{
	/** Children of one prop, in order (all children when `Prop` is empty). */
	inline TArray<TSharedRef<SWidget>> WidgetsOf(TConstArrayView<FAshlarChildSlot> Slots, const TCHAR* Prop = nullptr)
	{
		TArray<TSharedRef<SWidget>> Out;
		for (const FAshlarChildSlot& Slot : Slots)
		{
			if (Slot.Widget.IsValid() && (!Prop || Slot.Prop() == Prop))
			{
				Out.Add(Slot.Widget.ToSharedRef());
			}
		}
		return Out;
	}

	/** Flex items for widgets; cards and other block components grow in a row (CSS flex: 1). */
	inline TArray<FAshlarFlexItem> FlexItems(TConstArrayView<FAshlarChildSlot> Slots, bool bRow)
	{
		static const TSet<FString> Growing = {
			TEXT("Card"), TEXT("Stack"), TEXT("Table"), TEXT("Form"), TEXT("Tabs"), TEXT("Accordion"),
			TEXT("BarChart"), TEXT("LineChart"), TEXT("AreaChart"), TEXT("RadarChart"), TEXT("HorizontalBarChart"),
			TEXT("PieChart"), TEXT("RadialChart"), TEXT("SingleStackedBarChart"), TEXT("ScatterChart"),
			TEXT("TextContent"), TEXT("MarkDownRenderer"), TEXT("Callout"), TEXT("TextCallout"), TEXT("CodeBlock"),
			TEXT("ImageBlock"), TEXT("ImageGallery"), TEXT("Steps"), TEXT("ListBlock"), TEXT("SectionBlock"),
			TEXT("Carousel"), TEXT("FormControl"), TEXT("Input"), TEXT("TextArea"), TEXT("Select"), TEXT("Slider") };
		// Content that cannot wrap keeps its width when a row is short of space (CSS min-content).
		static const TSet<FString> Rigid = {
			TEXT("Icon"), TEXT("IconButton"), TEXT("Button"), TEXT("Buttons"), TEXT("Tag"), TEXT("Image"), TEXT("Separator") };
		TArray<FAshlarFlexItem> Items;
		for (const FAshlarChildSlot& Slot : Slots)
		{
			if (Slot.Widget.IsValid())
			{
				Items.Add({ Slot.Widget.ToSharedRef(), bRow && Growing.Contains(Slot.Type) ? 1.f : 0.f, !Rigid.Contains(Slot.Type) });
			}
		}
		return Items;
	}

	/** OpenUI gap tokens: none 0, xs 6, s 8, m 12, l 18, xl 24, 2xl 36. */
	inline float Gap(const FAshlarProps& Props, float Fallback)
	{
		static constexpr float Values[] = { 0.f, 6.f, 8.f, 12.f, 18.f, 24.f, 36.f };
		const int32 Index = Props.Enum("gap", { "none", "xs", "s", "m", "l", "xl", "2xl" }, INDEX_NONE);
		return Index == INDEX_NONE ? Fallback : Values[Index];
	}

	inline EAshlarFlexAlign Align(const FAshlarProps& Props, EAshlarFlexAlign Fallback)
	{
		const int32 Index = Props.Enum("align", { "stretch", "start", "center", "end", "baseline" }, INDEX_NONE);
		return Index == INDEX_NONE ? Fallback : static_cast<EAshlarFlexAlign>(Index);
	}

	inline EAshlarFlexJustify Justify(const FAshlarProps& Props, EAshlarFlexJustify Fallback)
	{
		const int32 Index = Props.Enum("justify", { "start", "center", "end", "between", "around", "evenly" }, INDEX_NONE);
		return Index == INDEX_NONE ? Fallback : static_cast<EAshlarFlexJustify>(Index);
	}

	inline EAshlarSurfaceVariant Surface(const FAshlarProps& Props, std::string_view Prop, EAshlarSurfaceVariant Fallback)
	{
		const int32 Index = Props.Enum(Prop, { "clear", "card", "sunk" }, INDEX_NONE);
		return Index == INDEX_NONE ? Fallback : static_cast<EAshlarSurfaceVariant>(Index);
	}

	/** The `rules` prop parsed like react-lang's parseStructuredRules. */
	inline std::vector<ashlar::ValidationRule> Rules(const FAshlarProps& Props)
	{
		const ashlar::Value* Rules = Props.Get("rules");
		return Rules ? ashlar::parseStructuredRules(*Rules) : std::vector<ashlar::ValidationRule>();
	}

	inline std::string Utf8(const FString& Text) { return AshlarLang::ToUtf8(Text); }

	/**
	 * An Icon component's widget at a given size and color: the icon draws in the foreground
	 * color at its own size, and is scaled to fit `SizePx`.
	 */
	inline TSharedRef<SWidget> SizedIcon(const TSharedRef<SWidget>& Icon, float SizePx, const TAttribute<FSlateColor>& Color)
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
			.Padding(0.f)
			.ForegroundColor(Color)
			[
				SNew(SBox)
				.WidthOverride(SizePx)
				.HeightOverride(SizePx)
				[
					SNew(SScaleBox)
					.Stretch(EStretch::ScaleToFit)
					[
						Icon
					]
				]
			];
	}

	/** An image URL once its statement is complete (a streaming URL may be cut short). */
	inline FString StableUrl(const FAshlarProps& Props, std::string_view Prop = "src")
	{
		return Props.IsPartial() ? FString() : Props.String(Prop);
	}

	/** The first child slot under `Prop`, or null. */
	inline const FAshlarChildSlot* SlotOf(TConstArrayView<FAshlarChildSlot> Slots, const TCHAR* Prop)
	{
		for (const FAshlarChildSlot& Slot : Slots)
		{
			if (Slot.Prop() == Prop && Slot.Widget.IsValid())
			{
				return &Slot;
			}
		}
		return nullptr;
	}
}
