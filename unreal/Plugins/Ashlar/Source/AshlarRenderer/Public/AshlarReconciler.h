// Keyed reconciliation of the language core's render tree onto live Slate widgets.
//
// After every Runtime::render the reconciler walks RenderTree::nodes once:
//   - a key it has not seen gets a view (Create) and a host widget with a short reveal;
//   - a node whose own props changed is updated in place (Update);
//   - a data node that changed (a Series, a TabItem) updates its nearest widget ancestor;
//   - a view whose child widgets changed in set or order gets them again (SetChildren);
//   - keys that left the tree are destroyed.
// A key that already has a view never gets another one. Moves keep views too: when a statement
// lands before one it is listed after, the later sibling's key shifts (`children[0]` ->
// `children[1]`), and the reconciler carries the existing view over to the new key. While
// streaming, a node that drops out for a chunk (a pending statement that stops parsing) is
// parked rather than destroyed, and comes back with its state if it reappears.
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentRegistry.h"

#include <ashlar/render_tree.h>

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

class FAshlarViewContext;
class SAshlarNodeHost;

struct FAshlarReconcileStats
{
	/** Nodes in the tree. */
	int32 Nodes = 0;
	/** Views created (one per new key). */
	int32 Created = 0;
	/** Update calls (own props, or a data child's props, changed). */
	int32 Updated = 0;
	/** SetChildren calls (child widgets changed in set or order). */
	int32 Reslotted = 0;
	/** Views destroyed (their key left the tree). */
	int32 Destroyed = 0;
	/** Views carried over to a new key (a sibling arrived before them). */
	int32 Moved = 0;
	/** Parked views that came back. */
	int32 Revived = 0;
	/** A key whose component type changed (a statement redefined): the old view is replaced. */
	int32 Replaced = 0;
	/** A key given a second view while it had one before: must stay 0. */
	int32 Recreated = 0;
	/** Views that failed to build or update. */
	int32 RenderErrors = 0;
	/** OnStateChanged calls (the store changed since the previous pass). */
	int32 StateRefreshes = 0;

	FAshlarReconcileStats& operator+=(const FAshlarReconcileStats& Other);
};

/** A live view as the reconciler sees it (for tests, tools and the harness). */
struct FAshlarViewInfo
{
	std::string Key;
	FString Type;
	bool bData = false;
	/** Keys of the child nodes, in tree order. */
	std::vector<std::string> ChildKeys;
};

class ASHLARRENDERER_API FAshlarReconciler
{
public:
	FAshlarReconciler(TSharedRef<const FAshlarComponentRegistry> InRegistry, TSharedRef<FAshlarViewContext> InContext);
	~FAshlarReconciler();
	FAshlarReconciler(const FAshlarReconciler&) = delete;
	FAshlarReconciler& operator=(const FAshlarReconciler&) = delete;

	/** Brings the widgets in line with `Tree`. Returns this pass's counters. */
	const FAshlarReconcileStats& Apply(const ashlar::RenderTree& Tree);

	/** Destroys every view. */
	void Reset();

	/** The root node's widget, or null when nothing renders. */
	TSharedPtr<SWidget> GetRootWidget() const;
	const std::string& GetRootKey() const { return RootKey; }

	TSharedPtr<SWidget> FindWidget(const std::string& Key) const;
	TSharedPtr<IAshlarComponentView> FindView(const std::string& Key) const;
	/** The first key made by statement `StatementId` (`name = Button(...)`), or empty. */
	std::string FindStatementKey(std::string_view StatementId) const;

	/** Every live view in tree order. */
	TArray<FAshlarViewInfo> Describe() const;
	int32 Num() const;

	const FAshlarReconcileStats& GetLastStats() const { return Last; }
	const FAshlarReconcileStats& GetTotals() const { return Totals; }

	const FAshlarComponentRegistry& GetRegistry() const { return *Registry; }

	/** Length of the reveal new nodes play (fade and a 4 px rise); 0 turns it off. */
	void SetRevealSeconds(float InSeconds) { RevealSeconds = FMath::Max(0.f, InSeconds); }

private:
	struct FEntry
	{
		TSharedPtr<IAshlarComponentView> View;
		TSharedPtr<SAshlarNodeHost> Host;
		std::shared_ptr<const ashlar::NodeSnapshot> Snapshot;
		std::string TypeName;
		FString Type;
		EAshlarViewKind Kind = EAshlarViewKind::Widget;
		/** Keys of the child widgets last handed to SetChildren. */
		std::vector<std::string> SlottedKeys;
		bool bFailed = false;
	};

	FEntry* FindEntry(const std::string& Key);
	const FEntry* FindEntry(const std::string& Key) const;
	void CreateEntry(const ashlar::RenderNode& Node, FEntry& Entry);
	void UpdateEntry(const ashlar::RenderNode& Node, FEntry& Entry);
	void DestroyEntry(const std::string& Key, FEntry& Entry);
	bool TryAdopt(const ashlar::RenderTree& Tree, const ashlar::RenderNode& Node, std::string_view Type);
	void CollectSlots(const ashlar::RenderTree& Tree, int32 Index, std::vector<int32>& OutSlots) const;
	void ReportResult(const std::string& Key, FEntry& Entry, const TOptional<FString>& Error);
	void NotifyStreaming(bool bIsStreaming);

	TSharedRef<const FAshlarComponentRegistry> Registry;
	TSharedRef<FAshlarViewContext> Context;
	ashlar::StringMap<FEntry> Entries;
	/** Views of keys that dropped out while streaming, kept until the stream ends. */
	ashlar::StringMap<FEntry> Parked;
	/** Every key that ever had a view, to detect a second creation. */
	ashlar::StringMap<bool> EverCreated;
	/** Keys moved during this pass: new key -> old key (so descendants can follow). */
	ashlar::StringMap<std::string> MovedThisPass;
	/** Keys leaving the tree in this pass, still available to moves. */
	std::unordered_set<std::string> PendingRemoval;
	/** The same, by sibling-shift signature. */
	ashlar::StringMap<std::vector<std::string>> RemovedBySignature;
	/** Keys of the last render in tree order. */
	std::vector<std::string> Order;
	std::string RootKey;
	float RevealSeconds = 0.16f;
	bool bStreaming = false;
	bool bHasRendered = false;
	uint64 StoreVersion = 0;
	FAshlarReconcileStats Last;
	FAshlarReconcileStats Totals;
};
