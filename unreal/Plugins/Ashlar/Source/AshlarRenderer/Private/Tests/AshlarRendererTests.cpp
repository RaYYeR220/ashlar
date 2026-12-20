// Renderer tests: coverage of the standard libraries, the streaming-quality harness, the caret
// test, the Level 2 conformance interactions through real widgets, validation, error boundary,
// unknown components and keyed moves. The coverage and streaming tests write results/*.json.

#include "AshlarComponentRegistry.h"
#include "AshlarLang.h"
#include "AshlarNode.h"
#include "AshlarReconciler.h"
#include "AshlarViewContext.h"
#include "Dom/JsonObject.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Input/HittestGrid.h"
#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "SAshlarNodeHost.h"
#include "SAshlarSurface.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AshlarRendererTestUtils.h"
#include "Rendering/DrawElements.h"
#include "Types/PaintArgs.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#include <ashlar/authoring.h>
#include <ashlar/json.h>
#include <ashlar/runtime.h>
#include <ashlar/tools.h>

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS

using namespace AshlarTestUtils;

namespace AshlarRendererTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	const TCHAR* ChatSpec = TEXT("spec/libraries/openui-chat.spec.json");
	const TCHAR* PlaygroundSpec = TEXT("spec/libraries/openui-playground.spec.json");

	TSharedPtr<FJsonObject> ReadJsonFile(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Object;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Object);
		}
		return Object;
	}

	/** Statement key of `Id` in a surface (statement-backed nodes). */
	std::string KeyOf(const TSharedRef<SAshlarSurface>& Surface, const FString& Id)
	{
		return Surface->GetReconciler().FindStatementKey(AshlarLang::ToUtf8(Id));
	}

	/** Clicks the first Slate button inside a node's widget, as a user would. */
	bool ClickNode(const TSharedRef<SAshlarSurface>& Surface, const std::string& Key)
	{
		const TSharedPtr<SWidget> Host = Surface->FindNodeWidget(Key);
		const TSharedPtr<SWidget> Button = Host.IsValid() ? FindWidgetOfType(Host.ToSharedRef(), FName("SButton")) : nullptr;
		if (!Button.IsValid())
		{
			return false;
		}
		StaticCastSharedPtr<SButton>(Button)->SimulateClick();
		return true;
	}

	/** Replaces the text of the first text input inside a node's widget, as typing does. */
	bool TypeInto(const TSharedRef<SAshlarSurface>& Surface, const std::string& Key, const FString& Text)
	{
		const TSharedPtr<SWidget> Host = Surface->FindNodeWidget(Key);
		const TSharedPtr<SWidget> Input = Host.IsValid() ? FindWidgetOfType(Host.ToSharedRef(), FName("SAshlarTextInput")) : nullptr;
		if (!Input.IsValid())
		{
			return false;
		}
		const TSharedRef<SAshlarEditableText> Editable = StaticCastSharedPtr<SAshlarTextInput>(Input)->GetEditableText();
		Editable->SelectAllText();
		Editable->TypeAtCaret(Text);
		return true;
	}

	/** Whether every key of `Expected` is in `Actual` with an equal value. */
	bool Subset(const ashlar::Value& Expected, const ashlar::Value& Actual)
	{
		const ashlar::Object* E = Expected.asObjectPtr();
		const ashlar::Object* A = Actual.asObjectPtr();
		if (!E || !A)
		{
			return Expected == Actual;
		}
		for (const auto& [Key, Value] : *E)
		{
			const ashlar::Value* Other = A->find(Key);
			// An expected null also matches an absent field (formName outside a form).
			if (!Other ? !Value.isNullish() : !(*Other == Value))
			{
				return false;
			}
		}
		return true;
	}

	double Percentile(TArray<double> Values, double P)
	{
		if (Values.Num() == 0)
		{
			return 0.0;
		}
		Values.Sort();
		const int32 Index = FMath::Clamp(static_cast<int32>(FMath::CeilToDouble(P * Values.Num())) - 1, 0, Values.Num() - 1);
		return Values[Index];
	}
}

using namespace AshlarRendererTests;

// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererLibrariesTest, "Ashlar.Renderer.LibrariesInSync", AshlarRendererTests::TestFlags)
bool FAshlarRendererLibrariesTest::RunTest(const FString&)
{
	for (const EAshlarLibrary Library : { EAshlarLibrary::Chat, EAshlarLibrary::Playground })
	{
		FString Bundled, Spec;
		const FString BundledPath = AshlarLibraries::SpecPath(Library);
		const FString SpecPath = RepoDir() / (Library == EAshlarLibrary::Chat ? ChatSpec : PlaygroundSpec);
		TestTrue(TEXT("bundled library loads"), AshlarLibraries::Get(Library) != nullptr);
		if (FFileHelper::LoadFileToString(Bundled, *BundledPath) && FFileHelper::LoadFileToString(Spec, *SpecPath))
		{
			TestTrue(FString::Printf(TEXT("%s matches spec/libraries"), *BundledPath), Bundled.Equals(Spec, ESearchCase::CaseSensitive));
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Coverage: every component of both libraries, the props its view reads while rendering the
// kitchen-sink programs, and the enum values those programs exercise.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererCoverageTest, "Ashlar.Renderer.Coverage", AshlarRendererTests::TestFlags)
bool FAshlarRendererCoverageTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	const TSharedRef<FAshlarComponentRegistry> Registry = FAshlarComponentRegistry::CreateStandard();

	struct FSpecInfo
	{
		TArray<FString> Libraries;
		TArray<FString> Props;
		TMap<FString, TArray<FString>> Enums;
	};
	TMap<FString, FSpecInfo> Components;
	for (const TCHAR* Spec : { ChatSpec, PlaygroundSpec })
	{
		const TSharedPtr<FJsonObject> Json = ReadJsonFile(RepoDir() / Spec);
		if (!TestTrue(FString::Printf(TEXT("read %s"), Spec), Json.IsValid()))
		{
			return false;
		}
		const FString LibraryName = FString(Spec).Contains(TEXT("chat")) ? TEXT("openui-chat") : TEXT("openui-playground");
		const TSharedPtr<FJsonObject> Defs = Json->GetObjectField(TEXT("schema"))->GetObjectField(TEXT("$defs"));
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Component : Json->GetObjectField(TEXT("components"))->Values)
		{
			FSpecInfo& Info = Components.FindOrAdd(Component.Key);
			Info.Libraries.AddUnique(LibraryName);
			const TSharedPtr<FJsonObject>* Def = nullptr;
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (!Defs->TryGetObjectField(Component.Key, Def) || !(*Def)->TryGetObjectField(TEXT("properties"), Properties))
			{
				continue;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Prop : (*Properties)->Values)
			{
				Info.Props.AddUnique(Prop.Key);
				const TSharedPtr<FJsonObject> Schema = Prop.Value->AsObject();
				const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
				if (Schema.IsValid() && Schema->TryGetArrayField(TEXT("enum"), Values))
				{
					TArray<FString>& Enum = Info.Enums.FindOrAdd(Prop.Key);
					for (const TSharedPtr<FJsonValue>& Value : *Values)
					{
						Enum.AddUnique(Value->AsString());
					}
				}
			}
		}
	}

	// Render every kitchen-sink program (finished) with prop-read tracking, and collect the enum
	// values their trees use.
	TMap<FString, TSet<FString>> EnumValuesUsed;
	TSet<FString> TypesRendered;
	AshlarPropReads::Reset();
	AshlarPropReads::Enable(true);
	for (const FProgram& Program : KitchenSinks())
	{
		if (!Program.Name.EndsWith(TEXT("/tokens")))
		{
			continue;
		}
		const TSharedRef<SAshlarSurface> Surface = MakeSurface(LibraryAt(Program.LibrarySpec));
		Surface->SetProgram(Program.Source, false);
		Surface->Flush();
		TestEqual(FString::Printf(TEXT("%s renders without errors"), *Program.Name), Surface->GetErrors().Num(), 0);
		for (const FAshlarError& Error : Surface->GetErrors())
		{
			AddError(FString::Printf(TEXT("%s: %s %s"), *Program.Name, *Error.Code, *Error.Message));
		}
		for (const ashlar::RenderNode& Node : Surface->GetRuntime()->tree().nodes)
		{
			const FString Type = AshlarLang::ToFString(Node.element->typeName);
			TypesRendered.Add(Type);
			const FSpecInfo* Info = Components.Find(Type);
			for (const auto& [Prop, Value] : Node.element->props)
			{
				const FString PropName = AshlarLang::ToFString(Prop);
				if (Info && Info->Enums.Contains(PropName) && Value.isString())
				{
					EnumValuesUsed.FindOrAdd(Type + TEXT(".") + PropName).Add(AshlarLang::ToFString(Value.asString()));
				}
			}
		}
	}
	AshlarPropReads::Enable(false);
	const TMap<FString, TSet<FString>>& Reads = AshlarPropReads::Get();

	static const TMap<FString, FString> Notes = {
		{ TEXT("IconButton"), TEXT("`action` is read when clicked; shape \"circle\" keeps the square radius") },
		{ TEXT("Button"), TEXT("`action` is read when clicked (validated first in a form when primary)") },
		{ TEXT("SnippetCardBlock"), TEXT("grid only, as in react-ui (layout is not read); responsive breakpoints are not applied") },
		{ TEXT("BarChart"), TEXT("stackGroups draws the grouped series as one stack, not one stack per group id") },
		{ TEXT("ImageGallery"), TEXT("first image large, then up to four thumbnails; Show All toggles the rest; a click opens a preview on the overlay layer") },
		{ TEXT("Slice"), TEXT("data only; the 0.20.7 schema gives it no slot outside Stack(any[]), where it draws nothing, as in react-ui") },
		{ TEXT("Callout"), TEXT("with a visible binding it dismisses itself after 3 s, as react-ui does") },
		{ TEXT("Input"), TEXT("stays editable while streaming (react-ui disables it); actions wait") },
		{ TEXT("CardBlocks"), TEXT("responsive breakpoints (2 columns under 768 px) are not applied; rows follow react-ui's row configuration") },
		{ TEXT("CardItems"), TEXT("data component: its block reads it; `id` goes into the click context, read when a card is clicked") },
		{ TEXT("Col"), TEXT("data component; `type` is not read, as in react-ui (cells are text, or the components they hold)") },
		{ TEXT("Separator"), TEXT("`decorative` only affects accessibility in react-ui") },
		{ TEXT("Slider"), TEXT("continuous and discrete share one track that snaps by `step`; react-ui adds number inputs or selects in the header") },
		{ TEXT("Point"), TEXT("data component; `z` (bubble size) is not drawn") },
		{ TEXT("IconText"), TEXT("`iconSize` is ignored, as in react-ui (the badge is always 36 px); filled and soft draw as neutral, as in react-ui") },
		{ TEXT("Text"), TEXT("`variant` number uses the same Inter styles as text, as in react-ui") },
		{ TEXT("BoldText"), TEXT("`variant` number uses the same Inter styles as text, as in react-ui") },
	};

	TArray<FString> Names;
	Components.GetKeys(Names);
	Names.Sort();
	int32 Handled = 0;
	int32 PropsTotal = 0;
	int32 PropsRead = 0;
	int32 EnumTotal = 0;
	int32 EnumUsed = 0;
	TArray<TSharedPtr<FJsonValue>> Entries;
	for (const FString& Name : Names)
	{
		const FSpecInfo& Info = Components[Name];
		const FAshlarComponentEntry* Entry = Registry->Find(AshlarLang::ToUtf8(Name));
		const bool bData = Entry && Entry->Kind == EAshlarViewKind::Data;
		const bool bRendered = Entry != nullptr;
		Handled += bRendered ? 1 : 0;
		TestTrue(FString::Printf(TEXT("%s has a view"), *Name), bRendered);

		const TSet<FString>* Read = Reads.Find(Name);
		TArray<TSharedPtr<FJsonValue>> ReadProps, Unread;
		for (const FString& Prop : Info.Props)
		{
			(Read && Read->Contains(Prop) ? ReadProps : Unread).Add(MakeShared<FJsonValueString>(Prop));
		}
		PropsTotal += Info.Props.Num();
		PropsRead += ReadProps.Num();

		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("name"), Name);
		TArray<TSharedPtr<FJsonValue>> Libraries;
		for (const FString& Library : Info.Libraries)
		{
			Libraries.Add(MakeShared<FJsonValueString>(Library));
		}
		Out->SetArrayField(TEXT("libraries"), Libraries);
		Out->SetBoolField(TEXT("renderedNatively"), bRendered);
		Out->SetBoolField(TEXT("dataOnly"), bData);
		Out->SetBoolField(TEXT("inKitchenSinks"), TypesRendered.Contains(Name));
		Out->SetNumberField(TEXT("propsHandled"), ReadProps.Num());
		Out->SetNumberField(TEXT("propsTotal"), Info.Props.Num());
		Out->SetArrayField(TEXT("propsRead"), ReadProps);
		Out->SetArrayField(TEXT("propsNotExercised"), Unread);

		TSharedRef<FJsonObject> EnumsOut = MakeShared<FJsonObject>();
		for (const TPair<FString, TArray<FString>>& Enum : Info.Enums)
		{
			const TSet<FString>* Used = EnumValuesUsed.Find(Name + TEXT(".") + Enum.Key);
			TArray<TSharedPtr<FJsonValue>> Missing;
			for (const FString& Value : Enum.Value)
			{
				++EnumTotal;
				if (Used && Used->Contains(Value))
				{
					++EnumUsed;
				}
				else
				{
					Missing.Add(MakeShared<FJsonValueString>(Value));
				}
			}
			TSharedRef<FJsonObject> EnumOut = MakeShared<FJsonObject>();
			EnumOut->SetNumberField(TEXT("values"), Enum.Value.Num());
			EnumOut->SetArrayField(TEXT("notUsed"), Missing);
			EnumsOut->SetObjectField(Enum.Key, EnumOut);
		}
		Out->SetObjectField(TEXT("enums"), EnumsOut);
		const FString* Note = Notes.Find(Name);
		if (!Note && Name.EndsWith(TEXT("CardBlock")))
		{
			Note = Notes.Find(TEXT("CardBlocks"));
		}
		if (!Note && Name.EndsWith(TEXT("CardItem")))
		{
			Note = Notes.Find(TEXT("CardItems"));
		}
		Out->SetStringField(TEXT("notes"), Note ? *Note : (bData ? TEXT("data component: its parent reads it") : FString()));
		Entries.Add(MakeShared<FJsonValueObject>(Out));
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("libraries"), TEXT("openui-chat (react-ui 0.20.7) + openui-playground"));
	Root->SetNumberField(TEXT("components"), Names.Num());
	Root->SetNumberField(TEXT("renderedNatively"), Handled);
	Root->SetNumberField(TEXT("inKitchenSinks"), TypesRendered.Num());
	Root->SetNumberField(TEXT("propsTotal"), PropsTotal);
	Root->SetNumberField(TEXT("propsReadWhileRendering"), PropsRead);
	Root->SetNumberField(TEXT("enumValuesTotal"), EnumTotal);
	Root->SetNumberField(TEXT("enumValuesExercised"), EnumUsed);
	Root->SetStringField(TEXT("method"), TEXT("propsRead lists the props each view actually read (FAshlarProps reads recorded) while rendering unreal/AshlarDemo/Programs/*.oui; enums list values used by those programs"));
	Root->SetArrayField(TEXT("items"), Entries);
	TestTrue(TEXT("coverage.json written"), WriteJson(ResultsPath(TEXT("coverage.json")), Root));
	TestEqual(TEXT("every component has a view"), Handled, Names.Num());
	AddInfo(FString::Printf(TEXT("Coverage: %d/%d components, %d/%d props read, %d/%d enum values"), Handled, Names.Num(), PropsRead, PropsTotal, EnumUsed, EnumTotal));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Streaming quality: every program streamed chunk by chunk must never recreate a view and must
// end with the same widget tree as rendering the whole text at once.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererStreamingTest, "Ashlar.Renderer.Streaming", AshlarRendererTests::TestFlags)
bool FAshlarRendererStreamingTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}

	struct FGroup
	{
		FString Name;
		TArray<FProgram> Programs;
	};
	// The editor's home screen probes the network on a timer; while a long test holds the game
	// thread, the probe's 3 s timeout lapses and is logged as a warning that is not this test's.
	AddExpectedMessagePlain(TEXT("generate_204"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	TArray<FGroup> Groups = { { TEXT("kitchenSinks"), KitchenSinks() }, { TEXT("modelReplays"), Replays() }, { TEXT("referenceSample"), SampleCorpus() } };

	FAshlarReconcileStats Totals;
	TArray<double> ReconcileMicros, RuntimeMicros;
	int32 Programs = 0, Chunks = 0, Mismatches = 0, Unplaced = 0, Skipped = 0, CoreDifferences = 0;
	TArray<TSharedPtr<FJsonValue>> GroupsOut, Failures, CoreDifferenceIds;
	for (const FGroup& Group : Groups)
	{
		FAshlarReconcileStats GroupStats;
		int32 GroupPrograms = 0, GroupChunks = 0, GroupMismatches = 0;
		for (const FProgram& Program : Group.Programs)
		{
			const std::shared_ptr<const ashlar::Library> Library = LibraryAt(Program.LibrarySpec);
			if (!Library)
			{
				++Skipped;
				continue;
			}
			const TSharedRef<SAshlarSurface> Streamed = MakeSurface(Library);
			for (const FString& Chunk : Program.Chunks)
			{
				Streamed->AppendChunk(Chunk);
				Streamed->Flush();
				ReconcileMicros.Add(Streamed->GetLastReconcileSeconds() * 1e6);
				RuntimeMicros.Add(Streamed->GetLastRuntimeSeconds() * 1e6);
			}
			Streamed->EndStream();
			Streamed->Flush();

			const TSharedRef<SAshlarSurface> Batch = MakeSurface(Library);
			Batch->SetProgram(Program.Source, false);
			Batch->Flush();

			// Logical tree: key, component and child keys of every node.
			const TArray<FAshlarViewInfo> A = Streamed->GetReconciler().Describe();
			const TArray<FAshlarViewInfo> B = Batch->GetReconciler().Describe();
			bool bSame = A.Num() == B.Num();
			for (int32 Index = 0; bSame && Index < A.Num(); ++Index)
			{
				bSame = A[Index].Key == B[Index].Key && A[Index].Type == B[Index].Type && A[Index].ChildKeys == B[Index].ChildKeys;
			}
			// Slate tree: every node host, its host parent and its order.
			const TArray<FHostEntry> SlateA = HostTree(Streamed);
			const TArray<FHostEntry> SlateB = HostTree(Batch);
			bSame = bSame && SlateA == SlateB;

			// When the language core itself ends a stream with a different tree than a batch parse
			// (inline call ids in a pending statement, a known lang-core deviation), the widgets
			// follow the core; that is recorded separately and is not a renderer mismatch.
			const ashlar::RenderTree& CoreA = Streamed->GetRuntime()->tree();
			const ashlar::RenderTree& CoreB = Batch->GetRuntime()->tree();
			bool bCoreSame = CoreA.nodes.size() == CoreB.nodes.size();
			for (size_t Index = 0; bCoreSame && Index < CoreA.nodes.size(); ++Index)
			{
				bCoreSame = CoreA.nodes[Index].key == CoreB.nodes[Index].key && CoreA.nodes[Index].element->typeName == CoreB.nodes[Index].element->typeName;
			}
			if (!bCoreSame)
			{
				++CoreDifferences;
				CoreDifferenceIds.Add(MakeShared<FJsonValueString>(Program.Name));
				GroupStats += Streamed->GetReconciler().GetTotals();
				++GroupPrograms;
				GroupChunks += Program.Chunks.Num();
				continue;
			}

			// Every view's widget must be on screen somewhere (or deliberately off-page).
			TSet<FString> Placed;
			for (const FHostEntry& Entry : SlateA)
			{
				Placed.Add(Entry.Key);
			}
			int32 ProgramUnplaced = 0;
			for (const FAshlarViewInfo& View : A)
			{
				ProgramUnplaced += !View.bData && !Placed.Contains(AshlarLang::ToFString(View.Key)) ? 1 : 0;
			}
			Unplaced += ProgramUnplaced;

			const FAshlarReconcileStats& Stats = Streamed->GetReconciler().GetTotals();
			GroupStats += Stats;
			GroupStats.Nodes += Stats.Nodes;
			++GroupPrograms;
			GroupChunks += Program.Chunks.Num();
			if (!bSame || Stats.Recreated > 0)
			{
				++GroupMismatches;
				TSharedRef<FJsonObject> Failure = MakeShared<FJsonObject>();
				for (int32 Index = 0; Index < FMath::Max(A.Num(), B.Num()); ++Index)
				{
					const bool bDiffer = !A.IsValidIndex(Index) || !B.IsValidIndex(Index) || A[Index].Key != B[Index].Key
						|| A[Index].Type != B[Index].Type || A[Index].ChildKeys != B[Index].ChildKeys;
					if (bDiffer)
					{
						Failure->SetStringField(TEXT("firstNodeStreamed"), A.IsValidIndex(Index) ? AshlarLang::ToFString(A[Index].Key) + TEXT(" ") + A[Index].Type : FString());
						Failure->SetStringField(TEXT("firstNodeBatch"), B.IsValidIndex(Index) ? AshlarLang::ToFString(B[Index].Key) + TEXT(" ") + B[Index].Type : FString());
						break;
					}
				}
				for (int32 Index = 0; Index < FMath::Max(SlateA.Num(), SlateB.Num()); ++Index)
				{
					if (!SlateA.IsValidIndex(Index) || !SlateB.IsValidIndex(Index) || !(SlateA[Index] == SlateB[Index]))
					{
						auto Describe = [](const TArray<FHostEntry>& Tree, int32 At)
						{
							return Tree.IsValidIndex(At) ? FString::Printf(TEXT("%s %s under %s #%d"), *Tree[At].Key, *Tree[At].Type, *Tree[At].Parent, Tree[At].Order) : FString();
						};
						Failure->SetStringField(TEXT("firstHostStreamed"), Describe(SlateA, Index));
						Failure->SetStringField(TEXT("firstHostBatch"), Describe(SlateB, Index));
						break;
					}
				}
				Failure->SetStringField(TEXT("program"), Program.Name);
				Failure->SetBoolField(TEXT("treesEqual"), bSame);
				Failure->SetNumberField(TEXT("recreated"), Stats.Recreated);
				Failure->SetNumberField(TEXT("viewsStreamed"), A.Num());
				Failure->SetNumberField(TEXT("viewsBatch"), B.Num());
				Failures.Add(MakeShared<FJsonValueObject>(Failure));
				AddError(FString::Printf(TEXT("%s: trees equal %d, recreated %d"), *Program.Name, bSame ? 1 : 0, Stats.Recreated));
			}
		}

		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("group"), Group.Name);
		Out->SetNumberField(TEXT("programs"), GroupPrograms);
		Out->SetNumberField(TEXT("chunks"), GroupChunks);
		Out->SetNumberField(TEXT("created"), GroupStats.Created);
		Out->SetNumberField(TEXT("updated"), GroupStats.Updated);
		Out->SetNumberField(TEXT("reslotted"), GroupStats.Reslotted);
		Out->SetNumberField(TEXT("destroyed"), GroupStats.Destroyed);
		Out->SetNumberField(TEXT("moved"), GroupStats.Moved);
		Out->SetNumberField(TEXT("revived"), GroupStats.Revived);
		Out->SetNumberField(TEXT("replaced"), GroupStats.Replaced);
		Out->SetNumberField(TEXT("recreated"), GroupStats.Recreated);
		Out->SetNumberField(TEXT("mismatches"), GroupMismatches);
		GroupsOut.Add(MakeShared<FJsonValueObject>(Out));

		Totals.Created += GroupStats.Created;
		Totals.Updated += GroupStats.Updated;
		Totals.Reslotted += GroupStats.Reslotted;
		Totals.Destroyed += GroupStats.Destroyed;
		Totals.Moved += GroupStats.Moved;
		Totals.Revived += GroupStats.Revived;
		Totals.Replaced += GroupStats.Replaced;
		Totals.Recreated += GroupStats.Recreated;
		Programs += GroupPrograms;
		Chunks += GroupChunks;
		Mismatches += GroupMismatches;
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("method"), TEXT("Each program is streamed chunk by chunk into an SAshlarSurface (render + reconcile after every chunk), then ended, and compared with a surface that rendered the whole text at once: the reconciler's tree (key, component, child keys per node) and the Slate tree of node hosts (key, component, host parent, order) must be equal, and no key may get a second view. Kitchen sinks stream in two chunkings (2-7 character tokens, and line by line), model replays with their recorded chunks, the reference sample with its corpus chunks."));
	Root->SetNumberField(TEXT("programs"), Programs);
	Root->SetNumberField(TEXT("chunks"), Chunks);
	Root->SetNumberField(TEXT("widgetsCreated"), Totals.Created);
	Root->SetNumberField(TEXT("updates"), Totals.Updated);
	Root->SetNumberField(TEXT("reslots"), Totals.Reslotted);
	Root->SetNumberField(TEXT("destroyed"), Totals.Destroyed);
	Root->SetNumberField(TEXT("moved"), Totals.Moved);
	Root->SetNumberField(TEXT("revived"), Totals.Revived);
	Root->SetNumberField(TEXT("replaced"), Totals.Replaced);
	Root->SetNumberField(TEXT("recreations"), Totals.Recreated);
	Root->SetNumberField(TEXT("mismatches"), Mismatches);
	Root->SetNumberField(TEXT("unplacedWidgets"), Unplaced);
	Root->SetNumberField(TEXT("skippedPrograms"), Skipped);
	Root->SetNumberField(TEXT("coreStreamBatchDifferences"), CoreDifferences);
	Root->SetArrayField(TEXT("coreStreamBatchDifferenceIds"), CoreDifferenceIds);
	TSharedRef<FJsonObject> Timing = MakeShared<FJsonObject>();
	Timing->SetNumberField(TEXT("reconcileMedianMicros"), Percentile(ReconcileMicros, 0.5));
	Timing->SetNumberField(TEXT("reconcileP99Micros"), Percentile(ReconcileMicros, 0.99));
	Timing->SetNumberField(TEXT("runtimeMedianMicros"), Percentile(RuntimeMicros, 0.5));
	Timing->SetNumberField(TEXT("runtimeP99Micros"), Percentile(RuntimeMicros, 0.99));
	Timing->SetStringField(TEXT("build"), TEXT("Development editor, headless (-nullrhi), one sample per chunk"));
	Root->SetObjectField(TEXT("timing"), Timing);
	Root->SetArrayField(TEXT("groups"), GroupsOut);
	Root->SetArrayField(TEXT("failures"), Failures);
	TestTrue(TEXT("streaming.json written"), WriteJson(ResultsPath(TEXT("streaming.json")), Root));
	TestEqual(TEXT("no view is ever recreated"), Totals.Recreated, 0);
	TestEqual(TEXT("streamed equals batch"), Mismatches, 0);
	AddInfo(FString::Printf(TEXT("Streaming: %d programs, %d chunks, %d created, %d recreated, %d mismatches, reconcile median %.1f us p99 %.1f us"),
		Programs, Chunks, Totals.Created, Totals.Recreated, Mismatches, Percentile(ReconcileMicros, 0.5), Percentile(ReconcileMicros, 0.99)));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The caret test: a user types into a field while the rest of the answer streams in.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererCaretTest, "Ashlar.Renderer.CaretSurvivesStreaming", AshlarRendererTests::TestFlags)
