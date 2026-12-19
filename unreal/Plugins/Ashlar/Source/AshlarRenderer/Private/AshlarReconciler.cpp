#include "AshlarReconciler.h"

#include "AshlarLang.h"
#include "AshlarRenderer.h"
#include "AshlarViewContext.h"
#include "SAshlarNodeHost.h"
#include "Views/AshlarStandardViews.h"

#include <ashlar/runtime.h>

namespace
{
	/**
	 * Parses one key segment below a node: `children[1][0]:card.3` -> prop "children",
	 * indices {1, 0}; the component id after ':' is dropped. Returns false on a malformed segment.
	 */
	bool ParseStep(std::string_view Segment, FAshlarSlotStep& Out)
	{
		size_t Pos = 0;
		while (Pos < Segment.size() && Segment[Pos] != '[' && Segment[Pos] != ':')
		{
			++Pos;
		}
		Out.Prop = AshlarLang::ToFString(Segment.substr(0, Pos));
		Out.Indices.Reset();
		while (Pos < Segment.size() && Segment[Pos] == '[')
		{
			int32 Value = 0;
			++Pos;
			while (Pos < Segment.size() && Segment[Pos] >= '0' && Segment[Pos] <= '9')
			{
				Value = Value * 10 + (Segment[Pos] - '0');
				++Pos;
			}
			if (Pos >= Segment.size() || Segment[Pos] != ']')
			{
				return false;
			}
			++Pos;
			Out.Indices.Add(Value);
		}
		return Pos < Segment.size() && Segment[Pos] == ':';
	}

	/** The steps from `AncestorKey` down to `Key` (one per key segment). */
	void ParsePath(const std::string& AncestorKey, const std::string& Key, TArray<FAshlarSlotStep, TInlineAllocator<2>>& OutPath)
	{
		OutPath.Reset();
		if (Key.size() <= AncestorKey.size() || Key.compare(0, AncestorKey.size(), AncestorKey) != 0)
		{
			return;
		}
		std::string_view Rest = std::string_view(Key).substr(AncestorKey.size());
		while (!Rest.empty() && Rest.front() == '/')
		{
			Rest.remove_prefix(1);
			const size_t Next = Rest.find('/');
			FAshlarSlotStep Step;
			if (ParseStep(Rest.substr(0, Next), Step))
			{
				OutPath.Add(MoveTemp(Step));
			}
			Rest = Next == std::string_view::npos ? std::string_view() : Rest.substr(Next);
		}
	}

	/**
	 * A sibling-shift signature: the key with its last segment's list indices removed
	 * (`root/children[2]:chart` -> `root/children:chart`). Two keys with the same signature are
	 * the same statement under the same parent prop at different positions.
	 */
	std::string MoveSignature(const std::string& Key, std::string_view Type)
	{
		const size_t Slash = Key.rfind('/');
		if (Slash == std::string::npos)
		{
			return std::string();
		}
		std::string Signature = Key.substr(0, Slash + 1);
		const std::string_view Segment = std::string_view(Key).substr(Slash + 1);
		const size_t Bracket = Segment.find('[');
		const size_t Colon = Segment.rfind(':');
		if (Bracket == std::string_view::npos || Colon == std::string_view::npos || Bracket > Colon)
		{
			return std::string();
		}
		Signature.append(Segment.substr(0, Bracket));
		Signature.append(Segment.substr(Colon));
		Signature.push_back('|');
		Signature.append(Type);
		return Signature;
	}
}

namespace
{
	bool IsPartial(const std::shared_ptr<const ashlar::NodeSnapshot>& Snapshot)
	{
		const ashlar::Element* Element = Snapshot ? Snapshot->element.asElementPtr() : nullptr;
		return Element && Element->partial;
	}
}

FAshlarReconcileStats& FAshlarReconcileStats::operator+=(const FAshlarReconcileStats& Other)
{
	Nodes = Other.Nodes;
	Created += Other.Created;
	Updated += Other.Updated;
	Reslotted += Other.Reslotted;
	Destroyed += Other.Destroyed;
	Moved += Other.Moved;
	Revived += Other.Revived;
	Replaced += Other.Replaced;
	Recreated += Other.Recreated;
	RenderErrors += Other.RenderErrors;
	StateRefreshes += Other.StateRefreshes;
	return *this;
}

FAshlarReconciler::FAshlarReconciler(TSharedRef<const FAshlarComponentRegistry> InRegistry, TSharedRef<FAshlarViewContext> InContext)
	: Registry(MoveTemp(InRegistry))
	, Context(MoveTemp(InContext))
{
	Context->SetRegistry(Registry);
}

