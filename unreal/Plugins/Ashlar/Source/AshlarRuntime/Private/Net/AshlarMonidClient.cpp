#include "Net/AshlarMonidClient.h"

#include "AshlarRuntimeModule.h"
#include "AshlarSettings.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace AshlarMonid
{
	static constexpr double BudgetEpsilon = 1e-9;

	static TSharedPtr<FJsonObject> ParseObject(const FString& Text)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	static FString Serialize(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	static FString DefaultCodeForStatus(int32 Status)
	{
		switch (Status)
		{
		case 0: return TEXT("NETWORK_ERROR");
		case 400: return TEXT("BAD_REQUEST");
		case 401: return TEXT("UNAUTHENTICATED");
		case 402: return TEXT("WALLET_NOT_ACTIVE");
		case 403: return TEXT("FORBIDDEN");
		case 404: return TEXT("NOT_FOUND");
		case 408: return TEXT("TIMED_OUT");
		case 409: return TEXT("CONFLICT");
		case 410: return TEXT("ENDPOINT_RETIRED");
		case 429: return TEXT("RATE_LIMITED");
		case 502: return TEXT("BAD_GATEWAY");
		case 503: return TEXT("SERVICE_UNAVAILABLE");
		default: return FString::Printf(TEXT("HTTP_%d"), Status);
		}
	}

	/** A run body (runId + status), as opposed to an error body. */
	static bool IsRunBody(const TSharedPtr<FJsonObject>& Json)
	{
		return Json.IsValid() && Json->HasTypedField<EJson::String>(TEXT("runId")) && Json->HasTypedField<EJson::String>(TEXT("status"));
	}
}

TSharedRef<FAshlarMonidClient> FAshlarMonidClient::Create(FConfig Config, TSharedRef<IAshlarHttpTransport> Transport)
{
	return MakeShared<FAshlarMonidClient>(MoveTemp(Config), MoveTemp(Transport));
}

TSharedRef<FAshlarMonidClient> FAshlarMonidClient::CreateFromSettings(TSharedRef<IAshlarHttpTransport> Transport)
{
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	FConfig Config;
	Config.BaseUrl = Settings->MonidBaseUrl;
	Config.ApiKey = Settings->ResolveMonidApiKey();
	Config.Tenant = Settings->MonidTenant;
	Config.SessionBudgetUsd = Settings->MonidSessionBudgetUsd;
	Config.DefaultMaxCostUsd = Settings->MonidMaxCostPerCallUsd;
	return Create(MoveTemp(Config), MoveTemp(Transport));
}

FAshlarMonidClient::FAshlarMonidClient(FConfig InConfig, TSharedRef<IAshlarHttpTransport> InTransport)
	: Config(MoveTemp(InConfig))
	, Transport(MoveTemp(InTransport))
{
	Config.BaseUrl.RemoveFromEnd(TEXT("/"));
}

bool FAshlarMonidClient::CanAfford(double MaxCostUsd) const
{
	return MaxCostUsd >= 0.0 && SpentUsd + ReservedUsd + MaxCostUsd <= Config.SessionBudgetUsd + AshlarMonid::BudgetEpsilon;
}

void FAshlarMonidClient::ResetSession(double NewBudgetUsd)
{
	Config.SessionBudgetUsd = NewBudgetUsd;
	SpentUsd = 0.0;
	Receipts.Reset();
	// In-flight reservations stay: those runs can still be charged.
}

bool FAshlarMonidClient::IsTerminalStatus(const FString& Status)
{
	return Status == TEXT("COMPLETED") || Status == TEXT("FAILED") || Status == TEXT("BLOCKED")
		|| Status == TEXT("STOPPED") || Status == TEXT("TIMED_OUT");
}

double FAshlarMonidClient::ParseMoneyUsd(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value.IsValid() || Value->IsNull())
	{
		return 0.0;
	}
	double Number = 0.0;
	if (Value->TryGetNumber(Number))
	{
		return Number;
	}
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Value->TryGetObject(Object) || !Object->IsValid())
	{
		return 0.0;
	}
	if ((*Object)->TryGetNumberField(TEXT("value"), Number))
	{
		FString Unit;
		(*Object)->TryGetStringField(TEXT("unit"), Unit);
		if (Unit == TEXT("MICRO_DOLLAR")) return Number / 1e6;
		if (Unit == TEXT("CENT")) return Number / 100.0;
		return Number;
	}
	// A nested price expression: its own "amount".
	return ParseMoneyUsd((*Object)->TryGetField(TEXT("amount")));
}

