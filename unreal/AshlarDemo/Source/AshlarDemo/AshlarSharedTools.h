// The stage screen shows the same answer as the chat panel, with its own runtime. Both run the
// answer's Query() and Mutation() calls; this tool set sits in front of the real one (Monid) and
// lets the second caller of an identical program call share the first one's run, so a query is
// sent once, a run is charged once and the answer gets one receipt.
#pragma once

#include "CoreMinimal.h"
#include "AshlarToolSet.h"

class FAshlarSharedTools final : public IAshlarToolSet
{
public:
	explicit FAshlarSharedTools(TSharedRef<IAshlarToolSet> InInner, double InShareSeconds = 6.0)
		: Inner(MoveTemp(InInner)), ShareSeconds(InShareSeconds)
	{
	}

	virtual void GetTools(TArray<FAshlarToolSpec>& OutTools) const override { Inner->GetTools(OutTools); }
	virtual void GetPromptRules(TArray<FString>& OutRules) const override { Inner->GetPromptRules(OutRules); }
	virtual FString Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const override
	{
		return Inner->Summarize(Name, Args, Outcome);
	}
	virtual void ObserveResult(const FString& Name, const FString& ResultJson) override { Inner->ObserveResult(Name, ResultJson); }
	virtual void Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done) override;

	/** Calls that reached the inner set, and calls answered from a shared run (tests, logs). */
	int32 GetForwardedCount() const { return Forwarded; }
	int32 GetSharedCount() const { return Shared; }

private:
	struct FEntry
	{
		bool bPending = true;
		double FinishedAt = 0.0;
		FAshlarToolOutcome Outcome;
		TArray<FAshlarToolDone> Waiting;
	};

	static FString KeyOf(const FString& Name, const TSharedPtr<FJsonObject>& Args, int32 TurnIndex);
	void Prune(double Now);

	TSharedRef<IAshlarToolSet> Inner;
	double ShareSeconds = 6.0;
	TMap<FString, TSharedRef<FEntry>> Entries;
	int32 Forwarded = 0;
	int32 Shared = 0;
};