FAshlarReconciler::~FAshlarReconciler()
{
	Reset();
}

FAshlarReconciler::FEntry* FAshlarReconciler::FindEntry(const std::string& Key)
{
	const auto It = Entries.find(Key);
	return It == Entries.end() ? nullptr : &It->second;
}

const FAshlarReconciler::FEntry* FAshlarReconciler::FindEntry(const std::string& Key) const
{
	const auto It = Entries.find(Key);
	return It == Entries.end() ? nullptr : &It->second;
}

void FAshlarReconciler::CreateEntry(const ashlar::RenderNode& Node, FEntry& Entry)
{
	const std::string_view TypeName = Node.snapshot->typeName();
	Entry.Snapshot = Node.snapshot;
	Entry.TypeName = std::string(TypeName);
	Entry.Type = AshlarLang::ToFString(TypeName);

	const FAshlarComponentEntry* Component = Registry->Find(TypeName);
	if (Component && Component->Kind == EAshlarViewKind::Data)
	{
		Entry.Kind = EAshlarViewKind::Data;
		return;
	}

	Entry.Kind = EAshlarViewKind::Widget;
	Entry.View = Component && Component->Factory ? Component->Factory() : AshlarViews::MakeUnknownView();

	Context->BeginNode();
	const TSharedRef<SWidget> Widget = Entry.View->Create(FAshlarNode(Node.snapshot), *Context);
	const TOptional<FString> Error = Context->EndNode();

	Entry.Host = SNew(SAshlarNodeHost, Node.key).Type(Entry.Type).RevealSeconds(RevealSeconds);
	Entry.Host->SetContent(Widget);
	if (Error.IsSet())
	{
		Entry.Host->ShowError(Error.GetValue());
	}
	ReportResult(Node.key, Entry, Error);
	++Last.Created;
}

void FAshlarReconciler::UpdateEntry(const ashlar::RenderNode& Node, FEntry& Entry)
{
	Entry.Snapshot = Node.snapshot;
	if (!Entry.View)
	{
		return;
	}
	Context->BeginNode();
	Entry.View->Update(FAshlarNode(Node.snapshot), *Context);
	const TOptional<FString> Error = Context->EndNode();
	// A failed update keeps the last good widget; a success after a failed build shows the view.
	if (!Error.IsSet() && Entry.Host.IsValid())
	{
		Entry.Host->ClearError();
	}
	ReportResult(Node.key, Entry, Error);
	++Last.Updated;
}

void FAshlarReconciler::ReportResult(const std::string& Key, FEntry& Entry, const TOptional<FString>& Error)
{
	if (Error.IsSet())
	{
		++Last.RenderErrors;
		Entry.bFailed = true;
		if (Context->HasRuntime())
		{
			Context->GetRuntime().setRenderError(Key, AshlarLang::ToUtf8(Entry.Type), AshlarLang::ToUtf8(Error.GetValue()));
		}
	}
	else if (Entry.bFailed)
	{
		Entry.bFailed = false;
		if (Context->HasRuntime())
		{
			Context->GetRuntime().clearRenderError(Key);
		}
	}
}

void FAshlarReconciler::DestroyEntry(const std::string& Key, FEntry& Entry)
{
	if (Entry.View)
	{
		Entry.View->OnRemoved(*Context);
		++Last.Destroyed;
	}
	if (Entry.bFailed && Context->HasRuntime())
	{
		Context->GetRuntime().clearRenderError(Key);
	}
	Entry = FEntry();
}

