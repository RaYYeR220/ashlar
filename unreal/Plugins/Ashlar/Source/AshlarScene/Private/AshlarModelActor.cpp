#include "AshlarModelActor.h"

#include "AshlarModelLoader.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"

AAshlarModelActor::AAshlarModelActor()
{
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->bUseAsyncCooking = true;
	RootComponent = Mesh;
}

void AAshlarModelActor::LoadModel(const FString& Url)
{
	ModelUrl = Url;
	const TWeakObjectPtr<AAshlarModelActor> WeakThis(this);
	FAshlarModelLoader::Load(Url, [WeakThis, Url](TSharedPtr<const FAshlarGltfModel> Model, const FString& Error)
	{
		AAshlarModelActor* This = WeakThis.Get();
		if (!This || This->ModelUrl != Url)
		{
			return;
		}
		if (!Model.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("Ashlar: %s could not be placed: %s"), *Url, *Error);
			return;
		}
		TArray<UObject*> Objects;
		AshlarModelMesh::Build(This->Mesh, *Model, Objects);
		This->Created.Reset();
		for (UObject* Object : Objects)
		{
			This->Created.Add(Object);
		}
		// Stand on the lowest point, centred, within MaxSize.
		const FBox Bounds = Model->Bounds;
		const double Largest = Bounds.GetSize().GetMax();
		const double Scale = Largest > This->MaxSize ? This->MaxSize / Largest : 1.0;
		This->Mesh->SetRelativeScale3D(FVector(Scale));
		const FVector Offset(-Bounds.GetCenter().X, -Bounds.GetCenter().Y, -Bounds.Min.Z);
		for (int32 Section = 0; Section < This->Mesh->GetNumSections(); ++Section)
		{
			FProcMeshSection* Data = This->Mesh->GetProcMeshSection(Section);
			for (FProcMeshVertex& Vertex : Data->ProcVertexBuffer)
			{
				Vertex.Position += Offset;
			}
			Data->SectionLocalBox = Data->SectionLocalBox.ShiftBy(Offset);
			This->Mesh->SetProcMeshSection(Section, *Data);
		}
	});
}

AAshlarModelActor* AAshlarModelActor::Spawn(UWorld* World, const FString& Url, const FVector& Location, const FRotator& Rotation)
{
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAshlarModelActor* Actor = World->SpawnActor<AAshlarModelActor>(Location, Rotation, Params);
	if (Actor)
	{
		Actor->LoadModel(Url);
	}
	return Actor;
}
