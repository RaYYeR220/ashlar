// The editor tools against a level built for the test, and against the editor's own level.

#include "AshlarEditorTools.h"
#include "AshlarChat.h"
#include "Editor.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

namespace AshlarEditorTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	static TSharedPtr<FJsonObject> Data(const FAshlarToolOutcome& Outcome)
	{
		return Outcome.bOk && Outcome.Data.IsValid() ? Outcome.Data->AsObject() : nullptr;
	}
}

using namespace AshlarEditorTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarEditorToolsTest, "Ashlar.Editor.Tools", TestFlags)
bool FAshlarEditorToolsTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("AshlarToolsTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Editor);
	Context.SetCurrentWorld(World);

	auto Spawn = [World](UClass* Class, const FString& Label, const FVector& Location)
	{
		AActor* Actor = World->SpawnActor<AActor>(Class, Location, FRotator::ZeroRotator);
		Actor->SetActorLabel(Label);
		return Actor;
	};
	Spawn(AStaticMeshActor::StaticClass(), TEXT("Crate_01"), FVector(100, 0, 0));
	Spawn(AStaticMeshActor::StaticClass(), TEXT("Crate_02"), FVector(200, 50, 0));
	Spawn(APointLight::StaticClass(), TEXT("Lantern_Light"), FVector(0, 0, 300));

	FAshlarEditorTools Tools([World]() { return World; });

	const TSharedPtr<FJsonObject> All = Data(Tools.ListActors(AshlarJson::ParseObject(TEXT("{}"))));
	int32 Count = 0;
	TestTrue(TEXT("lists the spawned actors"), All.IsValid() && All->TryGetNumberField(TEXT("count"), Count) && Count == 3);

	const TSharedPtr<FJsonObject> Crates = Data(Tools.ListActors(AshlarJson::ParseObject(TEXT("{\"class\":\"StaticMeshActor\"}"))));
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	TestTrue(TEXT("class filter"), Crates.IsValid() && Crates->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() == 2);
	if (Rows && Rows->Num() == 2)
	{
		const TSharedPtr<FJsonObject> Row = (*Rows)[1]->AsObject();
		TestEqual(TEXT("row label"), Row->GetStringField(TEXT("label")), TEXT("Crate_02"));
		TestEqual(TEXT("row x"), Row->GetNumberField(TEXT("x")), 200.0);
	}
	const TSharedPtr<FJsonObject> Named = Data(Tools.ListActors(AshlarJson::ParseObject(TEXT("{\"nameContains\":\"Lantern\",\"limit\":5}"))));
	TestTrue(TEXT("name filter"), Named.IsValid() && Named->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() == 1);

	const TSharedPtr<FJsonObject> Stats = Data(Tools.LevelStats());
	int32 Actors = 0, Lights = 0;
	TestTrue(TEXT("stats"), Stats.IsValid() && Stats->TryGetNumberField(TEXT("actors"), Actors) && Actors == 3
		&& Stats->TryGetNumberField(TEXT("lights"), Lights) && Lights == 1);
	TestTrue(TEXT("class rows sorted by count"), Stats.IsValid() && Stats->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() == 2
		&& (*Rows)[0]->AsObject()->GetStringField(TEXT("class")) == TEXT("StaticMeshActor"));

	const TSharedPtr<FJsonObject> Assets = Data(Tools.FindAssets(AshlarJson::ParseObject(TEXT("{\"type\":\"StaticMesh\",\"nameContains\":\"Cube\"}"))));
	TestTrue(TEXT("finds engine shapes"), Assets.IsValid() && Assets->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() >= 1);
	TestFalse(TEXT("unknown asset type fails"), Tools.FindAssets(AshlarJson::ParseObject(TEXT("{\"type\":\"NotAType\"}"))).bOk);
	TestFalse(TEXT("missing actor fails"), Tools.SelectActor(AshlarJson::ParseObject(TEXT("{\"name\":\"Nope\"}")), false).bOk);

	// Model and program both see the read tools; only programs get the mutations.
	TArray<FAshlarToolSpec> Specs;
	Tools.GetTools(Specs);
	int32 ModelTools = 0, ProgramTools = 0, Mutations = 0;
	for (const FAshlarToolSpec& Spec : Specs)
	{
		ModelTools += Spec.bModelCallable;
		ProgramTools += Spec.bProgramCallable;
		Mutations += Spec.bMutation;
	}
	TestEqual(TEXT("model tools"), ModelTools, 3);
	TestEqual(TEXT("program tools"), ProgramTools, 5);
	TestEqual(TEXT("mutations"), Mutations, 2);

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarEditorSelectTest, "Ashlar.Editor.SelectInEditorWorld", TestFlags)
bool FAshlarEditorSelectTest::RunTest(const FString&)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		AddInfo(TEXT("No editor world: skipped"));
		return true;
	}
	AActor* Actor = World->SpawnActor<AStaticMeshActor>(FVector(0, 0, 50), FRotator::ZeroRotator);
	Actor->SetActorLabel(TEXT("AshlarSelectProbe"));
	FAshlarEditorTools Tools;
	const FAshlarToolOutcome Selected = Tools.SelectActor(AshlarJson::ParseObject(TEXT("{\"name\":\"ashlarselectprobe\"}")), false);
	TestTrue(TEXT("selected by label, any case"), Selected.bOk && Actor->IsSelected());
	GEditor->SelectNone(false, true, false);
	World->DestroyActor(Actor);
	return true;
}