bool FAshlarRendererCaretTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	const FString Before =
		TEXT("root = Card([header, form, chart, notes])\n")
		TEXT("header = CardHeader(\"Beta signup\", \"Step 1 of 2\")\n")
		TEXT("form = Form(\"beta\", buttons, [nameField, emailField])\n")
		TEXT("buttons = Buttons([Button(\"Join\", @ToAssistant(\"Join\"), \"primary\")])\n")
		TEXT("nameField = FormControl(\"Display name\", Input(\"name\", \"Ada\", \"text\", {required: true}))\n");
	const FString After =
		TEXT("emailField = FormControl(\"Email\", Input(\"email\", \"you@example.com\", \"email\", {email: true}), \"We send the key here\")\n")
		TEXT("chart = BarChart([\"Mon\", \"Tue\", \"Wed\"], [Series(\"Signups\", [120, 340, 510])], \"grouped\")\n")
		TEXT("notes = TextContent(\"Thanks for helping us test **Lanternfall**. Builds go out every Friday; the second wave opens in December.\", \"small\")\n")
		TEXT("header = CardHeader(\"Beta signup\", \"Step 1 of 2 · about a minute\")\n");

	const TSharedRef<SAshlarSurface> Surface = MakeSurface(AshlarLibraries::Get(EAshlarLibrary::Chat));
	for (const FString& Line : { Before })
	{
		Surface->AppendChunk(Line);
		Surface->Flush();
	}

	// Find the name field's widget and put it in a window so it can hold keyboard focus.
	FString InputKey;
	for (const FAshlarViewInfo& View : Surface->GetReconciler().Describe())
	{
		if (View.Type == TEXT("Input"))
		{
			InputKey = AshlarLang::ToFString(View.Key);
			break;
		}
	}
	const TSharedPtr<SWidget> Host = Surface->FindNodeWidget(AshlarLang::ToUtf8(InputKey));
	const TSharedPtr<SWidget> Found = Host.IsValid() ? FindWidgetOfType(Host.ToSharedRef(), FName("SAshlarTextInput")) : nullptr;
	if (!TestTrue(TEXT("the input exists mid-stream"), Found.IsValid()))
	{
		return false;
	}
	const TSharedRef<SAshlarTextInput> Input = StaticCastSharedRef<SAshlarTextInput>(Found.ToSharedRef());
	const TSharedRef<SAshlarEditableText> Editable = Input->GetEditableText();

	const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(1200, 900)).Title(INVTEXT("Ashlar caret test"))[Surface];
	FSlateApplication::Get().AddWindow(Window, true);
	FSlateApplication::Get().SetKeyboardFocus(Editable, EFocusCause::SetDirectly);
	const bool bFocusable = Editable->HasKeyboardFocus();
	if (!bFocusable)
	{
		AddWarning(TEXT("Keyboard focus is not available in this session; focus is not checked."));
	}

	Editable->TypeAtCaret(TEXT("Mika"));
	Editable->GoTo(FTextLocation(0, 2));
	Editable->TypeAtCaret(TEXT("-"));
	const FTextLocation Caret = Editable->GetCaretLocation();
	TestEqual(TEXT("typed text"), Input->GetValue(), TEXT("Mi-ka"));

	// Stream the rest a few characters at a time: siblings arrive, the Card and the Form re-slot,
	// a chart and a long text grow, and the header is redefined.
	int32 Index = 0;
	while (Index < After.Len())
	{
		const int32 Length = FMath::Min(5, After.Len() - Index);
		Surface->AppendChunk(After.Mid(Index, Length));
		Surface->Flush();
		Index += Length;
	}
	Surface->EndStream();
	Surface->Flush();

	const TSharedPtr<SWidget> HostAfter = Surface->FindNodeWidget(AshlarLang::ToUtf8(InputKey));
	const TSharedPtr<SWidget> InputAfter = HostAfter.IsValid() ? FindWidgetOfType(HostAfter.ToSharedRef(), FName("SAshlarTextInput")) : nullptr;
	TestTrue(TEXT("same input widget instance"), InputAfter == StaticCastSharedRef<SWidget>(Input));
	TestTrue(TEXT("same host widget instance"), HostAfter == Host);
	TestEqual(TEXT("text kept"), Input->GetValue(), TEXT("Mi-ka"));
	TestTrue(TEXT("caret kept"), Input->GetCaretLocation() == Caret);
	if (bFocusable)
	{
		TestTrue(TEXT("keyboard focus kept"), Editable->HasKeyboardFocus());
	}
	const ashlar::Value Stored = Surface->GetRuntime()->fieldValue(std::string("beta"), "name");
	TestEqual(TEXT("form state holds the typed text"), AshlarValue::ToString(&Stored), TEXT("Mi-ka"));
	TestEqual(TEXT("no view recreated"), Surface->GetReconciler().GetTotals().Recreated, 0);

	FSlateApplication::Get().RequestDestroyWindow(Window);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Text stays inside its cards while a program streams: every chunk is followed by one real
