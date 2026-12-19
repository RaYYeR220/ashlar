#include "AshlarEditorTools.h"

#include "AshlarChat.h"
#include "ActorEditorUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace AshlarEditorToolNames
{
	static const TCHAR* ListActors = TEXT("editor_list_actors");
	static const TCHAR* LevelStats = TEXT("editor_level_stats");
	static const TCHAR* FindAssets = TEXT("editor_find_assets");
	static const TCHAR* SelectActor = TEXT("editor_select_actor");
	static const TCHAR* FocusActor = TEXT("editor_focus_actor");
}

namespace
{
	FString StringArg(const TSharedPtr<FJsonObject>& Args, const TCHAR* Name)
	{
		FString Value;
		if (Args.IsValid())
		{
			Args->TryGetStringField(Name, Value);
		}
		return Value.TrimStartAndEnd();
	}

	int32 LimitArg(const TSharedPtr<FJsonObject>& Args, int32 Default, int32 Max)
	{
		int32 Value = Default;
		if (Args.IsValid())
		{
			Args->TryGetNumberField(TEXT("limit"), Value);
		}
		return FMath::Clamp(Value, 1, Max);
	}

	TSharedRef<FJsonObject> Vector(const FVector& V)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("x"), FMath::RoundToDouble(V.X));
		Json->SetNumberField(TEXT("y"), FMath::RoundToDouble(V.Y));
		Json->SetNumberField(TEXT("z"), FMath::RoundToDouble(V.Z));
		return Json;
	}

	/** Engine-internal actors every level has (the builder brush, world settings) are left out. */
	bool IsListed(const AActor* Actor)
	{
		return Actor && !Actor->IsTemplate() && Actor->IsEditable() && Actor->IsListedInSceneOutliner()
			&& !Actor->IsA(AWorldSettings::StaticClass()) && !FActorEditorUtils::IsABuilderBrush(Actor);
	}
}

FAshlarEditorTools::FAshlarEditorTools(TFunction<UWorld*()> InGetWorld)
	: WorldGetter(MoveTemp(InGetWorld))
{
}

UWorld* FAshlarEditorTools::GetWorld() const
{
	if (WorldGetter)
	{
		return WorldGetter();
	}
	return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

void FAshlarEditorTools::GetTools(TArray<FAshlarToolSpec>& OutTools) const
{
	static const TCHAR* RowsOutput = TEXT(R"({"type":"object","properties":{"rows":{"type":"array","items":{"type":"object"}},"count":{"type":"number"}}})");

	FAshlarToolSpec List;
	List.Name = AshlarEditorToolNames::ListActors;
	List.Description = TEXT("Actors in the open level: rows of {label, name, class, folder, x, y, z, selected, hidden}.");
	List.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{)"
		R"("class":{"type":"string","description":"Only actors whose class contains this (e.g. Light, StaticMeshActor)."},)"
		R"("nameContains":{"type":"string","description":"Only actors whose label contains this."},)"
		R"("limit":{"type":"number","description":"At most this many rows (default 50)."}}})"));
	List.OutputSchema = AshlarJson::Schema(RowsOutput);
	List.bModelCallable = true;
	List.bProgramCallable = true;
	OutTools.Add(List);

	FAshlarToolSpec Stats;
	Stats.Name = AshlarEditorToolNames::LevelStats;
	Stats.Description = TEXT("Numbers about the open level: actors, lights, static meshes, triangles, selection, and rows of {class, count}.");
	Stats.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{}})"));
	Stats.OutputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{"level":{"type":"string"},"actors":{"type":"number"},"lights":{"type":"number"},"staticMeshes":{"type":"number"},"triangles":{"type":"number"},"selected":{"type":"number"},"rows":{"type":"array","items":{"type":"object","properties":{"class":{"type":"string"},"count":{"type":"number"}}}}}})"));
	Stats.bModelCallable = true;
	Stats.bProgramCallable = true;
	OutTools.Add(Stats);

	FAshlarToolSpec Assets;
	Assets.Name = AshlarEditorToolNames::FindAssets;
	Assets.Description = TEXT("Assets of a type in the project and engine content: rows of {name, path, class}.");
	Assets.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{)"
		R"("type":{"type":"string","description":"Asset class, e.g. StaticMesh, Material, MaterialInstanceConstant, Texture2D, Blueprint, World."},)"
		R"("nameContains":{"type":"string"},"limit":{"type":"number","description":"Default 25."}},"required":["type"]})"));
	Assets.OutputSchema = AshlarJson::Schema(RowsOutput);
	Assets.bModelCallable = true;
	Assets.bProgramCallable = true;
	OutTools.Add(Assets);

	FAshlarToolSpec Select;
	Select.Name = AshlarEditorToolNames::SelectActor;
	Select.Description = TEXT("Selects an actor in the level by its label (use with Mutation and @Run).");
	Select.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{"name":{"type":"string"}},"required":["name"]})"));
	Select.bProgramCallable = true;
	Select.bMutation = true;
	OutTools.Add(Select);

	FAshlarToolSpec Focus = Select;
	Focus.Name = AshlarEditorToolNames::FocusActor;
	Focus.Description = TEXT("Selects an actor by its label and moves the level viewport camera to it (use with Mutation and @Run).");
	OutTools.Add(Focus);
}