FAshlarMonidEndpoint FAshlarMonidClient::ParseEndpoint(const TSharedPtr<FJsonObject>& Json)
{
	FAshlarMonidEndpoint Out;
	if (!Json.IsValid())
	{
		return Out;
	}
	Json->TryGetStringField(TEXT("provider"), Out.Provider);
	Json->TryGetStringField(TEXT("providerName"), Out.ProviderName);
	Json->TryGetStringField(TEXT("endpoint"), Out.Endpoint);
	if (!Json->TryGetStringField(TEXT("description"), Out.Description))
	{
		Json->TryGetStringField(TEXT("summary"), Out.Description);
	}
	Json->TryGetNumberField(TEXT("score"), Out.Score);
	Json->TryGetStringArrayField(TEXT("tags"), Out.Tags);
	Json->TryGetStringField(TEXT("docUrl"), Out.DocUrl);
	Json->TryGetStringArrayField(TEXT("notes"), Out.Notes);

	const TSharedPtr<FJsonObject>* Price = nullptr;
	if (Json->TryGetObjectField(TEXT("price"), Price) && Price->IsValid())
	{
		(*Price)->TryGetStringField(TEXT("type"), Out.PriceType);
		Out.PriceUsd = ParseMoneyUsd((*Price)->TryGetField(TEXT("amount")));
	}

	const TSharedPtr<FJsonObject>* Metrics = nullptr;
	if (Json->TryGetObjectField(TEXT("metrics"), Metrics) && Metrics->IsValid())
	{
		(*Metrics)->TryGetStringField(TEXT("status"), Out.Health);
		const TSharedPtr<FJsonObject>* RunTime = nullptr;
		if ((*Metrics)->TryGetObjectField(TEXT("runTimeMs"), RunTime) && RunTime->IsValid())
		{
			double Ms = 0.0;
			if ((*RunTime)->TryGetNumberField(TEXT("p50"), Ms)) Out.P50Ms = Ms;
			if ((*RunTime)->TryGetNumberField(TEXT("p95"), Ms)) Out.P95Ms = Ms;
		}
	}

	const TSharedPtr<FJsonObject>* Input = nullptr;
	if (Json->TryGetObjectField(TEXT("input"), Input) || Json->TryGetObjectField(TEXT("inputSchema"), Input))
	{
		Out.Input = *Input;
	}
	return Out;
}

FAshlarMonidError FAshlarMonidClient::ParseError(const FAshlarHttpResponse& Response)
{
	FAshlarMonidError Error;
	Error.HttpStatus = Response.Status;

	if (const TSharedPtr<FJsonObject> Json = AshlarMonid::ParseObject(Response.Body))
	{
		Json->TryGetStringField(TEXT("errorCode"), Error.Code);
		const TSharedPtr<FJsonObject>* Nested = nullptr;
		if (Json->TryGetObjectField(TEXT("error"), Nested) && Nested->IsValid())
		{
			if (Error.Code.IsEmpty())
			{
				(*Nested)->TryGetStringField(TEXT("code"), Error.Code);
			}
			(*Nested)->TryGetStringField(TEXT("message"), Error.Message);
		}
		if (Error.Message.IsEmpty())
		{
			Json->TryGetStringField(TEXT("message"), Error.Message);
		}
		if (Error.Code.IsEmpty())
		{
			Json->TryGetStringField(TEXT("code"), Error.Code);
		}
	}
	if (Error.Code.IsEmpty())
	{
		Error.Code = Response.bTimedOut ? FString(TEXT("TIMED_OUT")) : AshlarMonid::DefaultCodeForStatus(Response.Status);
	}
	if (Error.Message.IsEmpty())
	{
		Error.Message = Response.Status == 0 ? FString(TEXT("Monid could not be reached.")) : FString::Printf(TEXT("HTTP %d"), Response.Status);
	}
	return Error;
}

