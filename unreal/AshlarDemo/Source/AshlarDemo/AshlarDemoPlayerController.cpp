#include "AshlarDemoPlayerController.h"

#include "AshlarAssistantGameMode.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

namespace AshlarDemoInput
{
	static constexpr float LookDegreesPerUnit = 2.2f;
	static constexpr float MoveSpeed = 260.f;
}

AAshlarDemoPlayerController::AAshlarDemoPlayerController()
{
	bShowMouseCursor = true;
}

void AAshlarDemoPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	const FKey ShotKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ShotKeys); ++Index)
	{
		FInputKeyBinding Binding(FInputChord(ShotKeys[Index]), IE_Pressed);
		Binding.KeyDelegate.GetDelegateForManualSet().BindUObject(this, &AAshlarDemoPlayerController::ShotKey, Index);
		InputComponent->KeyBindings.Add(Binding);
	}
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AAshlarDemoPlayerController::HeroKey);
	InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AAshlarDemoPlayerController::HudKey);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AAshlarDemoPlayerController::ResetKey);
}

void AAshlarDemoPlayerController::ShotKey(int32 Index)
{
	if (AAshlarAssistantGameMode* Mode = GetWorld()->GetAuthGameMode<AAshlarAssistantGameMode>())
	{
		const TArray<FString> Shots = Mode->GetShotNames();
		if (Shots.IsValidIndex(Index))
		{
			Mode->Camera(Shots[Index], 2.f);
		}
	}
}

void AAshlarDemoPlayerController::HeroKey()
{
	if (AAshlarAssistantGameMode* Mode = GetWorld()->GetAuthGameMode<AAshlarAssistantGameMode>())
	{
		Mode->Camera(TEXT("hero"), 1.5f);
	}
}

void AAshlarDemoPlayerController::HudKey()
{
	if (AAshlarAssistantGameMode* Mode = GetWorld()->GetAuthGameMode<AAshlarAssistantGameMode>())
	{
		Mode->SetHudShown(!Mode->IsHudShown(), 0.6f);
	}
}

void AAshlarDemoPlayerController::ResetKey()
{
	if (AAshlarAssistantGameMode* Mode = GetWorld()->GetAuthGameMode<AAshlarAssistantGameMode>())
	{
		Mode->ResetStage();
	}
}

void AAshlarDemoPlayerController::BeginLook()
{
	bLooking = true;
	if (!bFreeView)
	{
		const FMinimalViewInfo View = PlayerCameraManager ? PlayerCameraManager->GetCameraCacheView() : FMinimalViewInfo();
		if (!FreeCamera)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			FreeCamera = GetWorld()->SpawnActor<ACameraActor>(View.Location, View.Rotation, Params);
		}
		if (FreeCamera)
		{
			FreeCamera->SetActorLocationAndRotation(View.Location, View.Rotation);
			FreeCamera->GetCameraComponent()->SetFieldOfView(View.FOV);
			FreeCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
			SetViewTarget(FreeCamera);
		}
		LookRotation = View.Rotation;
		Velocity = FVector::ZeroVector;
		bFreeView = true;
		if (AAshlarAssistantGameMode* Mode = GetWorld()->GetAuthGameMode<AAshlarAssistantGameMode>())
		{
			Mode->OnFreeLook();
		}
	}
}

void AAshlarDemoPlayerController::EndFreeLook()
{
	bLooking = false;
	bFreeView = false;
	Velocity = FVector::ZeroVector;
}

void AAshlarDemoPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	const bool bHeld = IsInputKeyDown(EKeys::RightMouseButton);
	if (bHeld && !bLooking)
	{
		BeginLook();
	}
	else if (!bHeld && bLooking)
	{
		bLooking = false;
	}
	if (!bFreeView || !FreeCamera)
	{
		return;
	}

	FVector Input = FVector::ZeroVector;
	if (bLooking)
	{
		float DeltaX = 0.f, DeltaY = 0.f;
		GetInputMouseDelta(DeltaX, DeltaY);
		LookRotation.Yaw += DeltaX * AshlarDemoInput::LookDegreesPerUnit;
		LookRotation.Pitch = FMath::Clamp(LookRotation.Pitch + DeltaY * AshlarDemoInput::LookDegreesPerUnit, -80.f, 80.f);
		Input.X = (IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::S) ? 1.f : 0.f);
		Input.Y = (IsInputKeyDown(EKeys::D) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::A) ? 1.f : 0.f);
		Input.Z = (IsInputKeyDown(EKeys::E) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::Q) ? 1.f : 0.f);
	}
	Velocity = FMath::VInterpTo(Velocity, Input.GetClampedToMaxSize(1.f) * AshlarDemoInput::MoveSpeed, DeltaTime, 8.f);
	const FVector Location = FreeCamera->GetActorLocation() + LookRotation.RotateVector(Velocity) * DeltaTime;
	FreeCamera->SetActorLocationAndRotation(Location, LookRotation);
}
