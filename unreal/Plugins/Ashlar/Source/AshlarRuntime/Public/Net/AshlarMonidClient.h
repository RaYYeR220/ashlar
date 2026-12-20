// Monid (https://monid.ai) client: discover and inspect tool endpoints, run them with a cost
// ceiling, poll async runs, and keep a per-session budget that refuses calls before they
// are sent. Every run yields a typed receipt the UI can show next to the data it produced.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Net/AshlarHttpTransport.h"

struct FAshlarMonidError
{
	/** Monid errorCode (MAX_COST_EXCEEDED, RATE_LIMITED, ...) or a client code (SESSION_BUDGET_EXCEEDED, NETWORK_ERROR, POLL_TIMEOUT). */
	FString Code;
	FString Message;
	int32 HttpStatus = 0;

	bool IsSet() const { return !Code.IsEmpty(); }
};

/** Another member of an endpoint's group (same provider, same input): its free tier, a promotion, or the regular price. */
struct FAshlarMonidAlternative
{
	FString Endpoint;
	FString Label;
	TArray<FString> Tags;
	double PriceUsd = 0.0;
	FString Limits;
};

struct FAshlarMonidEndpoint
{
	FString Provider;
	FString ProviderName;
	FString Endpoint;
	/** displayName; falls back to the endpoint path. */
	FString DisplayName;
	FString Description;
	/** inspect's summary: what the output holds (field names) and how the price varies. */
	FString Summary;
	/** PER_CALL, PER_RESULT, TIERED, PER_UNIT_MATRIX, ... */
	FString PriceType;
	/** Nominal price in USD (for PER_RESULT, per result; for tiers and variants, the lowest). */
	double PriceUsd = 0.0;
	/** Tier and variant prices with the input that selects them ("Texture: +$0.10 when texture=true"). */
	TArray<FString> PriceOptions;
	double Score = 0.0;
	TArray<FString> Tags;
	/** healthy / stable / degraded / outage / unknown; empty means no data (never "healthy"). */
	FString Health;
	TOptional<double> P50Ms;
	TOptional<double> P95Ms;
	TArray<FString> Categories;
	TArray<FAshlarMonidAlternative> Alternatives;
	/** On an offer (free tier, promotion): its label, the regular endpoint and its limits. */
	FString OfferLabel;
	FString OfferRegularEndpoint;
	FString OfferLimits;

	bool IsFree() const { return Tags.Contains(TEXT("free")) || (PriceType == TEXT("PER_CALL") && PriceUsd <= 0.0 && !PriceType.IsEmpty()); }

	// Inspect only.
	FString Method;
	TSharedPtr<FJsonObject> Input;
	FString DocUrl;
	TArray<FString> Notes;
};

struct FAshlarMonidReceipt
{
	FString Provider;
	FString Endpoint;
	FString RunId;
	/** COMPLETED, FAILED, BLOCKED, STOPPED, TIMED_OUT, or REFUSED when the budget stopped it locally. */
	FString Status;
	double CostUsd = 0.0;
	double MaxCostUsd = 0.0;
	double LatencyMs = 0.0;
	FString IdempotencyKey;
	/** X-Monid-Tenant the run was sent with. */
	FString Tenant;
	/** HTTP status the provider answered with (COMPLETED runs). */
	int32 ProviderHttpStatus = 0;
	/** Error code when the run did not complete (RATE_LIMITED, MAX_COST_EXCEEDED, ...). */
	FString ErrorCode;
	/** The endpoint's health when it was chosen (from discover/inspect), if known. */
	FString Health;
	/** Set on a retry: the run it replaced and why ("sft /free/search: RATE_LIMITED"). */
	FString FailoverFrom;
	FDateTime Timestamp;

	bool IsCompleted() const { return Status == TEXT("COMPLETED") && (ProviderHttpStatus == 0 || (ProviderHttpStatus >= 200 && ProviderHttpStatus < 300)); }
};

struct FAshlarMonidRunRequest
{
	FString Provider;
	FString Endpoint;
	TSharedPtr<FJsonObject> Body;
	TSharedPtr<FJsonObject> QueryParams;
	TSharedPtr<FJsonObject> PathParams;
	/** Per-call ceiling in USD; unset uses the client default. Never above the remaining budget. */
	TOptional<double> MaxCostUsd;
	/** Same key, same run: retries never double charge. Generated when empty. */
	FString IdempotencyKey;
	/** Overrides the client's tenant for this run (X-Monid-Tenant). */
	FString Tenant;
	FString Tag;
};

struct FAshlarMonidDiscoverRequest
{
	/** Natural-language search ("subreddit top posts"). */
	FString Query;
	int32 Limit = 5;
	/** Only endpoints carrying any of these tags: free, promotion, no-markup. */
	TArray<FString> Tags;
	/** Only endpoints without side effects. */
	TOptional<bool> bReadonly;
};

struct FAshlarMonidRunResult
{
	bool bSucceeded = false;
	FAshlarMonidReceipt Receipt;
	/** Provider body on COMPLETED. */
	TSharedPtr<FJsonValue> Output;
	int32 ProviderHttpStatus = 0;
	FAshlarMonidError Error;
};

struct FAshlarMonidDiscoverResult
{
	bool bSucceeded = false;
	TArray<FAshlarMonidEndpoint> Endpoints;
	/** Matches before the limit, when the server says. */
	int32 Total = 0;
	/** The key-less public catalog answered (no ranking, no health metrics). */
	bool bPublicCatalog = false;
	FAshlarMonidError Error;
};

