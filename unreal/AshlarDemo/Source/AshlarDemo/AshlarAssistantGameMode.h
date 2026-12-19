#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/GameModeBase.h"
#include "AshlarAssistantGameMode.generated.h"

class SAshlarChatPanel;
struct FAshlarHostEvent;

/**
 * The in-game assistant: the level on the left, the chat on the right. Answers are native
 * panels; Monid brings live data and generated 3D props, and "Place in level" drops a prop in
 * front of the camera.
 *
 * Scripted screenshots (light and dark):
 *   -AshlarShots=<dir> -AshlarScript=monid|model|replay
 */
UCLASS()
class AAshlarAssistantGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAshlarAssistantGameMode();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void HandleHostEvent(const FAshlarHostEvent& Event);
	FVector NextPlacement();
	bool TickScript(float DeltaTime);

	struct FStep
	{
		/** "ask:<prompt>", "press:<label>", "wait:<seconds>", "idle", "shot:<name>". */
		FString Command;
	};

	TSharedPtr<SAshlarChatPanel> Panel;
	TSharedPtr<SWidget> Root;
	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	int32 Placed = 0;

	TArray<FStep> Steps;
	int32 StepIndex = 0;
	float StepClock = 0.f;
	FString ShotDirectory;
	FTSTicker::FDelegateHandle ScriptTicker;
};