bool FAshlarReconciler::TryAdopt(const ashlar::RenderTree& Tree, const ashlar::RenderNode& Node, std::string_view Type)
{
	// A view parked while streaming, coming back under the same key.
	if (const auto Parked_ = Parked.find(Node.key); Parked_ != Parked.end())
	{
		if (Parked_->second.TypeName == Type)
		{
			FEntry& Entry = Entries[Node.key];
			Entry = MoveTemp(Parked_->second);
			Parked.erase(Parked_);
			++Last.Revived;
			UpdateEntry(Node, Entry);
			return true;
		}
		FEntry Stale = MoveTemp(Parked_->second);
		Parked.erase(Parked_);
		DestroyEntry(Node.key, Stale);
	}

	// A view whose key moved: its parent moved, or a sibling arrived before it.
	std::string From;
	if (Node.parent >= 0)
	{
		const std::string& ParentKey = Tree.nodes[static_cast<size_t>(Node.parent)].key;
		if (const auto ParentMove = MovedThisPass.find(ParentKey); ParentMove != MovedThisPass.end())
		{
			From = ParentMove->second + Node.key.substr(ParentKey.size());
		}
	}
	if (From.empty() || !PendingRemoval.count(From))
	{
		From.clear();
		const std::string Signature = MoveSignature(Node.key, Type);
		if (!Signature.empty())
		{
			if (const auto Candidates = RemovedBySignature.find(Signature); Candidates != RemovedBySignature.end())
			{
				for (std::string& Candidate : Candidates->second)
				{
					if (!Candidate.empty() && PendingRemoval.count(Candidate))
					{
						From = MoveTemp(Candidate);
						Candidate.clear();
						break;
					}
				}
			}
		}
	}
	if (From.empty())
	{
		return false;
	}
	const auto Old = Entries.find(From);
	if (Old == Entries.end() || Old->second.TypeName != Type)
	{
		return false;
	}

	FEntry Moved = MoveTemp(Old->second);
	Entries.erase(Old);
	PendingRemoval.erase(From);
	if (Moved.Host.IsValid())
	{
		Moved.Host->SetKey(Node.key);
	}
	if (Moved.bFailed && Context->HasRuntime())
	{
		Context->GetRuntime().clearRenderError(From);
		Moved.bFailed = false;
	}
	MovedThisPass[Node.key] = From;
	FEntry& Entry = Entries[Node.key];
	Entry = MoveTemp(Moved);
	++Last.Moved;
	UpdateEntry(Node, Entry);
	return true;
}

void FAshlarReconciler::CollectSlots(const ashlar::RenderTree& Tree, int32 Index, std::vector<int32>& OutSlots) const
{
	for (const int32 Child : Tree.nodes[static_cast<size_t>(Index)].children)
	{
		const FEntry* Entry = FindEntry(Tree.nodes[static_cast<size_t>(Child)].key);
		if (Entry && Entry->Kind == EAshlarViewKind::Data)
		{
			CollectSlots(Tree, Child, OutSlots);
		}
		else
		{
			OutSlots.push_back(Child);
		}
	}
}

