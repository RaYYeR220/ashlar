#include "AshlarPlacementSpot.h"

#include "AshlarModelActor.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace AshlarSpot
{
	/** The model drops onto the spot from this height (cm). */
	static constexpr float DropHeight = 12.f;
	static constexpr float SettleSeconds = 0.6f;
	/** The light catches after the model lands, then comes up over this long. */
	static constexpr float IgniteDelay = 0.3f;
	static constexpr float IgniteSeconds = 1.5f;

	static float EaseOutCubic(float T)
	{
		const float U = 1.f - FMath::Clamp(T, 0.f, 1.f);
		return 1.f - U * U * U;
	}

	/** A slow, small unsteadiness (a flame behind glass), in [-1, 1]. */
	static float Flicker(float Time)
	{
		return 0.55f * FMath::Sin(Time * 9.1f) + 0.3f * FMath::Sin(Time * 15.7f + 1.3f) + 0.15f * FMath::Sin(Time * 23.3f + 0.4f);
	}
}

AAshlarPlacementSpot::AAshlarPlacementSpot()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Marker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Marker"));
	Marker->SetupAttachment(Root);
	Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Marker->SetCastShadow(false);
}

void AAshlarPlacementSpot::BeginPlay()
{
	Super::BeginPlay();
	if (Marker->GetStaticMesh() && Marker->GetNumMaterials() > 0)
	{
		MarkerMID = Marker->CreateDynamicMaterialInstance(0);
	}
	MarkerLevel = 1.f;
}

void AAshlarPlacementSpot::EndPlay(const EEndPlayReason::Type Reason)
{
	Clear();
	Super::EndPlay(Reason);
}

AAshlarModelActor* AAshlarPlacementSpot::Place(const FString& Url, const FString& Label)
{
	Clear();
	UWorld* World = GetWorld();
	if (!World || Url.IsEmpty())
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FRotator Rotation = GetActorRotation() + FRotator(0.0, ModelYaw, 0.0);
	AAshlarModelActor* Actor = World->SpawnActor<AAshlarModelActor>(GetActorLocation() + FVector(0.0, 0.0, AshlarSpot::DropHeight), Rotation, Params);
	if (!Actor)
	{
		return nullptr;
	}
#if WITH_EDITOR
	Actor->SetActorLabel(Label.IsEmpty() ? TEXT("Placed model") : Label);
#endif
	// The spot fits the model itself; the actor's own fitting is off.
	Actor->MaxSize = TNumericLimits<float>::Max();
	// Lit by the room (channel 1), not by its own light (channel 0), so the light inside it is not shadowed by it.
	Actor->Mesh->SetLightingChannels(false, true, false);
	Actor->SetActorScale3D(FVector(0.001));
	Actor->LoadModel(Url);
	Model = Actor;
	Phase = EPhase::Loading;
	PhaseTime = 0.f;
	return Actor;
}

void AAshlarPlacementSpot::Clear()
{
	if (AAshlarModelActor* Actor = Model.Get())
	{
		Actor->Destroy();
	}
	Model.Reset();
	Light = nullptr;
	Phase = EPhase::Empty;
	PhaseTime = 0.f;
	bGlows = false;
	BaseEmissive.Reset();
}

