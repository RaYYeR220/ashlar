// The stage screen: a large glass panel floating in the workshop that shows the conversation's
// current answer as it streams, with its own runtime (the same chunks the chat panel gets), and
// lights the room with what it shows (a rect light textured by the panel's own pixels).
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "GameFramework/Actor.h"
#include "AshlarStageScreen.generated.h"

class FAshlarConversation;
class FAshlarToolHub;
class FAshlarReplayPlayer;
class SAshlarSurface;
class SScrollBox;
class STextBlock;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class URectLightComponent;
class UWidgetComponent;
struct FAshlarReplayRecord;

DECLARE_DELEGATE_OneParam(FOnAshlarStageEvent, const FAshlarHostEvent& /*Event*/);

UCLASS(meta = (DisplayName = "Ashlar Stage Screen"))
class AAshlarStageScreen : public AActor
{
	GENERATED_BODY()

public:
	AAshlarStageScreen();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<UWidgetComponent> Screen;

	/** Light the panel sheds on the room, textured by the panel's pixels. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<URectLightComponent> Glow;

	/** Panel resolution in Slate units. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	FIntPoint DrawSize = FIntPoint(1280, 960);

	/** Panel width in the world (cm); the height follows the draw size. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float WorldWidth = 300.f;

	/** Material for the glass (SlateUI texture, Power, Brightness). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<UMaterialInterface> ScreenMaterial;

	/** Glow intensity at full power (nits). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float GlowNits = 1200.f;

	/** Panel brightness while nothing streams (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float IdlePower = 0.55f;

	/** Use the panel's own pixels as the glow's source texture. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	bool bTexturedGlow = true;

	/** Shows every answer of the conversation (the Unreal profile, its tools per turn). */
	void Attach(const TSharedRef<FAshlarConversation>& InConversation, const TSharedPtr<FAshlarToolHub>& InTools);
	/** Plays a recorded answer on the panel only, in its own library (playground replays). */
	void PlayRecord(const FAshlarReplayRecord& Record, float Speed);
	/** Presses the first button whose label contains `Label`, as a click would. */
	bool PressButton(const FString& Label);
	/** Back to the idle card. */
	void ShowIdle();

	void SetOnHostEvent(FOnAshlarStageEvent InHandler) { OnHostEvent = MoveTemp(InHandler); }
	TSharedPtr<SAshlarSurface> GetSurface() const { return Surface; }
	bool IsStreaming() const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	TSharedRef<SWidget> BuildContent();
	void BeginAnswer(int32 TurnIndex);
	void SetLibrary(EAshlarLibrary InLibrary);
	void ApplySize();
	FText GetStatusText() const;
	FSlateColor GetDotColor() const;

	TSharedPtr<SAshlarSurface> Surface;
	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SWidget> Content;
	TWeakPtr<FAshlarConversation> Conversation;
	TSharedPtr<FAshlarToolHub> Tools;
	TSharedPtr<FAshlarReplayPlayer> Player;
	FOnAshlarStageEvent OnHostEvent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenMID;

	int32 ActiveTurn = INDEX_NONE;
	EAshlarLibrary ShownLibrary = EAshlarLibrary::Chat;
	bool bCustomLibrary = false;
	FString Prompt;
	FString Source;
	/** The model's latest tool step, shown until the answer starts streaming. */
	FString Step;
	double StartSeconds = 0.0;
	double EndSeconds = 0.0;
	int32 Chunks = 0;
	float Power = 0.f;
	float TargetPower = 0.f;
	float HoldScrollUntil = 0.f;
	bool bGlowTextured = false;
};