const FAshlarReconcileStats& FAshlarReconciler::Apply(const ashlar::RenderTree& Tree)
{
	Last = FAshlarReconcileStats();
	Last.Nodes = static_cast<int32>(Tree.nodes.size());
	const bool bNowStreaming = Context->IsStreaming();
	const size_t Count = Tree.nodes.size();

	// Keys leaving the tree are candidates for moves until the pass ends.
	MovedThisPass.clear();
	PendingRemoval.clear();
	RemovedBySignature.clear();
	for (const std::string& Key : Tree.removed)
	{
		if (const FEntry* Entry = FindEntry(Key))
		{
			PendingRemoval.insert(Key);
			const std::string Signature = MoveSignature(Key, Entry->TypeName);
			if (!Signature.empty())
			{
				RemovedBySignature[Signature].push_back(Key);
			}
		}
	}

	// 1. Create new keys and update changed ones, in pre-order (parents before children).
	std::vector<uint8> Touched(Count, 0);
	std::vector<uint8> DataDirty(Count, 0);
	for (size_t Index = 0; Index < Count; ++Index)
	{
		const ashlar::RenderNode& Node = Tree.nodes[Index];
		if (!Node.snapshot)
		{
			continue;
		}
		const std::string_view Type = Node.snapshot->typeName();
		FEntry* Entry = FindEntry(Node.key);
		if (Entry && Entry->TypeName != Type)
		{
			// Same key, different component (a statement redefined): a new view is correct.
			DestroyEntry(Node.key, *Entry);
			Entries.erase(Node.key);
			Entry = nullptr;
			++Last.Replaced;
		}

		if (!Entry)
		{
			if (!TryAdopt(Tree, Node, Type))
			{
				bool& bSeen = EverCreated[Node.key];
				if (bSeen)
				{
					++Last.Recreated;
				}
				bSeen = true;
				CreateEntry(Node, Entries[Node.key]);
			}
			Touched[Index] = 1;
		}
		else if (Node.selfChanged || IsPartial(Entry->Snapshot) != IsPartial(Node.snapshot))
		{
			// Own props changed, or the statement completed (props compare equal but strings such
			// as URLs are now final): the view applies them.
			UpdateEntry(Node, *Entry);
			Touched[Index] = 1;
		}
		else
		{
			Entry->Snapshot = Node.snapshot;
		}

		// A data node that changed (a Series, a TabItem) changes what its widget ancestor shows.
		const FEntry* Current = FindEntry(Node.key);
		if (Touched[Index] && Current && Current->Kind == EAshlarViewKind::Data)
		{
			int32 Parent = Node.parent;
			while (Parent >= 0)
			{
				const FEntry* ParentEntry = FindEntry(Tree.nodes[static_cast<size_t>(Parent)].key);
				if (!ParentEntry || ParentEntry->Kind != EAshlarViewKind::Data)
				{
					break;
				}
				Parent = Tree.nodes[static_cast<size_t>(Parent)].parent;
			}
			if (Parent >= 0)
			{
				DataDirty[static_cast<size_t>(Parent)] = 1;
			}
		}
	}

	// 2. Widget ancestors of changed data nodes read their data again.
	for (size_t Index = 0; Index < Count; ++Index)
	{
		if (DataDirty[Index] && !Touched[Index])
		{
			if (FEntry* Entry = FindEntry(Tree.nodes[Index].key))
			{
				UpdateEntry(Tree.nodes[Index], *Entry);
				Touched[Index] = 1;
			}
		}
	}

	// 3. Hand every view whose child widgets changed its children, in tree order.
	std::vector<int32> SlotIndices;
	for (size_t Index = 0; Index < Count; ++Index)
	{
		const ashlar::RenderNode& Node = Tree.nodes[Index];
		if (!Node.added && !Node.changed && !Touched[Index])
		{
			continue;
		}
		FEntry* Entry = FindEntry(Node.key);
		if (!Entry || !Entry->View)
		{
			continue;
		}
		SlotIndices.clear();
		CollectSlots(Tree, static_cast<int32>(Index), SlotIndices);
		bool bSame = SlotIndices.size() == Entry->SlottedKeys.size();
		for (size_t Slot = 0; bSame && Slot < SlotIndices.size(); ++Slot)
		{
			bSame = Tree.nodes[static_cast<size_t>(SlotIndices[Slot])].key == Entry->SlottedKeys[Slot];
		}
		if (bSame)
		{
			continue;
		}

		// Coverage: a prop whose elements arrive as child widgets is handled through the slots.
		if (AshlarPropReads::IsEnabled())
		{
			for (const int32 SlotIndex : SlotIndices)
			{
				for (int32 Child = SlotIndex; Child != static_cast<int32>(Index) && Child >= 0;)
				{
					const ashlar::RenderNode& ChildNode = Tree.nodes[static_cast<size_t>(Child)];
					if (ChildNode.parent < 0)
					{
						break;
					}
					const ashlar::RenderNode& ParentNode = Tree.nodes[static_cast<size_t>(ChildNode.parent)];
					const size_t Slash = ChildNode.key.rfind('/');
					const size_t End = ChildNode.key.find_first_of("[:", Slash + 1);
					if (ParentNode.element && Slash != std::string::npos)
					{
						AshlarPropReads::Record(ParentNode.element->typeName, std::string_view(ChildNode.key).substr(Slash + 1, End - Slash - 1));
					}
					Child = ChildNode.parent;
				}
			}
		}

		TArray<FAshlarChildSlot> Slots;
		Slots.Reserve(static_cast<int32>(SlotIndices.size()));
		Entry->SlottedKeys.clear();
		for (const int32 SlotIndex : SlotIndices)
		{
			const std::string& ChildKey = Tree.nodes[static_cast<size_t>(SlotIndex)].key;
			const FEntry* Child = FindEntry(ChildKey);
			if (!Child || !Child->Host.IsValid())
			{
				continue;
			}
			FAshlarChildSlot& Slot = Slots.AddDefaulted_GetRef();
			Slot.Key = ChildKey;
			Slot.Type = Child->Type;
			Slot.Widget = Child->Host;
			ParsePath(Node.key, ChildKey, Slot.Path);
			Entry->SlottedKeys.push_back(ChildKey);
		}
		Context->BeginNode();
		Entry->View->SetChildren(Slots, *Context);
		ReportResult(Node.key, *Entry, Context->EndNode());
		++Last.Reslotted;
	}

	// 4. Keys that left the tree: parked while streaming (they may come back), else destroyed.
	for (const std::string& Key : PendingRemoval)
	{
		const auto It = Entries.find(Key);
		if (It == Entries.end())
		{
			continue;
		}
		FEntry Entry = MoveTemp(It->second);
		Entries.erase(It);
		if (bNowStreaming)
		{
			Entry.SlottedKeys.clear();
			Parked[Key] = MoveTemp(Entry);
		}
		else
		{
			DestroyEntry(Key, Entry);
		}
	}
	PendingRemoval.clear();
	RemovedBySignature.clear();

	// The stream ended: parked views are not coming back.
	if (!bNowStreaming)
	{
		for (auto& [Key, Entry] : Parked)
		{
			DestroyEntry(Key, Entry);
		}
		Parked.clear();
	}

	Order.clear();
	Order.reserve(Count);
	for (const ashlar::RenderNode& Node : Tree.nodes)
	{
		Order.push_back(Node.key);
	}
	RootKey = Count > 0 ? Tree.nodes[0].key : std::string();

	if (bHasRendered && bNowStreaming != bStreaming)
	{
		NotifyStreaming(bNowStreaming);
	}

	// Bound values live in the store, not in props: views that show state read it again.
	const uint64 Version = Context->HasRuntime() ? Context->GetRuntime().store().version() : 0;
	if (Version != StoreVersion)
	{
		StoreVersion = Version;
		for (const std::string& Key : Order)
		{
			if (FEntry* Entry = FindEntry(Key); Entry && Entry->View)
			{
				Entry->View->OnStateChanged(*Context);
				++Last.StateRefreshes;
			}
		}
	}
	bStreaming = bNowStreaming;
	bHasRendered = true;

	Totals += Last;
	return Last;
}

