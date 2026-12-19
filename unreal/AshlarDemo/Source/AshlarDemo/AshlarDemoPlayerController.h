// The workshop's player: the cursor is free for the chat and the stage screen; hold the right
// mouse button over the level to look around (WASD/QE move while held); keys drive the director.
//
//   1..9  camera shots in order       F  back to the hero shot       H  chat panel in/out
//   R     reset the stage              Right mouse  look around
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "AshlarDemoPlayerController.generated.h"

class ACameraActor;

UCLASS()
class AAshlarDemoPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AAshlarDemoPlayerController();

	/** Leaves free look (the director takes the view back). */
	void EndFreeLook();
	bool IsFreeLooking() const { return bLooking || bFreeView; }

	virtual void PlayerTick(float DeltaTime) override;

protected:
	virtual void SetupInputComponent() override;

private:
	void BeginLook();
	void ShotKey(int32 Index);
	void HeroKey();
	void HudKey();
	void ResetKey();

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> FreeCamera;

	FRotator LookRotation = FRotator::ZeroRotator;
	FVector Velocity = FVector::ZeroVector;
	bool bLooking = false;
	bool bFreeView = false;
};
