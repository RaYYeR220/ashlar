// What a component looks like to the reconciler: a view that creates its widget once, updates
// it in place, and places the widgets of its children.
#pragma once

#include "CoreMinimal.h"
#include "AshlarNode.h"

#include <string>

class FAshlarViewContext;
class SWidget;

/** Components that draw something get a view; data components are read by their parent. */
enum class EAshlarViewKind : uint8
{
	/** Has a widget (Card, Button, Tabs...). */
	Widget,
	/**
	 * No widget of its own; the nearest widget ancestor reads its props (Series, SelectItem,
	 * TabItem, Col...). Widgets below it (a TabItem's content, a Col's cell buttons) are
	 * handed to that ancestor as its children.
	 */
	Data,
};

/** One step from a view down to a child: the prop holding it and the list indices within it. */
struct FAshlarSlotStep
{
	FString Prop;
	/** `children[2]` -> {2}; `children[1][0]` (a carousel slide) -> {1, 0}; a plain prop -> {}. */
	TArray<int32, TInlineAllocator<2>> Indices;

	int32 Index(int32 Level = 0) const { return Indices.IsValidIndex(Level) ? Indices[Level] : INDEX_NONE; }
};

/** A child widget handed to a view, with where it sits in the view's props. */
struct FAshlarChildSlot
{
	std::string Key;
	FString Type;
	/**
	 * One step for a direct child (`children[2]`). More when the child sits below data
	 * components: a tab's content is `items[1]` then `content[0]`, a table cell `columns[2]`
	 * then `data[4]`.
	 */
	TArray<FAshlarSlotStep, TInlineAllocator<2>> Path;
	TSharedPtr<SWidget> Widget;

	const FString& Prop() const
	{
		static const FString None;
		return Path.Num() > 0 ? Path[0].Prop : None;
	}
	/** Index at `Level` of the first step (the position in a list prop). */
	int32 Index(int32 Level = 0) const { return Path.Num() > 0 ? Path[0].Index(Level) : INDEX_NONE; }
	/** The step at `Step`, or null. */
	const FAshlarSlotStep* StepAt(int32 Step) const { return Path.IsValidIndex(Step) ? &Path[Step] : nullptr; }
};

/**
 * A component's view. The reconciler calls Create once per node key, Update when the node's own
 * props change (or a data child's props do), and SetChildren when the set or order of child
 * widgets changes. A view never recreates its widget: everything is applied in place, so a
 * half-typed field keeps its text, caret and focus while the rest of the answer streams.
 *
 * Within one reconcile pass a view sees Update before SetChildren.
 */
class ASHLARRENDERER_API IAshlarComponentView : public TSharedFromThis<IAshlarComponentView>
{
public:
	virtual ~IAshlarComponentView() = default;

	virtual TSharedRef<SWidget> Create(const FAshlarNode& Node, FAshlarViewContext& Context) = 0;
	virtual void Update(const FAshlarNode& Node, FAshlarViewContext& Context) {}
	/** The widgets of the children, in tree order. Leaves can ignore it. */
	virtual void SetChildren(TConstArrayView<FAshlarChildSlot> Children, FAshlarViewContext& Context) {}
	/**
	 * The state store changed (a binding written, a field set, @Set or @Reset ran). Bound props
	 * evaluate to the same Binding whatever the variable holds, so a view that shows state
	 * (a field's value, a callout's or modal's visibility) reads it again here.
	 */
	virtual void OnStateChanged(FAshlarViewContext& Context) {}
	/** The stream started or ended (fields register validation, buttons enable, sections settle). */
	virtual void OnStreamingChanged(bool bIsStreaming, FAshlarViewContext& Context) {}
	/** The node left the tree; the widget is already detached from its parent. */
	virtual void OnRemoved(FAshlarViewContext& Context) {}
	/** Widgets shown outside the view's own widget, such as a modal on the surface's overlay layer. */
	virtual void GetDetachedWidgets(TArray<TSharedRef<SWidget>>& OutWidgets) const {}
};