// Slate frame (prepass, then paint, as FSlateApplication draws a window), and every text block
// as that frame painted it must lie inside each bordered panel around it (cards, option cards,
// callouts, chips). A text block's painted extent is its arranged box, grown to the height of
// its text laid out at the width it was painted at: wrapped text measured before its width
// was known paints more lines than its box holds.

namespace AshlarRendererTests
{
	struct FPaintedText
	{
		TSharedRef<SWidget> Widget;
		FGeometry Geometry;
		/** What clipping ancestors leave visible. */
		FSlateRect Clip;
		/** The bordered panels around the text, outermost first, and their types. */
		TArray<FSlateRect> Panels;
		TArray<FString> PanelPath;
	};

	bool IsTextWidget(const FName& Type)
	{
		static const TSet<FName> Types = { FName("STextBlock"), FName("SAshlarTextBlock"), FName("SAshlarWrapTextBlock"),
			FName("SRichTextBlock"), FName("SAshlarRichTextBlock") };
		return Types.Contains(Type);
	}

	/** Walks the arranged tree as paint arranges it and collects every text block with its panels. */
	void CollectTexts(const FArrangedWidget& Arranged, FSlateRect Clip, TArray<FSlateRect> Panels, TArray<FString> PanelPath,
		FString Host, TArray<FPaintedText>& Out)
	{
		const TSharedRef<SWidget>& Widget = Arranged.Widget;
		const FSlateRect Rect = Arranged.Geometry.GetLayoutBoundingRect();
		const FName Type = Widget->GetType();
		if (Widget->GetClipping() != EWidgetClipping::Inherit)
		{
			bool bOverlap = false;
			Clip = Clip.IntersectionWith(Rect, bOverlap);
			if (!bOverlap)
			{
				return;
			}
		}
		if (Type == FName("SAshlarNodeHost"))
		{
			Host = StaticCastSharedRef<SAshlarNodeHost>(Widget)->GetType();
		}
		if (Type == FName("SAshlarPanel"))
		{
			Panels.Add(Rect);
			PanelPath.Add(Host);
		}
		if (IsTextWidget(Type))
		{
			Out.Add({ Widget, Arranged.Geometry, Clip, Panels, PanelPath });
		}
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Arranged.Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			CollectTexts(Children[Index], Clip, Panels, PanelPath, Host, Out);
		}
	}

	/** One Slate frame of `Window`: the prepass, then paint, as FSlateApplication draws a window. */
	void DrawFrame(const TSharedRef<SVirtualWindow>& Window, FHittestGrid& Grid, const FVector2D& Size)
	{
		Window->SlatePrepass(1.f);
		const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
		FSlateWindowElementList Elements(Window);
		FPaintArgs Args(nullptr, Grid, FVector2D::ZeroVector, FSlateApplication::Get().GetCurrentTime(), 1.f / 60.f);
		Window->Paint(Args, Geometry, Geometry.GetLayoutBoundingRect(), Elements, 0, FWidgetStyle(), true);
	}

	/** Text blocks that the frame just drawn painted outside one of their panels. */
	int32 CountEscapes(const TSharedRef<SVirtualWindow>& Window, const FVector2D& Size, TArray<FString>* OutFirst)
	{
		const FGeometry Root = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
		TArray<FPaintedText> Texts;
		FArrangedChildren Children(EVisibility::Visible);
		Window->ArrangeChildren(Root, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			CollectTexts(Children[Index], Root.GetLayoutBoundingRect(), {}, {}, FString(), Texts);
		}

		constexpr float Tolerance = 1.f;
		int32 Escapes = 0;
		for (const FPaintedText& Text : Texts)
		{
			// Measuring after paint lays the text out at the width it was painted at.
			Text.Widget->SlatePrepass(1.f);
			const FVector2f Local = Text.Geometry.GetLocalSize();
			const float Height = FMath::Max(Local.Y, static_cast<float>(Text.Widget->GetDesiredSize().Y));
			bool bOverlap = false;
			const FSlateRect Painted = Text.Geometry.GetLayoutBoundingRect(FSlateRect(0.f, 0.f, Local.X, Height)).IntersectionWith(Text.Clip, bOverlap);
			if (!bOverlap || Painted.GetArea() <= 0.f)
			{
				continue;
			}
			for (int32 Index = 0; Index < Text.Panels.Num(); ++Index)
			{
				const FSlateRect& Panel = Text.Panels[Index];
				if (Painted.Left < Panel.Left - Tolerance || Painted.Top < Panel.Top - Tolerance
					|| Painted.Right > Panel.Right + Tolerance || Painted.Bottom > Panel.Bottom + Tolerance)
				{
					++Escapes;
					if (OutFirst && OutFirst->Num() < 12)
					{
						const FString Label = Text.Widget->GetType() == FName("SRichTextBlock") || Text.Widget->GetType() == FName("SAshlarRichTextBlock")
							? FString(TEXT("(rich text)")) : StaticCastSharedRef<STextBlock>(Text.Widget)->GetText().ToString().Left(48);
						OutFirst->Add(FString::Printf(TEXT("\"%s\" in a panel of %s: text %.0f,%.0f-%.0f,%.0f, panel %.0f,%.0f-%.0f,%.0f"),
							*Label, *Text.PanelPath[Index], Painted.Left, Painted.Top, Painted.Right, Painted.Bottom,
							Panel.Left, Panel.Top, Panel.Right, Panel.Bottom));
					}
					break;
				}
			}
		}
		return Escapes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererTextInCardsTest, "Ashlar.Renderer.TextStaysInCardsWhileStreaming", AshlarRendererTests::TestFlags)
bool FAshlarRendererTextInCardsTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}

	// The editor's home screen probes the network on a timer; while a long test holds the game
	// thread, the probe's 3 s timeout lapses and is logged as a warning that is not this test's.
	AddExpectedMessagePlain(TEXT("generate_204"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	// Painting the replays' emoji (not in Inter) makes Slate log its last-resort font fallback.
	AddExpectedMessagePlain(TEXT("Could not find Glyph Index"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	TArray<FProgram> Programs = Replays();
	for (const FProgram& Program : KitchenSinks())
	{
		Programs.Add(Program);
	}

	// The chat panel's answer width, and a stage-sized one where card blocks sit three to a row.
	int32 Frames = 0, FramesWithEscapes = 0, Escapes = 0;
	TArray<FString> Failures;
	TMap<FString, int32> FramesPerProgram;
	for (const float Width : { 560.f, 960.f })
	{
		const FVector2D Size(Width, 12000.f);
		for (const FProgram& Program : Programs)
		{
			const std::shared_ptr<const ashlar::Library> Library = LibraryAt(Program.LibrarySpec);
			if (!Library)
			{
				continue;
			}
			const TSharedRef<SAshlarSurface> Surface = MakeSurface(Library);
			const TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(Size);
			Window->SetContent(SNew(SBox).VAlign(VAlign_Top)[Surface]);
			FHittestGrid Grid;

			for (int32 Chunk = 0; Chunk <= Program.Chunks.Num(); ++Chunk)
			{
				if (Program.Chunks.IsValidIndex(Chunk))
				{
					Surface->AppendChunk(Program.Chunks[Chunk]);
				}
				else
				{
					Surface->EndStream();
				}
				Surface->Flush();
				DrawFrame(Window, Grid, Size);
				++Frames;

				// The first frame of each program and width that fails is reported in full.
				const FString Run = FString::Printf(TEXT("%s @%.0f"), *Program.Name, Width);
				const bool bFirst = !FramesPerProgram.Contains(Run);
				TArray<FString> First;
				const int32 Count = CountEscapes(Window, Size, bFirst ? &First : nullptr);
				if (Count > 0)
				{
					++FramesWithEscapes;
					++FramesPerProgram.FindOrAdd(Run);
					Escapes += Count;
					for (int32 Line = 0; Line < First.Num() && Line < 3; ++Line)
					{
						Failures.Add(FString::Printf(TEXT("%s chunk %d/%d: %s"), *Run, Chunk, Program.Chunks.Num(), *First[Line]));
					}
				}
			}
		}
	}

	for (const FString& Failure : Failures)
	{
		AddError(Failure);
	}
	for (const TPair<FString, int32>& Run : FramesPerProgram)
	{
		AddError(FString::Printf(TEXT("%s: %d frames with text outside a card"), *Run.Key, Run.Value));
	}
	TestEqual(TEXT("frames where text paints outside its card"), FramesWithEscapes, 0);
	AddInfo(FString::Printf(TEXT("Text in cards: %d programs, %d frames at 560 and 960 px, %d frames with text outside a card (%d texts)"),
		Programs.Num(), Frames, FramesWithEscapes, Escapes));
	return true;
}

// ---------------------------------------------------------------------------------------------
// The Level 2 conformance cases (interactions.json), replayed by clicking and typing into the
// widgets the renderer built.

namespace AshlarRendererTests
{
	/** A tool provider that records calls and answers from a table the test fills. */
	class FRecordingTools final : public ashlar::ToolProvider
	{
	public:
		ashlar::Object Results;
		ashlar::Array Calls;

		virtual void callTool(const std::string& Tool, const ashlar::Value& Args, ashlar::ToolCompletion Done) override
		{
			ashlar::Object Call;
			Call.set("tool", ashlar::Value(Tool));
			Call.set("args", Args);
			Calls.push_back(ashlar::Value(MoveTemp(Call)));
			if (const ashlar::Value* Result = Results.find(Tool))
			{
				Done(ashlar::ToolResult::ok(*Result));
				return;
			}
			ashlar::ToolResult Missing;
			Missing.status = ashlar::ToolResult::Status::NotFound;
			Done(Missing);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererInteractionsTest, "Ashlar.Renderer.FixtureInteractions", AshlarRendererTests::TestFlags)
bool FAshlarRendererInteractionsTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	const FString Fixtures = RepoDir() / TEXT("spec/fixtures/1.0");
	const std::shared_ptr<const ashlar::Library> Library = LibraryAt(TEXT("spec/fixtures/1.0/library.json"));
	if (!TestTrue(TEXT("fixture library loads"), Library != nullptr))
	{
		return false;
	}
	TArray<FString> Cases;
	IFileManager::Get().FindFilesRecursive(Cases, *Fixtures, TEXT("interactions.json"), true, false);
	Cases.Sort();
	int32 Passed = 0;
	for (const FString& CaseFile : Cases)
	{
		const FString Dir = FPaths::GetPath(CaseFile);
		const FString Name = Dir.RightChop(Fixtures.Len() + 1);
		FString Program, InteractionsText;
		if (!FFileHelper::LoadFileToString(Program, *(Dir / TEXT("input.oui"))) || !FFileHelper::LoadFileToString(InteractionsText, *CaseFile))
		{
			AddError(FString::Printf(TEXT("%s: cannot read the case"), *Name));
			continue;
		}
		Program.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		const std::optional<ashlar::Value> Spec = ashlar::json::parse(AshlarLang::ToUtf8(InteractionsText));
		const ashlar::Value* Steps = Spec ? Spec->find("interactions") : nullptr;
		const ashlar::Value* Expected = Spec ? Spec->find("expected") : nullptr;
		if (!Steps || !Expected)
		{
			AddError(FString::Printf(TEXT("%s: malformed interactions.json"), *Name));
			continue;
		}

		const TSharedRef<FRecordingTools> Tools = MakeShared<FRecordingTools>();
		const TSharedRef<SAshlarSurface> Surface = MakeSurface(Library, Tools);
		TArray<ashlar::Value> Events;
		Surface->SetOnHostEvent(FOnAshlarHostEvent::CreateLambda([&Events](const FAshlarHostEvent& Event)
		{
			if (std::optional<ashlar::Value> Parsed = ashlar::json::parse(AshlarLang::ToUtf8(Event.Json)))
			{
				Events.Add(*Parsed);
			}
		}));

		// Tool results given before the first user interaction apply before the program mounts.
		bool bMounted = false;
		bool bOk = true;
		const ashlar::Array* StepList = Steps->asArrayPtr();
		for (size_t Step = 0; StepList && Step <= StepList->size(); ++Step)
		{
			const ashlar::Value* Item = Step < StepList->size() ? &(*StepList)[Step] : nullptr;
			const ashlar::Value* Tool = Item ? Item->find("tool") : nullptr;
			if (Tool && Tool->isString())
			{
				const ashlar::Value* Result = Item->find("result");
				Tools->Results.set(Tool->asString(), Result ? *Result : ashlar::Value());
				continue;
			}
			if (!bMounted)
			{
				Surface->SetProgram(Program, false);
				Surface->Flush();
				bMounted = true;
			}
			if (!Item)
			{
				break;
			}
			if (const ashlar::Value* Click = Item->find("click"))
			{
				bOk &= TestTrue(FString::Printf(TEXT("%s: click %s"), *Name, *AshlarValue::ToString(Click)),
					ClickNode(Surface, KeyOf(Surface, AshlarValue::ToString(Click))));
			}
			else if (const ashlar::Value* Type = Item->find("type"))
			{
				const ashlar::Array* Pair = Type->asArrayPtr();
				if (Pair && Pair->size() == 2)
				{
					bOk &= TestTrue(FString::Printf(TEXT("%s: type into %s"), *Name, *AshlarValue::ToString(&(*Pair)[0])),
						TypeInto(Surface, KeyOf(Surface, AshlarValue::ToString(&(*Pair)[0])), AshlarValue::ToString(&(*Pair)[1])));
				}
			}
			Surface->Flush();
		}

		// Events, in order, each matching the expected fields.
		const ashlar::Array* ExpectedEvents = Expected->find("events") ? Expected->find("events")->asArrayPtr() : nullptr;
		if (ExpectedEvents)
		{
			bOk &= TestEqual(FString::Printf(TEXT("%s: event count"), *Name), Events.Num(), static_cast<int32>(ExpectedEvents->size()));
			for (int32 Index = 0; Index < Events.Num() && Index < static_cast<int32>(ExpectedEvents->size()); ++Index)
			{
				bOk &= TestTrue(FString::Printf(TEXT("%s: event %d matches"), *Name, Index), Subset((*ExpectedEvents)[static_cast<size_t>(Index)], Events[Index]));
			}
		}
		if (const ashlar::Value* State = Expected->find("state"))
		{
			bOk &= TestTrue(FString::Printf(TEXT("%s: state"), *Name), Subset(*State, ashlar::Value(Surface->GetRuntime()->store().snapshot())));
		}
		if (const ashlar::Value* ToolCalls = Expected->find("toolCalls"))
		{
			const ashlar::Array* Wanted = ToolCalls->asArrayPtr();
			bool bCalls = Wanted && Wanted->size() <= Tools->Calls.size();
			for (size_t Index = 0; bCalls && Index < Wanted->size(); ++Index)
			{
				bCalls = Subset((*Wanted)[Index], Tools->Calls[Index]);
			}
			bOk &= TestTrue(FString::Printf(TEXT("%s: tool calls"), *Name), bCalls);
		}
		Passed += bOk ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("Level 2 interactions through widgets: %d/%d"), Passed, Cases.Num()));
	TestEqual(TEXT("all interaction cases pass"), Passed, Cases.Num());
	TestTrue(TEXT("interaction cases found"), Cases.Num() >= 12);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Form validation through widgets: a primary button validates first; errors show under fields.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererValidationTest, "Ashlar.Renderer.FormValidation", AshlarRendererTests::TestFlags)
bool FAshlarRendererValidationTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	const FString Program =
		TEXT("root = Card([form])\n")
		TEXT("form = Form(\"signup\", buttons, [emailField])\n")
		TEXT("emailField = FormControl(\"Email\", emailInput, \"Work address\")\n")
		TEXT("emailInput = Input(\"email\", \"you@example.com\", \"email\", {required: true, email: true})\n")
		TEXT("buttons = Buttons([submit])\n")
		TEXT("submit = Button(\"Sign up\", @ToAssistant(\"Sign me up\"), \"primary\")\n");
	const TSharedRef<SAshlarSurface> Surface = MakeSurface(AshlarLibraries::Get(EAshlarLibrary::Chat));
	TArray<FAshlarHostEvent> Events;
	Surface->SetOnHostEvent(FOnAshlarHostEvent::CreateLambda([&Events](const FAshlarHostEvent& Event) { Events.Add(Event); }));
	Surface->SetProgram(Program, false);
	Surface->Flush();

	auto MessageOf = [&Surface]() -> FString
	{
		const std::string Key = Surface->GetReconciler().FindStatementKey("emailField");
		const TSharedPtr<SWidget> Host = Surface->FindNodeWidget(Key);
		FString Text;
		TFunction<void(const TSharedRef<SWidget>&)> Visit = [&](const TSharedRef<SWidget>& Widget)
		{
			const FName Type = Widget->GetType();
			if ((Type == FName("STextBlock") || Type == FName("SAshlarWrapTextBlock")) && Widget->GetVisibility() != EVisibility::Collapsed)
			{
				Text += StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() + TEXT("|");
			}
			FChildren* Children = Widget->GetAllChildren();
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				Visit(Children->GetChildAt(Index));
			}
		};
		if (Host.IsValid())
		{
			Visit(Host.ToSharedRef());
		}
		return Text;
	};

	TestTrue(TEXT("hint shown"), MessageOf().Contains(TEXT("Work address")));
	TestTrue(TEXT("required mark"), MessageOf().Contains(TEXT("Email *")));
	TestTrue(TEXT("click submit"), ClickNode(Surface, KeyOf(Surface, TEXT("submit"))));
	Surface->Flush();
	TestEqual(TEXT("invalid form sends nothing"), Events.Num(), 0);
	TestTrue(TEXT("required error shown"), MessageOf().Contains(TEXT("This field is required")));

	TestTrue(TEXT("type a bad email"), TypeInto(Surface, KeyOf(Surface, TEXT("emailInput")), TEXT("ada@")));
	Surface->Flush();
	TestTrue(TEXT("click submit again"), ClickNode(Surface, KeyOf(Surface, TEXT("submit"))));
	Surface->Flush();
	TestEqual(TEXT("still nothing sent"), Events.Num(), 0);
	TestTrue(TEXT("email error shown"), MessageOf().Contains(TEXT("Please enter a valid email")));

	TestTrue(TEXT("type a good email"), TypeInto(Surface, KeyOf(Surface, TEXT("emailInput")), TEXT("ada@example.com")));
	Surface->Flush();
	TestFalse(TEXT("typing clears the error"), MessageOf().Contains(TEXT("Please enter a valid email")));
	TestTrue(TEXT("click submit once more"), ClickNode(Surface, KeyOf(Surface, TEXT("submit"))));
	Surface->Flush();
	if (TestEqual(TEXT("valid form sends one event"), Events.Num(), 1))
	{
		TestEqual(TEXT("type"), Events[0].Type, TEXT("continue_conversation"));
		TestEqual(TEXT("message"), Events[0].HumanFriendlyMessage, TEXT("Sign me up"));
		TestEqual(TEXT("form name"), Events[0].FormName, TEXT("signup"));
		TestTrue(TEXT("form state carries the field"), Events[0].FormStateJson.Contains(TEXT("\"email\":{\"value\":\"ada@example.com\",\"componentType\":\"input\"}")));
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Error boundary, unknown components, keyed moves, bindings and a custom component.

namespace AshlarRendererTests
{
	/** A view that fails whenever its `fail` prop is true. */
	class FFaultyView : public IAshlarComponentView
	{
	public:
		virtual TSharedRef<SWidget> Create(const FAshlarNode& Node, FAshlarViewContext& Context) override
		{
			Text = SNew(STextBlock);
			Update(Node, Context);
			return Text.ToSharedRef();
		}

		virtual void Update(const FAshlarNode& Node, FAshlarViewContext& Context) override
		{
			if (Node.Props().Bool("fail", false))
			{
				Context.Fail(TEXT("the gauge has no range"));
				return;
			}
			Text->SetText(Node.Props().Text("label"));
		}

		TSharedPtr<STextBlock> Text;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererBoundaryTest, "Ashlar.Renderer.ErrorBoundaryAndCustomComponents", AshlarRendererTests::TestFlags)
bool FAshlarRendererBoundaryTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	using ashlar::Schema;
	auto Built = ashlar::LibraryBuilder()
		.component("Panel", "A column.", { { "children", Schema::array(Schema::unionOf({ Schema::component("Gauge"), Schema::component("Dial") })) } }, "Layout")
		.component("Gauge", "A gauge.", { { "label", Schema::string() }, { "fail", Schema::boolean().optional() } }, "Layout")
		.component("Dial", "A dial with no view.", { { "label", Schema::string() } }, "Layout")
		.root("Panel")
		.build();
	if (!TestTrue(TEXT("custom library builds"), Built.library != nullptr))
	{
		return false;
	}
	const std::shared_ptr<const ashlar::Library> Library = Built.library->toLibrary();

	const TSharedRef<FAshlarComponentRegistry> Registry = FAshlarComponentRegistry::CreateStandard();
	Registry->Register(TEXT("Panel"), Registry->Find("Stack")->Factory);
	Registry->Register<FFaultyView>(TEXT("Gauge"));
	TestTrue(TEXT("Dial is reported missing"), Registry->MissingFrom(*Library).Contains(TEXT("Dial")));

	TArray<FAshlarError> Errors;
	const TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).CustomLibrary(Library).Registry(Registry).RevealSeconds(0.f).Scrollable(false)
		.OnErrors(FOnAshlarErrors::CreateLambda([&Errors](const TArray<FAshlarError>& List) { Errors = List; }));
	Surface->SetProgram(TEXT("root = Panel([ok, bad, dial])\nok = Gauge(\"Fuel\")\nbad = Gauge(\"Oil\", true)\ndial = Dial(\"Speed\")\n"), false);
	Surface->Flush();
	Surface->Flush();

	const TSharedPtr<SWidget> Bad = Surface->FindNodeWidget(Surface->GetReconciler().FindStatementKey("bad"));
	TestTrue(TEXT("failed view shows a chip"), Bad.IsValid() && StaticCastSharedPtr<SAshlarNodeHost>(Bad)->HasError());
	const TSharedPtr<SWidget> Ok = Surface->FindNodeWidget(Surface->GetReconciler().FindStatementKey("ok"));
	TestTrue(TEXT("sibling renders"), Ok.IsValid() && !StaticCastSharedPtr<SAshlarNodeHost>(Ok)->HasError());
	bool bReported = false;
	for (const FAshlarError& Error : Errors)
	{
		bReported |= Error.Code == TEXT("render-error") && Error.Message.Contains(TEXT("the gauge has no range"));
	}
	TestTrue(TEXT("render-error reported through the runtime"), bReported);
	const TSharedPtr<SWidget> Dial = Surface->FindNodeWidget(Surface->GetReconciler().FindStatementKey("dial"));
	TestTrue(TEXT("unknown component shows a diagnostic"), Dial.IsValid() && FindWidgetOfType(Dial.ToSharedRef(), FName("SAshlarPanel")).IsValid());

	// Recovery: the same key renders once its props are valid, with the same host widget.
	Surface->SetProgram(TEXT("root = Panel([ok, bad, dial])\nok = Gauge(\"Fuel\")\nbad = Gauge(\"Oil\", false)\ndial = Dial(\"Speed\")\n"), false);
	Surface->Flush();
	Surface->Flush();
	TestTrue(TEXT("recovered without a new widget"), Surface->FindNodeWidget(Surface->GetReconciler().FindStatementKey("bad")) == Bad);
	TestFalse(TEXT("chip gone"), StaticCastSharedPtr<SAshlarNodeHost>(Bad)->HasError());
	bool bStillReported = false;
	for (const FAshlarError& Error : Errors)
	{
		bStillReported |= Error.Code == TEXT("render-error");
	}
	TestFalse(TEXT("render error cleared"), bStillReported);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarRendererMovesTest, "Ashlar.Renderer.KeyedMovesAndBindings", AshlarRendererTests::TestFlags)
bool FAshlarRendererMovesTest::RunTest(const FString&)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialized; skipped."));
		return true;
	}
	// `chart` is written before `intro`, so it first sits at children[0], then moves to [1].
	const TSharedRef<SAshlarSurface> Surface = MakeSurface(AshlarLibraries::Get(EAshlarLibrary::Chat));
	Surface->AppendChunk(TEXT("root = Card([intro, chart])\nchart = BarChart([\"A\", \"B\"], [Series(\"S\", [1, 2])])\n"));
	Surface->Flush();
	const std::string Before = Surface->GetReconciler().FindStatementKey("chart");
	const TSharedPtr<SWidget> ChartWidget = Surface->FindNodeWidget(Before);
	Surface->AppendChunk(TEXT("intro = TextContent(\"Hello\")\n"));
	Surface->Flush();
	const std::string After = Surface->GetReconciler().FindStatementKey("chart");
	TestTrue(TEXT("the chart's key moved"), Before != After);
	TestTrue(TEXT("the chart kept its widget"), Surface->FindNodeWidget(After) == ChartWidget);
	TestTrue(TEXT("counted as a move"), Surface->GetReconciler().GetTotals().Moved >= 1);
	TestEqual(TEXT("nothing recreated"), Surface->GetReconciler().GetTotals().Recreated, 0);
	Surface->EndStream();
	Surface->Flush();

	// Playground: a button opens a modal through a binding; closing writes false back.
	const TSharedRef<SAshlarSurface> Playground = MakeSurface(AshlarLibraries::Get(EAshlarLibrary::Playground));
	Playground->SetProgram(TEXT("$open = false\nroot = Stack([show, dialog])\nshow = Button(\"Show\", @Set($open, true))\ndialog = Modal(\"Details\", $open, [TextContent(\"Inside\")])\n"), false);
	Playground->Flush();
	const TSharedPtr<SWidget> Modal = FindWidgetOfType(Playground->GetOverlayLayer(), FName("SAshlarModal"));
	if (TestTrue(TEXT("modal on the overlay layer"), Modal.IsValid()))
	{
		TestTrue(TEXT("click show"), ClickNode(Playground, KeyOf(Playground, TEXT("show"))));
		Playground->Flush();
		const ashlar::Value* Open = Playground->GetRuntime()->store().get("$open");
		TestTrue(TEXT("binding set"), Open && Open->asBoolOr(false));
		TestTrue(TEXT("modal opens"), Modal->GetVisibility() != EVisibility::Collapsed);
	}
	return true;
}

#endif