FAshlarHttpRequest FAshlarMonidClient::MakeRequest(const FString& Verb, const FString& Path, const TSharedPtr<FJsonObject>& Body) const
{
	FAshlarHttpRequest Request;
	Request.Verb = Verb;
	Request.Url = Config.BaseUrl + Path;
	Request.TimeoutSeconds = Config.RequestTimeoutSeconds;
	Request.Headers.Add(TEXT("Accept"), TEXT("application/json"));
	if (!Config.ApiKey.IsEmpty())
	{
		Request.Headers.Add(TEXT("Authorization"), TEXT("Bearer ") + Config.ApiKey);
	}
	if (!Config.Tenant.IsEmpty())
	{
		Request.Headers.Add(TEXT("X-Monid-Tenant"), Config.Tenant);
	}
	if (Body.IsValid())
	{
		Request.Headers.Add(TEXT("Content-Type"), TEXT("application/json"));
		Request.Body = AshlarMonid::Serialize(Body.ToSharedRef());
	}
	return Request;
}

void FAshlarMonidClient::Discover(const FString& Query, int32 Limit, TFunction<void(const FAshlarMonidDiscoverResult&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("query"), Query);
	if (Limit > 0)
	{
		Body->SetNumberField(TEXT("limit"), Limit);
	}

	Transport->Send(MakeRequest(TEXT("POST"), TEXT("/v1/discover"), Body), [OnDone = MoveTemp(OnDone)](const FAshlarHttpResponse& Response)
	{
		FAshlarMonidDiscoverResult Result;
		const TSharedPtr<FJsonObject> Json = Response.IsSuccess() ? AshlarMonid::ParseObject(Response.Body) : nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Json.IsValid() && (Json->TryGetArrayField(TEXT("results"), Items) || Json->TryGetArrayField(TEXT("items"), Items)))
		{
			Result.bSucceeded = true;
			for (const TSharedPtr<FJsonValue>& Item : *Items)
			{
				if (Item.IsValid() && Item->Type == EJson::Object)
				{
					Result.Endpoints.Add(ParseEndpoint(Item->AsObject()));
				}
			}
		}
		else
		{
			Result.Error = ParseError(Response);
		}
		OnDone(Result);
	});
}

void FAshlarMonidClient::Inspect(const FString& Provider, const FString& Endpoint, TFunction<void(const FAshlarMonidInspectResult&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("provider"), Provider);
	Body->SetStringField(TEXT("endpoint"), Endpoint);

	Transport->Send(MakeRequest(TEXT("POST"), TEXT("/v1/inspect"), Body), [OnDone = MoveTemp(OnDone)](const FAshlarHttpResponse& Response)
	{
		FAshlarMonidInspectResult Result;
		const TSharedPtr<FJsonObject> Json = Response.IsSuccess() ? AshlarMonid::ParseObject(Response.Body) : nullptr;
		if (Json.IsValid())
		{
			Result.bSucceeded = true;
			Result.Endpoint = ParseEndpoint(Json);
		}
		else
		{
			Result.Error = ParseError(Response);
		}
		OnDone(Result);
	});
}

