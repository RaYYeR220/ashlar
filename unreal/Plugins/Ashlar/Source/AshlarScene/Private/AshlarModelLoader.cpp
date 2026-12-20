#include "AshlarModelLoader.h"

#include "AshlarSettings.h"
#include "Async/Async.h"
#include "Engine/Texture2D.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshlarScene, Log, All);

namespace
{
	struct FModelCache
	{
		TMap<FString, TSharedPtr<const FAshlarGltfModel>> Models;
		TMap<FString, TArray<FOnAshlarModelLoaded>> Waiting;
	};

	FModelCache& Cache()
	{
		static FModelCache Instance;
		return Instance;
	}

	void Deliver(const FString& Url, TSharedPtr<const FAshlarGltfModel> Model, const FString& Error)
	{
		check(IsInGameThread());
		if (Model.IsValid())
		{
			Cache().Models.Add(Url, Model);
		}
		TArray<FOnAshlarModelLoaded> Callbacks;
		Cache().Waiting.RemoveAndCopyValue(Url, Callbacks);
		for (FOnAshlarModelLoaded& Callback : Callbacks)
		{
			Callback(Model, Error);
		}
	}

	void ParseAsync(const FString& Url, TArray<uint8> Bytes)
	{
		Async(EAsyncExecution::ThreadPool, [Url, Bytes = MoveTemp(Bytes)]()
		{
			FString Error;
			TSharedPtr<const FAshlarGltfModel> Model = AshlarGltf::Parse(Bytes, &Error);
			AsyncTask(ENamedThreads::GameThread, [Url, Model, Error]() { Deliver(Url, Model, Error); });
		});
	}
}

FString FAshlarModelLoader::ResolveLocalPath(const FString& Url)
{
	static const FString Sample = TEXT("ashlar-sample://");
	if (Url.StartsWith(Sample))
	{
		const FString Name = FPaths::GetCleanFilename(Url.Mid(Sample.Len()));
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar"));
		return Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Resources") / TEXT("Models") / Name : FString();
	}
	// A file stored with the replays (a model a recorded run made): ashlar-replay://assets/<file>.
	static const FString Replay = TEXT("ashlar-replay://");
	if (Url.StartsWith(Replay))
	{
		const FString Relative = Url.Mid(Replay.Len());
		const FString Configured = GetDefault<UAshlarSettings>()->ReplayDirectory;
		const FString Directory = FPaths::IsRelative(Configured) ? FPaths::ProjectDir() / Configured : Configured;
		return Relative.Contains(TEXT("..")) ? Directory / TEXT("invalid") : Directory / Relative;
	}
	if (Url.StartsWith(TEXT("file:///")))
	{
		return Url.Mid(8);
	}
	if (Url.StartsWith(TEXT("http://")) || Url.StartsWith(TEXT("https://")))
	{
		return FString();
	}
	return Url;
}

void FAshlarModelLoader::Load(const FString& Url, FOnAshlarModelLoaded Done)
{
	check(IsInGameThread());
	if (Url.IsEmpty())
	{
		Done(nullptr, TEXT("No model URL."));
		return;
	}
	if (const TSharedPtr<const FAshlarGltfModel>* Cached = Cache().Models.Find(Url))
	{
		Done(*Cached, FString());
		return;
	}
	if (TArray<FOnAshlarModelLoaded>* Waiting = Cache().Waiting.Find(Url))
	{
		Waiting->Add(MoveTemp(Done));
		return;
	}
	Cache().Waiting.Add(Url).Add(MoveTemp(Done));

	const FString Path = ResolveLocalPath(Url);
	if (!Path.IsEmpty())
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
		{
			Deliver(Url, nullptr, FString::Printf(TEXT("Model file not found: %s"), *FPaths::GetCleanFilename(Path)));
			return;
		}
		ParseAsync(Url, MoveTemp(Bytes));
		return;
	}

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetTimeout(120.f);
	Request->OnProcessRequestComplete().BindLambda([Url](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
		{
			Deliver(Url, nullptr, Response.IsValid() ? FString::Printf(TEXT("Model download failed (HTTP %d)."), Response->GetResponseCode())
				: FString(TEXT("Model download failed (no connection).")));
			return;
		}
		ParseAsync(Url, Response->GetContent());
	});
	Request->ProcessRequest();
}

