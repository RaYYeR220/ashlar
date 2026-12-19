// AAshlarPanelActor: an OpenUI surface on a panel in the world. A UWidgetComponent shows a
// UAshlarWidget; feed it text the same way (AppendChunk / EndStream / SetProgram).
//
// Input: the component receives hardware input, so the mouse cursor works on the panel when
// the player controller shows it. For VR controllers or a gamepad, add a
// UWidgetInteractionComponent to the pawn and point it at the panel.
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "AshlarWidget.h"
#include "GameFramework/Actor.h"
#include "AshlarPanelActor.generated.h"

class UWidgetComponent;

UCLASS(meta = (DisplayName = "Ashlar OpenUI Panel"))
class ASHLARRENDERER_API AAshlarPanelActor : public AActor
{
	GENERATED_BODY()

public:
	AAshlarPanelActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ashlar")
	TObjectPtr<UWidgetComponent> Panel;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	EAshlarLibrary Library = EAshlarLibrary::Chat;

	/** Panel resolution in slate units (the world size follows the component's scale). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	FIntPoint DrawSize = FIntPoint(1280, 800);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar", meta = (MultiLine = true))
	FString InitialProgram;

	UPROPERTY(BlueprintAssignable, Category = "Ashlar")
	FOnAshlarHostEventDynamic OnHostEvent;

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void SetProgram(const FString& Text, bool bIsStreaming);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void AppendChunk(const FString& Chunk);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void EndStream();

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void Reset();

	UFUNCTION(BlueprintPure, Category = "Ashlar")
	UAshlarWidget* GetSurfaceWidget() const { return Surface; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleHostEvent(const FAshlarHostEvent& Event);

	UPROPERTY(Transient)
	TObjectPtr<UAshlarWidget> Surface;
};