struct FAshlarMonidInspectResult
{
	bool bSucceeded = false;
	FAshlarMonidEndpoint Endpoint;
	FAshlarMonidError Error;
};

class ASHLARRUNTIME_API FAshlarMonidClient : public TSharedFromThis<FAshlarMonidClient>
{
public:
	struct FConfig
	{
		FString BaseUrl = TEXT("https://api.monid.ai");
		FString ApiKey;
		/** Sent as X-Monid-Tenant when set (per end-user sub-accounts). */
		FString Tenant;
		double SessionBudgetUsd = 1.0;
		double DefaultMaxCostUsd = 0.05;
		float RequestTimeoutSeconds = 30.f;
		/** A synchronous run is waited for (Monid answers 408 past its own time budget). */
		float RunTimeoutSeconds = 90.f;
		float PollIntervalSeconds = 1.f;
		float PollTimeoutSeconds = 120.f;
	};

	static TSharedRef<FAshlarMonidClient> Create(FConfig Config, TSharedRef<IAshlarHttpTransport> Transport = FAshlarHttpTransport::Create());
	static TSharedRef<FAshlarMonidClient> CreateFromSettings(TSharedRef<IAshlarHttpTransport> Transport = FAshlarHttpTransport::Create());

	FAshlarMonidClient(FConfig InConfig, TSharedRef<IAshlarHttpTransport> InTransport);

	/** Ranked endpoint cards (POST /v1/discover/endpoints): price, tags, health, p50/p95, alternatives. */
	void Discover(const FAshlarMonidDiscoverRequest& Request, TFunction<void(const FAshlarMonidDiscoverResult&)> OnDone);
	void Discover(const FString& Query, int32 Limit, TFunction<void(const FAshlarMonidDiscoverResult&)> OnDone);
	/** The public catalog (GET /public/v1/endpoints): needs no key. */
	void BrowsePublic(const FAshlarMonidDiscoverRequest& Request, TFunction<void(const FAshlarMonidDiscoverResult&)> OnDone);
	void Inspect(const FString& Provider, const FString& Endpoint, TFunction<void(const FAshlarMonidInspectResult&)> OnDone);

	/**
	 * Runs an endpoint. The ceiling (maxCost) is reserved against the session budget before the
	 * request leaves; a call that could exceed the budget is refused without being sent.
	 * Async runs (HTTP 202 or a non-terminal status) are polled until they finish.
	 */
	void Run(const FAshlarMonidRunRequest& Request, TFunction<void(const FAshlarMonidRunResult&)> OnDone);

	// Budget ----------------------------------------------------------------------------

	double GetSessionBudgetUsd() const { return Config.SessionBudgetUsd; }
	double GetSpentUsd() const { return SpentUsd; }
	/** Ceilings of runs still in flight. */
	double GetReservedUsd() const { return ReservedUsd; }
	/** Runs sent and not finished yet (polling included). */
	int32 GetRunsInFlight() const { return RunsInFlight; }
	double GetRemainingUsd() const { return FMath::Max(0.0, Config.SessionBudgetUsd - SpentUsd - ReservedUsd); }
	bool CanAfford(double MaxCostUsd) const;
	void ResetSession(double NewBudgetUsd);

	const TArray<FAshlarMonidReceipt>& GetReceipts() const { return Receipts; }
	const FConfig& GetConfig() const { return Config; }
	bool HasApiKey() const { return !Config.ApiKey.IsEmpty(); }
	void SetTenant(const FString& InTenant) { Config.Tenant = InTenant; }
	/** Called with every finished receipt (refusals included), after the run's own callback. */
	TFunction<void(const FAshlarMonidReceipt&)> OnReceipt;

	/** A tenant id Monid accepts: 1-128 of A-Z a-z 0-9 . _ : @ -, not tnt_..., main or workspace. */
	static FString SanitizeTenant(const FString& Raw);

	/** Money as Monid sends it: a bare USD number, {value, currency} or a nested {amount}. */
	static double ParseMoneyUsd(const TSharedPtr<FJsonValue>& Value);
	static FAshlarMonidEndpoint ParseEndpoint(const TSharedPtr<FJsonObject>& Json);
	static FAshlarMonidError ParseError(const FAshlarHttpResponse& Response);
	static bool IsTerminalStatus(const FString& Status);

private:
	struct FRunState
	{
		FAshlarMonidRunRequest Request;
		FAshlarMonidReceipt Receipt;
		double StartSeconds = 0.0;
		TFunction<void(const FAshlarMonidRunResult&)> OnDone;
	};

	FAshlarHttpRequest MakeRequest(const FString& Verb, const FString& Path, const TSharedPtr<FJsonObject>& Body, const FString& TenantOverride = FString()) const;
	static void ParseDiscoverResponse(const FAshlarHttpResponse& Response, FAshlarMonidDiscoverResult& Result);
	void HandleRunResponse(TSharedRef<FRunState> State, const FAshlarHttpResponse& Response);
	void Poll(TSharedRef<FRunState> State);
	void FinishRun(TSharedRef<FRunState> State, FAshlarMonidRunResult Result, double ChargedUsd);

	FConfig Config;
	TSharedRef<IAshlarHttpTransport> Transport;
	double SpentUsd = 0.0;
	double ReservedUsd = 0.0;
	int32 RunsInFlight = 0;
	TArray<FAshlarMonidReceipt> Receipts;
};
