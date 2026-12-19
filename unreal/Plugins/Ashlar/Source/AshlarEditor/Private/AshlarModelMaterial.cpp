// Builds the plugin's model material from code, so the asset can always be regenerated:
//   BaseColor = BaseColorTexture (white by default) x BaseColorFactor x vertex color
//   Metallic = MetallicFactor, Roughness = RoughnessFactor, Emissive = EmissiveFactor
// The names follow glTF's PBR material. Run Ashlar.BuildModelMaterial in the editor.

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

void AshlarBuildModelMaterial()
{
	const FString PackageName = TEXT("/Ashlar/Materials/M_AshlarModel");
	UPackage* Package = CreatePackage(*PackageName);
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, TEXT("M_AshlarModel"), RF_Public | RF_Standalone | RF_Transactional);

	auto Place = [Material](UMaterialExpression* Expression, int32 X, int32 Y)
	{
		Expression->MaterialExpressionEditorX = X;
		Expression->MaterialExpressionEditorY = Y;
		Material->GetExpressionCollection().AddExpression(Expression);
	};

	UMaterialExpressionTextureSampleParameter2D* Texture = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
	Texture->ParameterName = TEXT("BaseColorTexture");
	Texture->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	Texture->SamplerType = SAMPLERTYPE_Color;
	Place(Texture, -900, -200);

	UMaterialExpressionVectorParameter* Factor = NewObject<UMaterialExpressionVectorParameter>(Material);
	Factor->ParameterName = TEXT("BaseColorFactor");
	Factor->DefaultValue = FLinearColor::White;
	Place(Factor, -900, 80);

	UMaterialExpressionVertexColor* Vertex = NewObject<UMaterialExpressionVertexColor>(Material);
	Place(Vertex, -600, 200);

	UMaterialExpressionMultiply* Tinted = NewObject<UMaterialExpressionMultiply>(Material);
	Tinted->A.Connect(0, Texture);
	Tinted->B.Connect(0, Factor);
	Place(Tinted, -600, -100);

	UMaterialExpressionMultiply* Base = NewObject<UMaterialExpressionMultiply>(Material);
	Base->A.Connect(0, Tinted);
	Base->B.Connect(0, Vertex);
	Place(Base, -350, -50);

	UMaterialExpressionScalarParameter* Metallic = NewObject<UMaterialExpressionScalarParameter>(Material);
	Metallic->ParameterName = TEXT("MetallicFactor");
	Metallic->DefaultValue = 0.f;
	Place(Metallic, -350, 150);

	UMaterialExpressionScalarParameter* Roughness = NewObject<UMaterialExpressionScalarParameter>(Material);
	Roughness->ParameterName = TEXT("RoughnessFactor");
	Roughness->DefaultValue = 0.6f;
	Place(Roughness, -350, 250);

	UMaterialExpressionVectorParameter* Emissive = NewObject<UMaterialExpressionVectorParameter>(Material);
	Emissive->ParameterName = TEXT("EmissiveFactor");
	Emissive->DefaultValue = FLinearColor::Black;
	Place(Emissive, -350, 350);

	UMaterialEditorOnlyData* Inputs = Material->GetEditorOnlyData();
	Inputs->BaseColor.Connect(0, Base);
	Inputs->Metallic.Connect(0, Metallic);
	Inputs->Roughness.Connect(0, Roughness);
	Inputs->EmissiveColor.Connect(0, Emissive);

	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();

	const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(Package, Material, *File, Args);
	UE_LOG(LogTemp, Display, TEXT("Ashlar: model material %s -> %s"), bSaved ? TEXT("saved") : TEXT("NOT saved"), *File);
}