void FAshlarMonidClient::Run(const FAshlarMonidRunRequest& Request, TFunction<void(const FAshlarMonidRunResult&)> OnDone)
{
	const TSharedRef<FRunState> State = MakeShared<FRunState>();
	State->Request = Request;
	State->OnDone = MoveTemp(OnDone);
	State->StartSeconds = FPlatformTime::Seconds();
	if (State->Request.IdempotencyKey.IsEmpty())
	{
		State->Request.IdempotencyKey = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	}

	FAshlarMonidReceipt& Receipt = State->Receipt;
	Receipt.Provider = Request.Provider;
	Receipt.Endpoint = Request.Endpoint;
	Receipt.IdempotencyKey = State->Request.IdempotencyKey;
	Receipt.MaxCostUsd = Request.MaxCostUsd.Get(Config.DefaultMaxCostUsd);
	Receipt.Timestamp = FDateTime::UtcNow();

	if (!CanAfford(Receipt.MaxCostUsd))
	{
		FAshlarMonidRunResult Refused;
		Refused.Receipt = Receipt;
		Refused.Receipt.Status = TEXT("REFUSED");
		Refused.Error.Code = TEXT("SESSION_BUDGET_EXCEEDED");
		Refused.Error.Message = FString::Printf(TEXT("This call may cost up to $%.4f but only $%.4f of the $%.2f session budget is left."),
			Receipt.MaxCostUsd, GetRemainingUsd(), Config.SessionBudgetUsd);
		Receipts.Add(Refused.Receipt);
		State->OnDone(Refused);
		return;
	}

	ReservedUsd += Receipt.MaxCostUsd;

	const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	if (Request.Body.IsValid()) Input->SetObjectField(TEXT("body"), Request.Body);
	if (Request.QueryParams.IsValid()) Input->SetObjectField(TEXT("queryParams"), Request.QueryParams);
	if (Request.PathParams.IsValid()) Input->SetObjectField(TEXT("pathParams"), Request.PathParams);

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("provider"), Request.Provider);
	Body->SetStringField(TEXT("endpoint"), Request.Endpoint);
	if (Input->Values.Num() > 0)
	{
		Body->SetObjectField(TEXT("input"), Input);
	}
	Body->SetNumberField(TEXT("maxCost"), Receipt.MaxCostUsd);
	if (!Request.Tag.IsEmpty())
	{
		Body->SetStringField(TEXT("tag"), Request.Tag);
	}

	FAshlarHttpRequest Http = MakeRequest(TEXT("POST"), TEXT("/v1/run"), Body);
	Http.Headers.Add(TEXT("Idempotency-Key"), State->Request.IdempotencyKey);

	const TWeakPtr<FAshlarMonidClient> WeakThis = AsShared();
	Transport->Send(Http, [WeakThis, State](const FAshlarHttpResponse& Response)
	{
		if (const TSharedPtr<FAshlarMonidClient> This = WeakThis.Pin())
		{
			This->HandleRunResponse(State, Response);
		}
	});
}

void FAshlarMonidClient::HandleRunResponse(TSharedRef<FRunState> State, const FAshlarHttpResponse& Response)
{
	const TSharedPtr<FJsonObject> Json = AshlarMonid::ParseObject(Response.Body);

	// A synchronous run keeps the provider's HTTP status, so a run body wins over the status code.
	if (!AshlarMonid::IsRunBody(Json))
	{
		FAshlarMonidRunResult Failed;
		Failed.Receipt = State->Receipt;
		Failed.Error = ParseError(Response);
		Failed.Receipt.Status = Failed.Error.Code == TEXT("TIMED_OUT") ? TEXT("TIMED_OUT") : TEXT("FAILED");
		// Monid does not charge requests it rejected (MAX_COST_EXCEEDED, wallet, rate limits).
		FinishRun(State, MoveTemp(Failed), 0.0);
		return;
	}

	FString Status;
	Json->TryGetStringField(TEXT("runId"), State->Receipt.RunId);
	Json->TryGetStringField(TEXT("status"), Status);
	State->Receipt.Status = Status;

	// Async runs (HTTP 202) come back READY or RUNNING: poll until they settle.
	if (!IsTerminalStatus(Status))
	{
		const TWeakPtr<FAshlarMonidClient> WeakThis = AsShared();
		Transport->Schedule(Config.PollIntervalSeconds, [WeakThis, State]()
		{
			if (const TSharedPtr<FAshlarMonidClient> This = WeakThis.Pin())
			{
				This->Poll(State);
			}
		});
		return;
	}

	FAshlarMonidRunResult Result;
	Result.Receipt = State->Receipt;
	Result.bSucceeded = Status == TEXT("COMPLETED");
	Result.Output = Json->TryGetField(TEXT("output"));
	const TSharedPtr<FJsonObject>* Provider = nullptr;
	if (Json->TryGetObjectField(TEXT("providerResponse"), Provider) && Provider->IsValid())
	{
		(*Provider)->TryGetNumberField(TEXT("httpStatus"), Result.ProviderHttpStatus);
	}
	if (!Result.bSucceeded)
	{
		Result.Error.Code = Status;
		Result.Error.HttpStatus = Response.Status;
		const TSharedPtr<FJsonObject>* RunError = nullptr;
		if (Json->TryGetObjectField(TEXT("error"), RunError) && RunError->IsValid())
		{
			(*RunError)->TryGetStringField(TEXT("message"), Result.Error.Message);
		}
		else
		{
			Json->TryGetStringField(TEXT("error"), Result.Error.Message);
		}
		if (Result.Error.Message.IsEmpty())
		{
			Result.Error.Message = Status == TEXT("BLOCKED")
				? FString(TEXT("Blocked by a workspace budget, run cap or wallet balance."))
				: FString::Printf(TEXT("Run %s."), *Status.ToLower());
		}
	}

	const double Charged = ParseMoneyUsd(Json->TryGetField(TEXT("cost")));
	FinishRun(State, MoveTemp(Result), Charged);
}

