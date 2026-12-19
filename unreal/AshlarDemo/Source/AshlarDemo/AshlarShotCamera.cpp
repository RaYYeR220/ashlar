#include "AshlarShotCamera.h"

#include "CineCameraComponent.h"

AAshlarShotCamera::AAshlarShotCamera(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	if (UCineCameraComponent* Camera = GetCineCameraComponent())
	{
		// Fill any window: no letterbox; a 16:9 full-frame back.
		Camera->SetConstraintAspectRatio(false);
		Camera->Filmback.SensorWidth = 36.f;
		Camera->Filmback.SensorHeight = 20.25f;
		Camera->CurrentFocalLength = 35.f;
		Camera->CurrentAperture = 4.f;
		Camera->FocusSettings.FocusMethod = ECameraFocusMethod::Manual;
		Camera->FocusSettings.ManualFocusDistance = 500.f;
	}
}

void AAshlarShotCamera::BeginPlay()
{
	Super::BeginPlay();
	Home = GetActorTransform();
}

void AAshlarShotCamera::StartShot()
{
	SetActorTransform(Home);
	Elapsed = 0.f;
	bActive = true;
}

void AAshlarShotCamera::StopShot()
{
	bActive = false;
}

void AAshlarShotCamera::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bActive || DriftSeconds <= 0.f || (Drift.IsNearlyZero() && FMath::IsNearlyZero(DriftYaw)))
	{
		return;
	}
	Elapsed = FMath::Min(Elapsed + DeltaSeconds, DriftSeconds);
	// Ease in and out so the move starts and ends without a jolt.
	const float Alpha = FMath::InterpEaseInOut(0.f, 1.f, Elapsed / DriftSeconds, 2.f);
	const FRotator Rotation = Home.Rotator() + FRotator(0.0, DriftYaw * Alpha, 0.0);
	SetActorLocationAndRotation(Home.GetLocation() + Home.GetRotation().RotateVector(Drift * Alpha), Rotation);
}