void FAshlarEditorTools::GetPromptRules(TArray<FString>& OutRules) const
{
	OutRules.Add(TEXT("You run inside the Unreal Editor, next to the open level. Before answering a question about the level or the project, call editor_level_stats, editor_list_actors or editor_find_assets to see what is there."));
	OutRules.Add(TEXT("Show level data live with queries: `actors = Query(\"editor_list_actors\", {class: $cls}, {rows: []})`, then a Table over actors.rows (label, class, x, y, z). Charts can use editor_level_stats rows (class, count)."));
	OutRules.Add(TEXT("To select or frame an actor from the UI: `focus = Mutation(\"editor_focus_actor\", {name: $target})` and a button with Action([@Set($target, \"<label>\"), @Run(focus)])."));
}

FString FAshlarEditorTools::Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const
{
	if (!Outcome.bOk)
	{
		return FString::Printf(TEXT("%s: %s"), *Name, *Outcome.Error);
	}
	const TSharedPtr<FJsonObject> Data = Outcome.Data.IsValid() && Outcome.Data->Type == EJson::Object ? Outcome.Data->AsObject() : nullptr;
	int32 Count = 0;
	if (Data.IsValid())
	{
		Data->TryGetNumberField(TEXT("count"), Count);
	}
	if (Name == AshlarEditorToolNames::LevelStats && Data.IsValid())
	{
		int32 Actors = 0;
		FString Level;
		Data->TryGetNumberField(TEXT("actors"), Actors);
		Data->TryGetStringField(TEXT("level"), Level);
		return FString::Printf(TEXT("editor_level_stats \u2192 %s, %d actors"), *Level, Actors);
	}
	const FString Filter = StringArg(Args, TEXT("class")) + StringArg(Args, TEXT("type")) + StringArg(Args, TEXT("nameContains"));
	return FString::Printf(TEXT("%s%s \u2192 %d rows"), *Name, Filter.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" \u201C%s\u201D"), *Filter), Count);
}

void FAshlarEditorTools::Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done)
{
	if (Name == AshlarEditorToolNames::ListActors) Done(ListActors(Args));
	else if (Name == AshlarEditorToolNames::LevelStats) Done(LevelStats());
	else if (Name == AshlarEditorToolNames::FindAssets) Done(FindAssets(Args));
	else if (Name == AshlarEditorToolNames::SelectActor) Done(SelectActor(Args, false));
	else if (Name == AshlarEditorToolNames::FocusActor) Done(SelectActor(Args, true));
	else Done(FAshlarToolOutcome::Fail(TEXT("Unknown editor tool ") + Name));
}