void FAshlarReconciler::NotifyStreaming(bool bIsStreaming)
{
	for (const std::string& Key : Order)
	{
		if (FEntry* Entry = FindEntry(Key); Entry && Entry->View)
		{
			Entry->View->OnStreamingChanged(bIsStreaming, *Context);
		}
	}
}

void FAshlarReconciler::Reset()
{
	for (auto& [Key, Entry] : Entries)
	{
		DestroyEntry(Key, Entry);
	}
	for (auto& [Key, Entry] : Parked)
	{
		DestroyEntry(Key, Entry);
	}
	Entries.clear();
	Parked.clear();
	EverCreated.clear();
	Order.clear();
	RootKey.clear();
	bStreaming = false;
	bHasRendered = false;
	StoreVersion = 0;
	Last = FAshlarReconcileStats();
	Totals = FAshlarReconcileStats();
}

TSharedPtr<SWidget> FAshlarReconciler::GetRootWidget() const
{
	const FEntry* Entry = RootKey.empty() ? nullptr : FindEntry(RootKey);
	return Entry ? StaticCastSharedPtr<SWidget>(Entry->Host) : TSharedPtr<SWidget>();
}

TSharedPtr<SWidget> FAshlarReconciler::FindWidget(const std::string& Key) const
{
	const FEntry* Entry = FindEntry(Key);
	return Entry ? StaticCastSharedPtr<SWidget>(Entry->Host) : TSharedPtr<SWidget>();
}

TSharedPtr<IAshlarComponentView> FAshlarReconciler::FindView(const std::string& Key) const
{
	const FEntry* Entry = FindEntry(Key);
	return Entry ? Entry->View : TSharedPtr<IAshlarComponentView>();
}

std::string FAshlarReconciler::FindStatementKey(std::string_view StatementId) const
{
	for (const std::string& Key : Order)
	{
		const FEntry* Entry = FindEntry(Key);
		const ashlar::Element* Element = Entry && Entry->Snapshot ? Entry->Snapshot->element.asElementPtr() : nullptr;
		if (Element && Element->statementId == StatementId)
		{
			return Key;
		}
	}
	return std::string();
}

TArray<FAshlarViewInfo> FAshlarReconciler::Describe() const
{
	TArray<FAshlarViewInfo> Out;
	Out.Reserve(static_cast<int32>(Order.size()));
	for (const std::string& Key : Order)
	{
		const FEntry* Entry = FindEntry(Key);
		if (!Entry)
		{
			continue;
		}
		FAshlarViewInfo& Info = Out.AddDefaulted_GetRef();
		Info.Key = Key;
		Info.Type = Entry->Type;
		Info.bData = Entry->Kind == EAshlarViewKind::Data;
		if (Entry->Snapshot)
		{
			Info.ChildKeys = Entry->Snapshot->childKeys;
		}
	}
	return Out;
}

int32 FAshlarReconciler::Num() const
{
	return static_cast<int32>(Entries.size());
}
