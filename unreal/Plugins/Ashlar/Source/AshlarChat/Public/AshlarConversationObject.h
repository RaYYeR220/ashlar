// UAshlarConversation: the conversation for Blueprints and UMG. Create one, bind an Ashlar OpenUI
// Surface widget, and call Send: each answer streams into the widget, and buttons in the answer
// that continue the conversation send the next turn by themselves.
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "UObject/Object.h"
#include "AshlarConversationObject.generated.h"

class FAshlarConversation;
class FAshlarMonidTools;
class UAshlarWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnAshlarAnswerFinished, int32, TurnIndex, const FString&, Program);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAshlarConversationHostEvent, const FAshlarHostEvent&, Event);

UCLASS(BlueprintType, meta = (DisplayName = "Ashlar Conversation"))
class ASHLARCHAT_API UAshlarConversation : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * A conversation over a standard library with the provider from Project Settings (Gateway,
	 * OpenAI-compatible, or Replay when no key is set). bWithMonid adds Monid's tools.
	 */
	UFUNCTION(BlueprintCallable, Category = "Ashlar", meta = (WorldContext = "Outer"))
	static UAshlarConversation* CreateAshlarConversation(UObject* Outer, EAshlarLibrary Library = EAshlarLibrary::Chat, bool bWithMonid = true);

	/** Streams every answer into this widget (the widget shows the latest answer). */
	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void BindWidget(UAshlarWidget* Widget);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	bool Send(const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	bool Regenerate();

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void Cancel();

	/** Saves the transcript as JSON (Saved/Ashlar/Transcripts) and returns the file path. */
	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	FString ExportTranscript() const;

	UFUNCTION(BlueprintPure, Category = "Ashlar")
	bool IsBusy() const;

	/** "Replay", "Live · <model>" or "Gateway · <model>". */
	UFUNCTION(BlueprintPure, Category = "Ashlar")
	FString GetModeLabel() const;

	/** Prompts with a recorded answer (useful in Replay mode). */
	UFUNCTION(BlueprintPure, Category = "Ashlar")
	TArray<FString> GetSuggestions(int32 Max = 6) const;

	UPROPERTY(BlueprintAssignable, Category = "Ashlar")
	FOnAshlarAnswerFinished OnAnswerFinished;

	/** Custom actions from answers (continue_conversation is handled here). */
	UPROPERTY(BlueprintAssignable, Category = "Ashlar")
	FOnAshlarConversationHostEvent OnHostEvent;

	TSharedPtr<FAshlarConversation> GetConversation() const { return Conversation; }
	TSharedPtr<FAshlarMonidTools> GetMonid() const { return Monid; }
	void Initialize(TSharedRef<FAshlarConversation> InConversation, TSharedPtr<FAshlarMonidTools> InMonid);

	virtual void BeginDestroy() override;

private:
	UFUNCTION()
	void HandleWidgetEvent(const FAshlarHostEvent& Event);

	TSharedPtr<FAshlarConversation> Conversation;
	TSharedPtr<FAshlarMonidTools> Monid;

	UPROPERTY()
	TWeakObjectPtr<UAshlarWidget> BoundWidget;
};