FAshlarToolOutcome FAshlarEditorTools::ListActors(const TSharedPtr<FJsonObject>& Args) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return FAshlarToolOutcome::Fail(TEXT("No level is open."));
	}
	const FString Class = StringArg(Args, TEXT("class"));
	const FString Name = StringArg(Args, TEXT("nameContains"));
	const int32 Limit = LimitArg(Args, 50, 500);

	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 Count = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsListed(Actor))
		{
			continue;
		}
		const FString ClassName = Actor->GetClass()->GetName();
		if (!Class.IsEmpty() && !ClassName.Contains(Class))
		{
			continue;
		}
		const FString Label = Actor->GetActorLabel();
		if (!Name.IsEmpty() && !Label.Contains(Name) && !Actor->GetName().Contains(Name))
		{
			continue;
		}
		++Count;
		if (Rows.Num() >= Limit)
		{
			continue;
		}
		const FVector Location = Actor->GetActorLocation();
		const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("label"), Label);
		Row->SetStringField(TEXT("name"), Actor->GetName());
		Row->SetStringField(TEXT("class"), ClassName);
		Row->SetStringField(TEXT("folder"), Actor->GetFolderPath().ToString());
		Row->SetNumberField(TEXT("x"), FMath::RoundToDouble(Location.X));
		Row->SetNumberField(TEXT("y"), FMath::RoundToDouble(Location.Y));
		Row->SetNumberField(TEXT("z"), FMath::RoundToDouble(Location.Z));
		Row->SetBoolField(TEXT("selected"), Actor->IsSelected());
		Row->SetBoolField(TEXT("hidden"), Actor->IsHiddenEd());
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetArrayField(TEXT("rows"), Rows);
	Out->SetNumberField(TEXT("count"), Count);
	return FAshlarToolOutcome::Ok(Out);
}

FAshlarToolOutcome FAshlarEditorTools::LevelStats() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return FAshlarToolOutcome::Fail(TEXT("No level is open."));
	}
	TMap<FString, int32> ByClass;
	int32 Actors = 0, Lights = 0, Meshes = 0, Selected = 0;
	int64 Triangles = 0;
	FBox Bounds(ForceInit);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsListed(Actor))
		{
			continue;
		}
		++Actors;
		ByClass.FindOrAdd(Actor->GetClass()->GetName())++;
		Selected += Actor->IsSelected() ? 1 : 0;
		TArray<UActorComponent*> Components;
		Actor->GetComponents(Components);
		for (UActorComponent* Component : Components)
		{
			if (Component->IsA<ULightComponent>())
			{
				++Lights;
			}
			if (const UStaticMeshComponent* MeshComponent = Cast<UStaticMeshComponent>(Component))
			{
				++Meshes;
				if (const UStaticMesh* StaticMesh = MeshComponent->GetStaticMesh(); StaticMesh && StaticMesh->GetRenderData())
				{
					Triangles += StaticMesh->GetNumTriangles(0);
				}
				Bounds += MeshComponent->Bounds.GetBox();
			}
		}
	}
	ByClass.ValueSort([](int32 A, int32 B) { return A > B; });
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const TPair<FString, int32>& Pair : ByClass)
	{
		const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("class"), Pair.Key);
		Row->SetNumberField(TEXT("count"), Pair.Value);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("level"), World->GetMapName());
	Out->SetNumberField(TEXT("actors"), Actors);
	Out->SetNumberField(TEXT("lights"), Lights);
	Out->SetNumberField(TEXT("staticMeshes"), Meshes);
	Out->SetNumberField(TEXT("triangles"), static_cast<double>(Triangles));
	Out->SetNumberField(TEXT("selected"), Selected);
	if (Bounds.IsValid)
	{
		Out->SetObjectField(TEXT("size"), Vector(Bounds.GetSize()));
	}
	Out->SetArrayField(TEXT("rows"), Rows);
	Out->SetNumberField(TEXT("count"), Rows.Num());
	return FAshlarToolOutcome::Ok(Out);
}