void FAshlarModelLoader::ClearCache()
{
	Cache().Models.Reset();
}

// ---------------------------------------------------------------------------------------------

UMaterialInterface* AshlarModelMesh::BaseMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Material;
	if (!Material.IsValid())
	{
		UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Ashlar/Materials/M_AshlarModel.M_AshlarModel"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Loaded)
		{
			UE_LOG(LogAshlarScene, Warning, TEXT("M_AshlarModel is missing; models use the engine's basic shape material (no textures)"));
			Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		Material = Loaded;
	}
	return Material.Get();
}

UMaterialInstanceDynamic* AshlarModelMesh::MakeColorMaterial(UObject* Outer, const FLinearColor& BaseColor, const FLinearColor& Emissive, float Roughness)
{
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(BaseMaterial(), Outer);
	Instance->SetVectorParameterValue(TEXT("BaseColorFactor"), BaseColor);
	Instance->SetVectorParameterValue(TEXT("Color"), BaseColor);
	Instance->SetVectorParameterValue(TEXT("EmissiveFactor"), Emissive);
	Instance->SetScalarParameterValue(TEXT("RoughnessFactor"), Roughness);
	Instance->SetScalarParameterValue(TEXT("MetallicFactor"), 0.f);
	return Instance;
}

UTexture2D* AshlarModelMesh::MakeTexture(const FAshlarGltfImage& Image, UObject* Outer)
{
	if (Image.Width <= 0 || Image.Height <= 0 || Image.Pixels.Num() != Image.Width * Image.Height * 4)
	{
		return nullptr;
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8, NAME_None);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Trilinear;
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Data, Image.Pixels.GetData(), Image.Pixels.Num());
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

void AshlarModelMesh::Build(UProceduralMeshComponent* Mesh, const FAshlarGltfModel& Model, TArray<UObject*>& OutObjects)
{
	Mesh->ClearAllMeshSections();

	TArray<UTexture2D*> Textures;
	for (const FAshlarGltfImage& Image : Model.Images)
	{
		UTexture2D* Texture = MakeTexture(Image, Mesh);
		Textures.Add(Texture);
		if (Texture)
		{
			OutObjects.Add(Texture);
		}
	}

	TArray<UMaterialInstanceDynamic*> Materials;
	for (const FAshlarGltfMaterial& Source : Model.Materials)
	{
		UMaterialInstanceDynamic* Instance = MakeColorMaterial(Mesh, Source.BaseColor, Source.Emissive, Source.Roughness);
		Instance->SetScalarParameterValue(TEXT("MetallicFactor"), Source.Metallic);
		if (Textures.IsValidIndex(Source.BaseColorImage) && Textures[Source.BaseColorImage])
		{
			Instance->SetTextureParameterValue(TEXT("BaseColorTexture"), Textures[Source.BaseColorImage]);
		}
		Materials.Add(Instance);
		OutObjects.Add(Instance);
	}
	UMaterialInstanceDynamic* Default = nullptr;

	for (int32 Index = 0; Index < Model.Sections.Num(); ++Index)
	{
		const FAshlarGltfSection& Section = Model.Sections[Index];
		Mesh->CreateMeshSection(Index, Section.Positions, Section.Indices, Section.Normals, Section.UV0, Section.Colors,
			TArray<FProcMeshTangent>(), false);
		UMaterialInstanceDynamic* Material = Materials.IsValidIndex(Section.Material) ? Materials[Section.Material] : nullptr;
		if (!Material)
		{
			if (!Default)
			{
				Default = MakeColorMaterial(Mesh, FLinearColor(0.8f, 0.8f, 0.8f), FLinearColor::Black, 0.6f);
				OutObjects.Add(Default);
			}
			Material = Default;
		}
		Mesh->SetMaterial(Index, Material);
	}
}
