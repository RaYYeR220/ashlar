// glTF 2.0 / GLB models read at runtime (cgltf), converted to Unreal's space: positions in
// centimetres with Z up (glTF's (x, y, z) in metres becomes (x, z, y) * 100, as Unreal's own
// glTF importer does), node transforms applied, triangles kept in glTF's winding.
#pragma once

#include "CoreMinimal.h"

struct FAshlarGltfImage
{
	FString Name;
	int32 Width = 0;
	int32 Height = 0;
	/** Decoded pixels, BGRA8, sRGB. */
	TArray<uint8> Pixels;
};

struct FAshlarGltfMaterial
{
	FString Name;
	FLinearColor BaseColor = FLinearColor::White;
	float Metallic = 1.f;
	float Roughness = 1.f;
	FLinearColor Emissive = FLinearColor::Black;
	/** Index into FAshlarGltfModel::Images, or INDEX_NONE. */
	int32 BaseColorImage = INDEX_NONE;
	bool bDoubleSided = false;
};

/** One triangle list with one material (a glTF primitive, after its node's transform). */
struct FAshlarGltfSection
{
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FColor> Colors;
	TArray<int32> Indices;
	int32 Material = INDEX_NONE;
};

struct FAshlarGltfModel
{
	TArray<FAshlarGltfSection> Sections;
	TArray<FAshlarGltfMaterial> Materials;
	TArray<FAshlarGltfImage> Images;
	FBox Bounds = FBox(ForceInit);
	int32 VertexCount = 0;
	int32 TriangleCount = 0;
	FString Generator;
};

namespace AshlarGltf
{
	/** Parses a GLB (or a .gltf with embedded data URIs) and decodes its images. Thread-safe. */
	ASHLARSCENE_API TSharedPtr<FAshlarGltfModel> Parse(const TArray<uint8>& Bytes, FString* OutError = nullptr);

	/** glTF (metres, Y up, right-handed) to Unreal (centimetres, Z up, left-handed). */
	inline FVector ToUnreal(float X, float Y, float Z) { return FVector(X, Z, Y) * 100.0; }
	inline FVector ToUnrealDirection(float X, float Y, float Z) { return FVector(X, Z, Y); }
}
