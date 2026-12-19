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

struct FAshlarMonidEndpoint
{
	FString Provider;
	FString ProviderName;
	FString Endpoint;
	FString Description;
	/** PER_CALL, PER_RESULT, ... */
	FString PriceType;
	/** Nominal price in USD (for PER_RESULT, per result). */
	double PriceUsd = 0.0;
	double Score = 0.0;
	TArray<FString> Tags;
	/** healthy / stable / degraded / outage / unknown; empty means no data (never "healthy"). */
	FString Health;
	TOptional<double> P50Ms;
	TOptional<double> P95Ms;

	// Inspect only.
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
	FDateTime Timestamp;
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
	FString Tag;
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
		float PollIntervalSeconds = 1.f;
		float PollTimeoutSeconds = 120.f;
	};

	static TSharedRef<FAshlarMonidClient> Create(FConfig Config, TSharedRef<IAshlarHttpTransport> Transport = FAshlarHttpTransport::Create());
	static TSharedRef<FAshlarMonidClient> CreateFromSettings(TSharedRef<IAshlarHttpTransport> Transport = FAshlarHttpTransport::Create());

	FAshlarMonidClient(FConfig InConfig, TSharedRef<IAshlarHttpTransport> InTransport);

	void Discover(const FString& Query, int32 Limit, TFunction<void(const FAshlarMonidDiscoverResult&)> OnDone);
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
	double GetRemainingUsd() const { return FMath::Max(0.0, Config.SessionBudgetUsd - SpentUsd - ReservedUsd); }
	bool CanAfford(double MaxCostUsd) const;
	void ResetSession(double NewBudgetUsd);

	const TArray<FAshlarMonidReceipt>& GetReceipts() const { return Receipts; }
	const FConfig& GetConfig() const { return Config; }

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

	FAshlarHttpRequest MakeRequest(const FString& Verb, const FString& Path, const TSharedPtr<FJsonObject>& Body) const;
	void HandleRunResponse(TSharedRef<FRunState> State, const FAshlarHttpResponse& Response);
	void Poll(TSharedRef<FRunState> State);
	void FinishRun(TSharedRef<FRunState> State, FAshlarMonidRunResult Result, double ChargedUsd);

	FConfig Config;
	TSharedRef<IAshlarHttpTransport> Transport;
	double SpentUsd = 0.0;
	double ReservedUsd = 0.0;
	TArray<FAshlarMonidReceipt> Receipts;
};
