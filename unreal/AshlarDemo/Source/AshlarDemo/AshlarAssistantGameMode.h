#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/GameModeBase.h"
#include "AshlarAssistantGameMode.generated.h"

class AAshlarPlacementSpot;
class AAshlarShotCamera;
class AAshlarStageScreen;
class FAshlarConversation;
class FAshlarMonidTools;
class FAshlarReplayLibrary;
class FAshlarToolHub;
class SAshlarChatPanel;
class SBox;
struct FAshlarHostEvent;

/**
 * The in-game assistant in the workshop: the chat on the right, the level on the left. Every
 * answer streams into the chat and onto the stage screen in the room; Monid brings live data and
 * generated 3D props, and "Place in level" puts a prop on the bench's marked spot, where it
 * lights up. A director drives the cameras, the chat panel and recorded answers for capture:
 *
 *   Ashlar.Demo.Play <replay> [speed]     Ashlar.Demo.Camera <shot> [seconds]
 *   Ashlar.Demo.Press <label>             Ashlar.Demo.Hud show|hide|toggle
 *   Ashlar.Demo.Run <sequence>            Ashlar.Demo.Reset        Ashlar.Demo.Shots
 *
 * Scripted screenshots: -AshlarShots=<dir> -AshlarScript=studio|hero|lantern|game|wide|monid|model|news
 */
UCLASS()
class AAshlarAssistantGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAshlarAssistantGameMode();

	/** A recorded answer: chat and Unreal replays go through the conversation (chat and stage), others play on the stage. */
	bool PlayReplay(const FString& Id, float Speed = 1.f);
	/** Moves to a named shot (0 seconds cuts). */
	bool Camera(const FString& Shot, float BlendSeconds = 2.f);
	void SetHudShown(bool bShown, float Seconds = 0.6f);
	bool IsHudShown() const { return HudTarget > 0.5f; }
	/** Presses a button of the latest answer in the chat and on the stage (their tool calls are shared). */
	bool Press(const FString& Label);
	/** A fresh conversation, an idle stage, empty spots. */
	void ResetStage();
	/** Runs a named sequence of director steps (the money shots). */
	bool RunSequence(const FString& Name);
	TArray<FString> GetShotNames() const;
	static TArray<FString> GetSequenceNames();
	/** The player took the camera (free look). */
	void OnFreeLook();

	virtual void Tick(float DeltaSeconds) override;

protected:
	/** Sets up after every actor of the level has begun play (the shots, the stage screen). */
	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void BuildConversation(float InReplaySpeed);
	void HandleHostEvent(const FAshlarHostEvent& Event, bool bFromStage);
	FVector NextPlacement();
	void StartSteps(const TArray<FString>& Commands);
	bool TickScript(float DeltaTime);
	/** The type: step: clicks the first text field of the latest answer and types Text into it. */
	bool TypeIntoAnswer(const FString& Text, float DeltaTime);
	bool IsAnswering() const;
	float GetHudWidth() const;

	TSharedPtr<FAshlarReplayLibrary> Replays;
	TSharedPtr<FAshlarConversation> Conversation;
	TSharedPtr<FAshlarMonidTools> Monid;
	TSharedPtr<FAshlarToolHub> Tools;
	TSharedPtr<SAshlarChatPanel> Panel;
	TSharedPtr<SBox> PanelBox;
	TSharedPtr<SWidget> Root;
	float ReplaySpeed = 1.f;

	TWeakObjectPtr<AAshlarStageScreen> Stage;
	TArray<TWeakObjectPtr<AAshlarPlacementSpot>> Spots;
	TArray<TWeakObjectPtr<AAshlarShotCamera>> Shots;
	TWeakObjectPtr<AAshlarShotCamera> ActiveShot;
	int32 Placed = 0;
	FString LastPlacedUrl;
	double LastPlacedSeconds = -100.0;

	float HudAlpha = 1.f;
	float HudTarget = 1.f;
	float HudSeconds = 0.6f;

	struct FStep
	{
		/** A director step: "play:<id>[@speed]", "camera:<shot>[@seconds]", "press:<label>", "wait:<s>", "idle", "shot:<name>", ... */
		FString Command;
	};
	TArray<FStep> Steps;
	int32 StepIndex = 0;
	float StepClock = 0.f;
	FString ShotDirectory;
	FTSTicker::FDelegateHandle ScriptTicker;
	/** type:<text>: characters typed so far (INDEX_NONE until the field is clicked), and when it was. */
	int32 TypedChars = INDEX_NONE;
	float TypeStartClock = 0.f;

	/** perf:<seconds> samples. */
	int32 PerfFrames = 0;
	double PerfFrameMs = 0.0;
	double PerfGpuMs = 0.0;
	double PerfGameMs = 0.0;
	double PerfRenderMs = 0.0;
	double PerfWorstMs = 0.0;
};
