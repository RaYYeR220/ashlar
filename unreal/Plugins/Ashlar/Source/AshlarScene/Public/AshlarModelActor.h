// A model placed in a level from a URL (what @PlaceInWorld spawns): a procedural mesh built
// from the GLB once it has loaded, standing on its lowest point.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshlarModelActor.generated.h"

class UProceduralMeshComponent;

UCLASS()
class ASHLARSCENE_API AAshlarModelActor : public AActor
{
	GENERATED_BODY()

public:
	AAshlarModelActor();

	/** Loads the model; the mesh appears when it has loaded. */
	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void LoadModel(const FString& Url);

	/** Spawns an actor for the model at a point (its base on the point). */
	static AAshlarModelActor* Spawn(UWorld* World, const FString& Url, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	FString ModelUrl;

	/** Largest size the model may have in the level (it is scaled down to fit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ashlar")
	float MaxSize = 300.f;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Created;
};
