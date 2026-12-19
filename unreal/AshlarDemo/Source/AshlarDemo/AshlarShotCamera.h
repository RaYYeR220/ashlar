// A named camera position for the demo director (Ashlar.Demo.Camera <name>). While it is the
// active shot it drifts slowly along `Drift` (a dolly move), from where it was placed.
#pragma once

#include "CoreMinimal.h"
#include "CineCameraActor.h"
#include "AshlarShotCamera.generated.h"

UCLASS(meta = (DisplayName = "Ashlar Shot Camera"))
class AAshlarShotCamera : public ACineCameraActor
{
	GENERATED_BODY()

public:
	AAshlarShotCamera(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	FString ShotName;

	/** Key 1..9 picks shots in this order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	int32 Order = 0;

	/** Movement over the whole drift, in the camera's own axes (x forward, y right, z up), cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	FVector Drift = FVector::ZeroVector;

	/** Yaw turned over the whole drift (degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float DriftYaw = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float DriftSeconds = 14.f;

	/** Back to the placed position, then start drifting. */
	void StartShot();
	void StopShot();

	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return false; }

protected:
	virtual void BeginPlay() override;

private:
	FTransform Home;
	float Elapsed = 0.f;
	bool bActive = false;
};
