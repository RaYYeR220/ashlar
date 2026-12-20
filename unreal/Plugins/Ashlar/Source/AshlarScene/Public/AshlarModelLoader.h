// Loads models by URL: http(s) downloads, local files (file:// or a path) and the plugin's own
// samples (ashlar-sample://lantern.glb -> Plugins/Ashlar/Resources/Models/lantern.glb), and files
// stored with the replays (ashlar-replay://assets/x.glb -> <ReplayDirectory>/assets/x.glb).
// Parsing runs on a worker thread; callbacks run on the game thread. Results are cached by URL.
#pragma once

#include "CoreMinimal.h"
#include "AshlarGltf.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class UTexture2D;

using FOnAshlarModelLoaded = TFunction<void(TSharedPtr<const FAshlarGltfModel> /*Model*/, const FString& /*Error*/)>;

class ASHLARSCENE_API FAshlarModelLoader
{
public:
	static void Load(const FString& Url, FOnAshlarModelLoaded Done);
	/** The file a local or sample URL points at; empty for http(s). */
	static FString ResolveLocalPath(const FString& Url);
	static void ClearCache();
};

namespace AshlarModelMesh
{
	/** The plugin's model material (base color texture x factor x vertex color, metallic, roughness, emissive). */
	ASHLARSCENE_API UMaterialInterface* BaseMaterial();

	/** A material instance for flat colors (backdrops, floors). */
	ASHLARSCENE_API UMaterialInstanceDynamic* MakeColorMaterial(UObject* Outer, const FLinearColor& BaseColor, const FLinearColor& Emissive, float Roughness);

	/**
	 * Replaces the mesh's sections with the model's (one per primitive), with materials and
	 * textures created for it. Created objects are added to OutObjects so the caller keeps them.
	 */
	ASHLARSCENE_API void Build(UProceduralMeshComponent* Mesh, const FAshlarGltfModel& Model, TArray<UObject*>& OutObjects);

	ASHLARSCENE_API UTexture2D* MakeTexture(const FAshlarGltfImage& Image, UObject* Outer);
}
