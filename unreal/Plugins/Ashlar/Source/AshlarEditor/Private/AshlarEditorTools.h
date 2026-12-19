// The open level and the project's assets as tools: the model reads them before it writes UI,
// and generated programs query them live (Query) or act on them (Mutation: select, focus).
#pragma once

#include "CoreMinimal.h"
#include "AshlarToolSet.h"

class UWorld;

class FAshlarEditorTools final : public IAshlarToolSet
{
public:
	/** World: the editor world when empty (tests pass their own). */
	explicit FAshlarEditorTools(TFunction<UWorld*()> InGetWorld = nullptr);

	virtual void GetTools(TArray<FAshlarToolSpec>& OutTools) const override;
	virtual void Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done) override;
	virtual void GetPromptRules(TArray<FString>& OutRules) const override;
	virtual FString Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const override;

	FAshlarToolOutcome ListActors(const TSharedPtr<FJsonObject>& Args) const;
	FAshlarToolOutcome LevelStats() const;
	FAshlarToolOutcome FindAssets(const TSharedPtr<FJsonObject>& Args) const;
	FAshlarToolOutcome SelectActor(const TSharedPtr<FJsonObject>& Args, bool bFocus) const;

private:
	UWorld* GetWorld() const;
	class AActor* FindActor(const FString& Name) const;

	TFunction<UWorld*()> WorldGetter;
};
