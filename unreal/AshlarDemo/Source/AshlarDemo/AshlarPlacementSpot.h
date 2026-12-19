// A marked spot in the workshop where @PlaceInWorld puts a model: the model is fitted to the
// spot's size, settles onto it, and lights up. A model with an emissive part (a lantern) gets a
// light where it glows, so the generated UI adds a real light source to the level.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshlarPlacementSpot.generated.h"

class AAshlarModelActor;
class UPointLightComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

UCLASS(meta = (DisplayName = "Ashlar Placement Spot"))
class AAshlarPlacementSpot : public AActor
{
	GENERATED_BODY()

public:
	AAshlarPlacementSpot();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<USceneComponent> Root;

	/** The mark on the surface (its material's Glow parameter fades when a model lands). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<UStaticMeshComponent> Marker;

	/** Spots are filled in this order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	int32 Order = 0;

	/** The placed model's height (cm); its footprint stays within MaxFootprint. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float TargetHeight = 44.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float MaxFootprint = 40.f;

	/** Yaw of the model on the spot (degrees, relative to the spot). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float ModelYaw = 20.f;

	/** The light a glowing model gets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar|Light")
	FLinearColor LightColor = FLinearColor(1.f, 0.56f, 0.22f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar|Light")
	float LightCandela = 140.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar|Light")
	float LightRadius = 1400.f;

	/** Emissive parts glow this much brighter in the level than in the file. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar|Light")
	float EmissiveBoost = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float MarkerGlow = 1.f;

	/** Puts a model on the spot (replacing the one there). */
	AAshlarModelActor* Place(const FString& Url, const FString& Label);
	void Clear();
	bool IsOccupied() const { return Model.IsValid(); }
	/** The model has loaded and is lit. */
	bool IsSettled() const { return Phase == EPhase::Lit; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	enum class EPhase : uint8 { Empty, Loading, Settling, Lit };

	void Settle();

	TWeakObjectPtr<AAshlarModelActor> Model;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MarkerMID;

	/** The file's emissive per section (the glow is scaled from it). */
	TArray<FLinearColor> BaseEmissive;
	EPhase Phase = EPhase::Empty;
	float PhaseTime = 0.f;
	float FitScale = 1.f;
	float MarkerLevel = 1.f;
	bool bGlows = false;
};
