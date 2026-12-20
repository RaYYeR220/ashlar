// Monid as the tool layer of a conversation (https://monid.ai: one key, thousands of paid and
// free data and action endpoints).
//
//   Model, before it writes UI (free):  monid_discover(query, tags?)  monid_inspect(provider, endpoint)
//   Program, while it is on screen:     Query("monid_run", {provider, endpoint, input}, {rows: []})
//                                       Mutation("monid_run", {provider, endpoint, input, maxCost})
//
// Every run is capped (maxCost, never above the per-call ceiling), checked against the session
// budget before it is sent, carries an Idempotency-Key (the same request inside one user action
// is the same run) and the player's X-Monid-Tenant, is polled when asynchronous, and fails over
// once to the endpoint's alternative (free tier <-> regular price, same input) when it is rate
// limited or the provider fails. Each run yields a receipt: it is part of the tool result the
// program reads, and goes to OnReceipt for the host's cost strip.
//
// Without a key, discovery uses Monid's public catalog and runs are refused with a reason. In
// replay mode, runs are answered from recorded exchanges through the same client code.
#pragma once

#include "CoreMinimal.h"
#include "AshlarReplay.h"
#include "AshlarToolSet.h"
#include "Net/AshlarMonidClient.h"

struct FAshlarMonidToolsConfig
{
	FString BaseUrl = TEXT("https://api.monid.ai");
	FString ApiKey;
	/** X-Monid-Tenant for every run (one per player or editor user). */
	FString Tenant;
	double SessionBudgetUsd = 1.0;
	/** Ceiling for one run; programs may ask for less. */
	double MaxCostPerCallUsd = 0.30;
	bool bPreferFree = true;
	/** Answer runs from recorded exchanges (and label receipts as replayed). */
	bool bReplay = false;
	TArray<FAshlarReplayExchange> ReplayExchanges;
	float ReplaySpeed = 1.f;
	/** Tests: the transport for every request. Empty: HTTP (or the replay transport). */
	TSharedPtr<IAshlarHttpTransport> Transport;
	/** Seconds in which an identical request counts as the same user action (same Idempotency-Key). */
	double SameActionSeconds = 30.0;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAshlarMonidReceipt, int32 /*TurnIndex*/, const FAshlarMonidReceipt& /*Receipt*/);

class ASHLARCHAT_API FAshlarMonidTools final : public IAshlarToolSet
{
public:
	static TSharedRef<FAshlarMonidTools> Create(FAshlarMonidToolsConfig Config);
	/** Endpoint, key, budget and ceiling from Project Settings; the tenant from settings or the player id. */
	static FAshlarMonidToolsConfig ConfigFromSettings(bool bReplay, const FString& DefaultTenant);

	explicit FAshlarMonidTools(FAshlarMonidToolsConfig InConfig);

	// IAshlarToolSet
	virtual void GetTools(TArray<FAshlarToolSpec>& OutTools) const override;
	virtual void Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done) override;
	virtual void GetPromptRules(TArray<FString>& OutRules) const override;
	virtual FString Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const override;

	/** A replayed model call: learn the endpoints it found (prices, health, alternatives) for later runs. */
	virtual void ObserveResult(const FString& Name, const FString& ResultJson) override;

	FOnAshlarMonidReceipt& OnReceipt() { return ReceiptEvent; }
	FAshlarMonidClient& GetClient() const { return *Client; }
	const FAshlarMonidToolsConfig& GetConfig() const { return Config; }
	bool IsReplay() const { return Config.bReplay; }
	bool CanRun() const { return Config.bReplay || !Config.ApiKey.IsEmpty(); }
	double GetSpentUsd() const { return Client->GetSpentUsd(); }
	double GetBudgetUsd() const { return Client->GetSessionBudgetUsd(); }
	double GetRemainingUsd() const { return Client->GetRemainingUsd(); }
	/** Run exchanges (POST /v1/run, GET /v1/runs/{id}) recorded by a live session, for saving it as a replay. */
	TArray<FAshlarReplayExchange> GetRecordedExchanges() const;
	/** Runs sent and not finished yet. */
	int32 GetRunsInFlight() const;

	/** A cached endpoint card ("provider endpoint"), if discover or inspect returned it. */
	const FAshlarMonidEndpoint* FindCard(const FString& Provider, const FString& Endpoint) const;

	/** The first list of records in a provider's output (what tables and charts bind to). */
	static TArray<TSharedPtr<FJsonValue>> ExtractRows(const TSharedPtr<FJsonValue>& Output);
	/** A downloadable 3D model (GLB/glTF) in a provider's output, or empty. */
	static FString ExtractModelUrl(const TSharedPtr<FJsonValue>& Output);
	/** Whether a failed run is worth one retry on an alternative endpoint. */
	static bool ShouldFailOver(const FAshlarMonidRunResult& Result);
	/** "$0.0013/call", "free", "$0.20". */
	static FString FormatPrice(const FAshlarMonidEndpoint& Card);
	static TSharedRef<FJsonObject> ReceiptJson(const FAshlarMonidReceipt& Receipt);

private:
	void Discover(const TSharedPtr<FJsonObject>& Args, FAshlarToolDone Done);
	void Inspect(const TSharedPtr<FJsonObject>& Args, FAshlarToolDone Done);
	void Run(const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done);

	void Remember(const FAshlarMonidEndpoint& Card);
	TSharedRef<FJsonObject> CardJson(const FAshlarMonidEndpoint& Card, bool bDetail) const;
	FString IdempotencyKeyFor(int32 Turn, const FString& Provider, const FString& Endpoint, const FString& InputJson);
	void Refuse(int32 Turn, const FString& Provider, const FString& Endpoint, const FString& Code, const FString& Message, double MaxCost, const FAshlarToolDone& Done);
	void Finish(int32 Turn, const FAshlarMonidRunResult& Result, const FAshlarToolDone& Done);

	struct FSameAction
	{
		FString Key;
		double Seconds = 0.0;
	};

	FAshlarMonidToolsConfig Config;
	TSharedPtr<FAshlarMonidClient> Client;
	TSharedPtr<FAshlarMonidClient> PublicClient;
	TSharedPtr<FAshlarRecordingHttpTransport> Recorder;
	TMap<FString, FAshlarMonidEndpoint> Cards;
	TMap<FString, FSameAction> SameActions;
	FString SessionId;
	int32 KeySerial = 0;
	FOnAshlarMonidReceipt ReceiptEvent;
};