FAshlarToolOutcome FAshlarEditorTools::FindAssets(const TSharedPtr<FJsonObject>& Args) const
{
	const FString Type = StringArg(Args, TEXT("type"));
	const FString Name = StringArg(Args, TEXT("nameContains"));
	const int32 Limit = LimitArg(Args, 25, 200);
	if (Type.IsEmpty())
	{
		return FAshlarToolOutcome::Fail(TEXT("type is required (e.g. StaticMesh)."));
	}

	FARFilter Filter;
	Filter.bRecursiveClasses = true;
	Filter.bRecursivePaths = true;
	Filter.PackagePaths = { TEXT("/Game"), TEXT("/Engine/BasicShapes"), TEXT("/Engine/MapTemplates"), TEXT("/Ashlar") };
	for (const TCHAR* Package : { TEXT("/Script/Engine"), TEXT("/Script/CoreUObject") })
	{
		const FTopLevelAssetPath Path(Package, *Type);
		if (FindObject<UClass>(Path))
		{
			Filter.ClassPaths.Add(Path);
		}
	}
	if (Filter.ClassPaths.Num() == 0)
	{
		return FAshlarToolOutcome::Fail(FString::Printf(TEXT("Unknown asset type \"%s\" (try StaticMesh, Material, Texture2D, Blueprint, World)."), *Type));
	}

	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);
	Assets.Sort([](const FAssetData& A, const FAssetData& B)
	{
		const bool bGameA = A.PackagePath.ToString().StartsWith(TEXT("/Game"));
		const bool bGameB = B.PackagePath.ToString().StartsWith(TEXT("/Game"));
		return bGameA != bGameB ? bGameA : A.AssetName.LexicalLess(B.AssetName);
	});

	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 Count = 0;
	for (const FAssetData& Asset : Assets)
	{
		const FString AssetName = Asset.AssetName.ToString();
		if (!Name.IsEmpty() && !AssetName.Contains(Name))
		{
			continue;
		}
		++Count;
		if (Rows.Num() < Limit)
		{
			const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), AssetName);
			Row->SetStringField(TEXT("path"), Asset.GetObjectPathString());
			Row->SetStringField(TEXT("class"), Asset.AssetClassPath.GetAssetName().ToString());
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetArrayField(TEXT("rows"), Rows);
	Out->SetNumberField(TEXT("count"), Count);
	return FAshlarToolOutcome::Ok(Out);
}

AActor* FAshlarEditorTools::FindActor(const FString& Name) const
{
	UWorld* World = GetWorld();
	if (!World || Name.IsEmpty())
	{
		return nullptr;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (IsListed(*It) && ((*It)->GetActorLabel().Equals(Name, ESearchCase::IgnoreCase) || (*It)->GetName().Equals(Name, ESearchCase::IgnoreCase)))
		{
			return *It;
		}
	}
	return nullptr;
}

FAshlarToolOutcome FAshlarEditorTools::SelectActor(const TSharedPtr<FJsonObject>& Args, bool bFocus) const
{
	const FString Name = StringArg(Args, TEXT("name"));
	AActor* Actor = FindActor(Name);
	if (!Actor)
	{
		return FAshlarToolOutcome::Fail(FString::Printf(TEXT("No actor labelled \"%s\" in the level."), *Name));
	}
	if (GEditor)
	{
		GEditor->SelectNone(false, true, false);
		GEditor->SelectActor(Actor, true, true, true);
		if (bFocus)
		{
			GEditor->MoveViewportCamerasToActor(*Actor, false);
		}
	}
	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("label"), Actor->GetActorLabel());
	Out->SetStringField(TEXT("class"), Actor->GetClass()->GetName());
	Out->SetObjectField(TEXT("location"), Vector(Actor->GetActorLocation()));
	Out->SetBoolField(TEXT("focused"), bFocus);
	return FAshlarToolOutcome::Ok(Out);
}