void AAshlarPlacementSpot::Settle()
{
	AAshlarModelActor* Actor = Model.Get();
	UProceduralMeshComponent* Mesh = Actor ? Actor->Mesh.Get() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const FBox Local = Mesh->CalcBounds(FTransform::Identity).GetBox();
	const FVector Size = Local.GetSize();
	const double Height = FMath::Max(Size.Z, 1.0);
	const double Footprint = FMath::Max3(Size.X, Size.Y, 1.0);
	FitScale = static_cast<float>(FMath::Min(TargetHeight / Height, MaxFootprint / Footprint));

	// Where the model glows: the sections with an emissive material.
	FBox Glowing(ForceInit);
	BaseEmissive.Reset();
	for (int32 Section = 0; Section < Mesh->GetNumSections(); ++Section)
	{
		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Section));
		FLinearColor Emissive = FLinearColor::Black;
		if (MID)
		{
			MID->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("EmissiveFactor")), Emissive);
		}
		BaseEmissive.Add(Emissive);
		if (Emissive.GetLuminance() > 0.01f)
		{
			if (const FProcMeshSection* Data = Mesh->GetProcMeshSection(Section))
			{
				Glowing += Data->SectionLocalBox;
			}
		}
	}
	bGlows = Glowing.IsValid != 0;
	if (bGlows)
	{
		Light = NewObject<UPointLightComponent>(Actor, TEXT("PlacedLight"));
		Light->SetupAttachment(Mesh);
		Light->SetRelativeLocation(Glowing.GetCenter());
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(0.f);
		Light->SetLightColor(LightColor);
		Light->SetAttenuationRadius(LightRadius);
		Light->SetSourceRadius(2.5f);
		Light->SetSoftSourceRadius(3.f);
		Light->SetCastShadows(true);
		Light->SetVolumetricScatteringIntensity(2.f);
		Light->SetLightingChannels(true, false, false);
		Light->RegisterComponent();
	}
	Phase = EPhase::Settling;
	PhaseTime = 0.f;
}

void AAshlarPlacementSpot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PhaseTime += DeltaSeconds;
	const float Time = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.f;

	AAshlarModelActor* Actor = Model.Get();
	if (Phase == EPhase::Loading && Actor && Actor->Mesh && Actor->Mesh->GetNumSections() > 0)
	{
		Settle();
	}

	float Ignition = 0.f;
	if ((Phase == EPhase::Settling || Phase == EPhase::Lit) && Actor)
	{
		const float Landed = AshlarSpot::EaseOutCubic(PhaseTime / AshlarSpot::SettleSeconds);
		Actor->SetActorLocation(GetActorLocation() + FVector(0.0, 0.0, AshlarSpot::DropHeight * (1.f - Landed)));
		Actor->SetActorScale3D(FVector(FitScale * (0.94f + 0.06f * Landed)));
		const float Up = FMath::Clamp((PhaseTime - AshlarSpot::IgniteDelay) / AshlarSpot::IgniteSeconds, 0.f, 1.f);
		Ignition = FMath::SmoothStep(0.f, 1.f, Up);
		// The flame catches unsteadily, then settles to a slight flicker.
		const float Unsteady = FMath::Lerp(0.35f, 0.04f, Up);
		const float Level = Ignition * (1.f + Unsteady * AshlarSpot::Flicker(Time));
		if (Light)
		{
			Light->SetIntensity(LightCandela * Level);
		}
		if (Actor->Mesh)
		{
			for (int32 Section = 0; Section < BaseEmissive.Num() && Section < Actor->Mesh->GetNumSections(); ++Section)
			{
				UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Actor->Mesh->GetMaterial(Section));
				if (MID && BaseEmissive[Section].GetLuminance() > 0.01f)
				{
					MID->SetVectorParameterValue(TEXT("EmissiveFactor"), BaseEmissive[Section] * (0.08f + EmissiveBoost * Level));
				}
			}
		}
		if (Phase == EPhase::Settling && PhaseTime > AshlarSpot::IgniteDelay + AshlarSpot::IgniteSeconds)
		{
			Phase = EPhase::Lit;
		}
	}

	MarkerLevel = FMath::FInterpTo(MarkerLevel, Phase == EPhase::Empty ? 1.f : 0.f, DeltaSeconds, 3.f);
	if (MarkerMID)
	{
		const float Breathe = 0.8f + 0.2f * FMath::Sin(Time * 1.4f);
		MarkerMID->SetScalarParameterValue(TEXT("Glow"), MarkerGlow * MarkerLevel * Breathe);
	}
	// Once faded the mark is gone (an unlit ring at zero would read as a dark outline).
	Marker->SetVisibility(MarkerLevel > 0.01f);
}