void FAshlarMonidClient::Poll(TSharedRef<FRunState> State)
{
	const double Elapsed = FPlatformTime::Seconds() - State->StartSeconds;
	if (Elapsed > Config.PollTimeoutSeconds)
	{
		FAshlarMonidRunResult TimedOut;
		TimedOut.Receipt = State->Receipt;
		TimedOut.Receipt.Status = TEXT("TIMED_OUT");
		TimedOut.Error.Code = TEXT("POLL_TIMEOUT");
		TimedOut.Error.Message = TEXT("The run did not finish in time; its ceiling stays counted against the budget.");
		// The run may still be charged later, so the whole ceiling is treated as spent.
		FinishRun(State, MoveTemp(TimedOut), State->Receipt.MaxCostUsd);
		return;
	}

	const FString Path = TEXT("/v1/runs/") + FGenericPlatformHttp::UrlEncode(State->Receipt.RunId);
	const TWeakPtr<FAshlarMonidClient> WeakThis = AsShared();
	Transport->Send(MakeRequest(TEXT("GET"), Path, nullptr), [WeakThis, State](const FAshlarHttpResponse& Response)
	{
		if (const TSharedPtr<FAshlarMonidClient> This = WeakThis.Pin())
		{
			if (Response.Status == 0 || Response.Status >= 500)
			{
				// Transient: keep polling until the poll deadline.
				This->Transport->Schedule(This->Config.PollIntervalSeconds, [WeakThis, State]()
				{
					if (const TSharedPtr<FAshlarMonidClient> Again = WeakThis.Pin())
					{
						Again->Poll(State);
					}
				});
				return;
			}
			This->HandleRunResponse(State, Response);
		}
	});
}

void FAshlarMonidClient::FinishRun(TSharedRef<FRunState> State, FAshlarMonidRunResult Result, double ChargedUsd)
{
	ReservedUsd = FMath::Max(0.0, ReservedUsd - State->Receipt.MaxCostUsd);
	SpentUsd += FMath::Max(0.0, ChargedUsd);

	Result.Receipt.CostUsd = ChargedUsd;
	Result.Receipt.LatencyMs = (FPlatformTime::Seconds() - State->StartSeconds) * 1000.0;
	Receipts.Add(Result.Receipt);

	UE_LOG(LogAshlar, Verbose, TEXT("Monid %s %s -> %s, $%.5f, %.0f ms"), *Result.Receipt.Provider, *Result.Receipt.Endpoint,
		*Result.Receipt.Status, Result.Receipt.CostUsd, Result.Receipt.LatencyMs);

	if (State->OnDone)
	{
		State->OnDone(Result);
	}
}
