#include "AshlarMonidTools.h"

#include "Algo/AllOf.h"

#include "AshlarChat.h"
#include "AshlarSettings.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"

namespace AshlarMonidTools
{
	static const TCHAR* DiscoverTool = TEXT("monid_discover");
	static const TCHAR* InspectTool = TEXT("monid_inspect");
	static const TCHAR* RunTool = TEXT("monid_run");

	static FString CardKey(const FString& Provider, const FString& Endpoint)
	{
		return Provider + TEXT(" ") + Endpoint;
	}

	static FString Clip(const FString& Text, int32 Max)
	{
		return Text.Len() <= Max ? Text : Text.Left(Max - 1) + TEXT("\u2026");
	}

	static FString OptionalString(const TSharedPtr<FJsonObject>& Json, const TCHAR* Field)
	{
		FString Out;
		if (Json.IsValid())
		{
			Json->TryGetStringField(Field, Out);
		}
		return Out.TrimStartAndEnd();
	}
}

TSharedRef<FAshlarMonidTools> FAshlarMonidTools::Create(FAshlarMonidToolsConfig Config)
{
	return MakeShared<FAshlarMonidTools>(MoveTemp(Config));
}

FAshlarMonidToolsConfig FAshlarMonidTools::ConfigFromSettings(bool bReplay, const FString& DefaultTenant)
{
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	FAshlarMonidToolsConfig Config;
	Config.BaseUrl = Settings->MonidBaseUrl;
	Config.ApiKey = Settings->ResolveMonidApiKey();
	Config.Tenant = FAshlarMonidClient::SanitizeTenant(Settings->MonidTenant.IsEmpty() ? DefaultTenant : Settings->MonidTenant);
	Config.SessionBudgetUsd = Settings->MonidSessionBudgetUsd;
	Config.MaxCostPerCallUsd = Settings->MonidMaxCostPerCallUsd;
	Config.bPreferFree = Settings->bMonidPreferFree;
	Config.bReplay = bReplay;
	Config.ReplaySpeed = Settings->ReplaySpeed;
	return Config;
}

FAshlarMonidTools::FAshlarMonidTools(FAshlarMonidToolsConfig InConfig)
	: Config(MoveTemp(InConfig))
{
	SessionId = FGuid::NewGuid().ToString(EGuidFormats::Base36Encoded).Left(10).ToLower();

	FAshlarMonidClient::FConfig ClientConfig;
	ClientConfig.BaseUrl = Config.BaseUrl;
	ClientConfig.ApiKey = Config.bReplay ? FString(TEXT("replay")) : Config.ApiKey;
	ClientConfig.Tenant = Config.Tenant;
	ClientConfig.SessionBudgetUsd = Config.SessionBudgetUsd;
	ClientConfig.DefaultMaxCostUsd = Config.MaxCostPerCallUsd;
	ClientConfig.PollIntervalSeconds = 1.5f;
	ClientConfig.PollTimeoutSeconds = 240.f;

	TSharedRef<IAshlarHttpTransport> Transport = FAshlarHttpTransport::Create();
	if (Config.Transport.IsValid())
	{
		Transport = Config.Transport.ToSharedRef();
	}
	else if (Config.bReplay)
	{
		Transport = MakeShared<FAshlarReplayHttpTransport>(Config.ReplayExchanges, Config.ReplaySpeed);
	}
	if (!Config.bReplay)
	{
		Recorder = MakeShared<FAshlarRecordingHttpTransport>(Transport);
		Transport = Recorder.ToSharedRef();
	}
	Client = FAshlarMonidClient::Create(ClientConfig, Transport);

	FAshlarMonidClient::FConfig PublicConfig;
	PublicConfig.BaseUrl = Config.BaseUrl;
	PublicClient = FAshlarMonidClient::Create(PublicConfig, Config.Transport.IsValid() ? Config.Transport.ToSharedRef() : FAshlarHttpTransport::Create());
}

TArray<FAshlarReplayExchange> FAshlarMonidTools::GetRecordedExchanges() const
{
	// Runs and their polls: discover and inspect are replayed from the tool rounds.
	TArray<FAshlarReplayExchange> Runs;
	if (Recorder.IsValid())
	{
		for (const FAshlarReplayExchange& Exchange : Recorder->GetExchanges())
		{
			if (Exchange.Path == TEXT("/v1/run") || Exchange.Path.StartsWith(TEXT("/v1/runs/")))
			{
				FAshlarReplayExchange& Run = Runs.Add_GetRef(Exchange);
				// A polled run names the API key that started it ("caller": "API_KEY#<key prefix>"): not kept.
				if (const TSharedPtr<FJsonObject> Body = AshlarJson::ParseObject(Run.Body); Body.IsValid() && Body->HasField(TEXT("caller")))
				{
					Body->RemoveField(TEXT("caller"));
					Run.Body = AshlarJson::Write(Body);
				}
			}
		}
	}
	return Runs;
}

int32 FAshlarMonidTools::GetRunsInFlight() const
{
	return Client->GetRunsInFlight();
}

void FAshlarMonidTools::GetTools(TArray<FAshlarToolSpec>& OutTools) const
{
	FAshlarToolSpec DiscoverSpec;
	DiscoverSpec.Name = AshlarMonidTools::DiscoverTool;
	DiscoverSpec.Description = TEXT("Search Monid's catalog of data and action APIs (social media, search, news, maps, finance, 3D generation, ...). Returns ranked endpoints with price, tags, health and alternatives. Free.");
	DiscoverSpec.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{)"
		R"("query":{"type":"string","description":"What the data or action is, in plain words (e.g. 'subreddit top posts', 'text to 3D model')."},)"
		R"("tags":{"type":"array","items":{"type":"string","enum":["free","promotion","no-markup"]},"description":"Only endpoints with any of these tags. Use [\"free\"] for Monid's free Reddit, YouTube, TikTok, Instagram, LinkedIn and web search tools."},)"
		R"("limit":{"type":"number","description":"How many endpoints (default 6, at most 10)."}},"required":["query"]})"));
	DiscoverSpec.bModelCallable = true;
	OutTools.Add(DiscoverSpec);

	FAshlarToolSpec InspectSpec;
	InspectSpec.Name = AshlarMonidTools::InspectTool;
	InspectSpec.Description = TEXT("Details of one Monid endpoint: its input schema, output notes, price and health. Call it before binding an endpoint in the program's Query or Mutation (monid_run). Free.");
	InspectSpec.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{"provider":{"type":"string"},"endpoint":{"type":"string"}},"required":["provider","endpoint"]})"));
	InspectSpec.bModelCallable = true;
	OutTools.Add(InspectSpec);

	FAshlarToolSpec RunSpec;
	RunSpec.Name = AshlarMonidTools::RunTool;
	RunSpec.Description = TEXT("Run a Monid endpoint found with monid_discover. Billed per run (free endpoints cost nothing); the host caps the cost and shows a receipt.");
	RunSpec.InputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{)"
		R"("provider":{"type":"string"},"endpoint":{"type":"string"},)"
		R"("input":{"type":"object","description":"The endpoint's input fields from monid_inspect (body fields directly, or {queryParams, pathParams})."},)"
		R"("maxCost":{"type":"number","description":"Most this run may cost, in USD."}},"required":["provider","endpoint"]})"));
	RunSpec.OutputSchema = AshlarJson::Schema(TEXT(R"({"type":"object","properties":{)"
		R"("rows":{"type":"array","items":{"type":"object"},"description":"The main list of records in the output."},)"
		R"("count":{"type":"number"},)"
		R"("modelUrl":{"type":"string","description":"A generated 3D model (GLB), when the endpoint made one."},)"
		R"("output":{"description":"The provider's output as monid_inspect describes it."},)"
		R"("receipt":{"type":"object","properties":{"provider":{"type":"string"},"endpoint":{"type":"string"},"costUsd":{"type":"number"},"latencyMs":{"type":"number"},"status":{"type":"string"}}}}})"));
	RunSpec.bProgramCallable = true;
	OutTools.Add(RunSpec);
}

void FAshlarMonidTools::GetPromptRules(TArray<FString>& OutRules) const
{
	OutRules.Add(TEXT("Live data and actions come from Monid, one API for thousands of data and action endpoints. When the answer needs outside data (social posts, search results, news, prices, places) or a generated asset, first call monid_discover with a short description of what you need, then monid_inspect on the endpoint you choose to read its input fields and output notes."));
	if (Config.bPreferFree)
	{
		OutRules.Add(TEXT("Prefer Monid's free endpoints (monid_discover with tags [\"free\"]) when they fit: Reddit, YouTube, TikTok, Instagram and LinkedIn data and web search cost nothing."));
	}
	OutRules.Add(TEXT("Bind Monid data with a query: `posts = Query(\"monid_run\", {provider: \"sft\", endpoint: \"/free/reddit/subreddit-posts\", input: {subreddit: $sub, sort: \"top\"}}, {rows: []})`. The result is {rows, count, output, modelUrl, receipt}; rows is the endpoint's main list of records, so read fields as posts.rows.title. Put the user's choices ($variables) inside input so the query runs again when they change."));
	const FString Ceiling = FString::Printf(TEXT("%.2f"), Config.MaxCostPerCallUsd);
	OutRules.Add(FString::Printf(TEXT("Paid actions (generating a 3D model, an image, a message) use a mutation behind a button: `gen = Mutation(\"monid_run\", {provider: \"...\", endpoint: \"...\", input: {...}, maxCost: %s})` with Button(\"Generate\", Action([@Run(gen)])); show gen.status and read the result as gen.data (gen.data.modelUrl for a 3D model). Never run a paid endpoint on load."), *Ceiling));
	OutRules.Add(FString::Printf(TEXT("The host caps every run at $%s: Monid refuses a run whose price is higher. When monid_inspect lists priceOptions, the price is the base option plus every add-on the input turns on, so choose input options that add up to $%s or less."), *Ceiling, *Ceiling));
	OutRules.Add(TEXT("Use only providers and endpoints monid_discover returned, with input field names from monid_inspect and output field names from its summary. Do not print prices or receipts yourself: the host shows the cost of every run under the answer."));
	OutRules.Add(TEXT("monid_run is not a tool you call: the program's Query or Mutation runs it and the host fills the result in, so after monid_inspect write the program and do not say the data is unavailable."));
}

FString FAshlarMonidTools::Summarize(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolOutcome& Outcome) const
{
	using AshlarMonidTools::OptionalString;
	if (!Outcome.bOk)
	{
		return FString::Printf(TEXT("%s: %s"), *Name, *Outcome.Error);
	}
	const TSharedPtr<FJsonObject> Data = Outcome.Data.IsValid() && Outcome.Data->Type == EJson::Object ? Outcome.Data->AsObject() : nullptr;
	if (Name == AshlarMonidTools::DiscoverTool)
	{
		const TArray<TSharedPtr<FJsonValue>>* Endpoints = nullptr;
		const int32 Count = Data.IsValid() && Data->TryGetArrayField(TEXT("endpoints"), Endpoints) ? Endpoints->Num() : 0;
		TArray<FString> Tags;
		if (Args.IsValid())
		{
			Args->TryGetStringArrayField(TEXT("tags"), Tags);
		}
		FString First;
		if (Count > 0)
		{
			const TSharedPtr<FJsonObject> Top = (*Endpoints)[0]->AsObject();
			First = FString::Printf(TEXT(", top: %s %s (%s)"), *OptionalString(Top, TEXT("provider")), *OptionalString(Top, TEXT("endpoint")), *OptionalString(Top, TEXT("price")));
		}
		return FString::Printf(TEXT("monid_discover \u201C%s\u201D%s \u2192 %d endpoints%s"), *OptionalString(Args, TEXT("query")),
			Tags.Num() > 0 ? *FString::Printf(TEXT(" [%s]"), *FString::Join(Tags, TEXT(", "))) : TEXT(""), Count, *First);
	}
	if (Name == AshlarMonidTools::InspectTool)
	{
		return FString::Printf(TEXT("monid_inspect %s %s \u2192 %s"), *OptionalString(Args, TEXT("provider")), *OptionalString(Args, TEXT("endpoint")),
			Data.IsValid() && Data->HasField(TEXT("input")) ? TEXT("input schema") : TEXT("catalog card"));
	}
	return Name;
}

// ---------------------------------------------------------------------------------------------

void FAshlarMonidTools::Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done)
{
	if (Name == AshlarMonidTools::DiscoverTool)
	{
		Discover(Args, MoveTemp(Done));
	}
	else if (Name == AshlarMonidTools::InspectTool)
	{
		Inspect(Args, MoveTemp(Done));
	}
	else if (Name == AshlarMonidTools::RunTool)
	{
		Run(Args, Context, MoveTemp(Done));
	}
	else
	{
		Done(FAshlarToolOutcome::Fail(TEXT("Unknown Monid tool ") + Name));
	}
}

void FAshlarMonidTools::Remember(const FAshlarMonidEndpoint& Card)
{
	if (Card.Provider.IsEmpty() || Card.Endpoint.IsEmpty())
	{
		return;
	}
	FAshlarMonidEndpoint& Slot = Cards.FindOrAdd(AshlarMonidTools::CardKey(Card.Provider, Card.Endpoint));
	const TSharedPtr<FJsonObject> KeptInput = Slot.Input;
	const FString KeptHealth = Slot.Health;
	Slot = Card;
	if (!Slot.Input.IsValid()) Slot.Input = KeptInput;
	if (Slot.Health.IsEmpty()) Slot.Health = KeptHealth;
}

const FAshlarMonidEndpoint* FAshlarMonidTools::FindCard(const FString& Provider, const FString& Endpoint) const
{
	return Cards.Find(AshlarMonidTools::CardKey(Provider, Endpoint));
}

FString FAshlarMonidTools::FormatPrice(const FAshlarMonidEndpoint& Card)
{
	if (Card.IsFree())
	{
		return TEXT("free");
	}
	const FString Amount = Card.PriceUsd >= 0.01 ? FString::Printf(TEXT("$%.2f"), Card.PriceUsd) : FString::Printf(TEXT("$%.5f"), Card.PriceUsd);
	if (Card.PriceType == TEXT("PER_RESULT")) return Amount + TEXT("/result");
	if (Card.PriceType == TEXT("PER_CALL")) return Amount + TEXT("/call");
	return Amount + TEXT(" from");
}

TSharedRef<FJsonObject> FAshlarMonidTools::CardJson(const FAshlarMonidEndpoint& Card, bool bDetail) const
{
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("provider"), Card.Provider);
	Json->SetStringField(TEXT("endpoint"), Card.Endpoint);
	Json->SetStringField(TEXT("name"), Card.DisplayName);
	Json->SetStringField(TEXT("description"), bDetail ? Card.Description : AshlarMonidTools::Clip(Card.Description, 220));
	Json->SetStringField(TEXT("price"), FormatPrice(Card));
	Json->SetNumberField(TEXT("priceUsd"), Card.PriceUsd);
	if (Card.Tags.Num() > 0) Json->SetField(TEXT("tags"), AshlarJson::StringArray(Card.Tags));
	if (!Card.Health.IsEmpty()) Json->SetStringField(TEXT("health"), Card.Health);
	if (Card.P50Ms.IsSet()) Json->SetNumberField(TEXT("p50Ms"), FMath::RoundToDouble(*Card.P50Ms));
	if (Card.P95Ms.IsSet()) Json->SetNumberField(TEXT("p95Ms"), FMath::RoundToDouble(*Card.P95Ms));
	if (!Card.OfferLimits.IsEmpty()) Json->SetStringField(TEXT("limits"), AshlarMonidTools::Clip(Card.OfferLimits, 160));
	if (!Card.OfferRegularEndpoint.IsEmpty()) Json->SetStringField(TEXT("regularEndpoint"), Card.OfferRegularEndpoint);
	if (Card.Alternatives.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Alternatives;
		for (const FAshlarMonidAlternative& Alt : Card.Alternatives)
		{
			const TSharedRef<FJsonObject> AltJson = MakeShared<FJsonObject>();
			AltJson->SetStringField(TEXT("endpoint"), Alt.Endpoint);
			AltJson->SetStringField(TEXT("label"), Alt.Label);
			AltJson->SetNumberField(TEXT("priceUsd"), Alt.PriceUsd);
			Alternatives.Add(MakeShared<FJsonValueObject>(AltJson));
		}
		Json->SetArrayField(TEXT("alternatives"), Alternatives);
	}
	if (bDetail)
	{
		// The summary names the output fields (what rows.<field> can bind to) and how the price varies.
		if (!Card.Summary.IsEmpty()) Json->SetStringField(TEXT("summary"), AshlarMonidTools::Clip(Card.Summary, 1600));
		if (Card.PriceOptions.Num() > 0) Json->SetField(TEXT("priceOptions"), AshlarJson::StringArray(Card.PriceOptions));
		if (!Card.Method.IsEmpty()) Json->SetStringField(TEXT("method"), Card.Method);
		if (Card.Input.IsValid()) Json->SetObjectField(TEXT("input"), Card.Input);
		if (Card.Notes.Num() > 0) Json->SetField(TEXT("notes"), AshlarJson::StringArray(Card.Notes));
	}
	return Json;
}

void FAshlarMonidTools::Discover(const TSharedPtr<FJsonObject>& Args, FAshlarToolDone Done)
{
	FAshlarMonidDiscoverRequest Request;
	Request.Query = AshlarMonidTools::OptionalString(Args, TEXT("query"));
	Args->TryGetStringArrayField(TEXT("tags"), Request.Tags);
	int32 Limit = 6;
	Args->TryGetNumberField(TEXT("limit"), Limit);
	Request.Limit = FMath::Clamp(Limit, 1, 10);
	if (Request.Query.IsEmpty())
	{
		Done(FAshlarToolOutcome::Fail(TEXT("query is required")));
		return;
	}

	const TWeakPtr<FAshlarMonidTools> WeakThis = StaticCastSharedRef<FAshlarMonidTools>(AsShared());
	auto Handle = [WeakThis, Done = MoveTemp(Done)](const FAshlarMonidDiscoverResult& Result)
	{
		const TSharedPtr<FAshlarMonidTools> This = WeakThis.Pin();
		if (!This.IsValid())
		{
			return;
		}
		if (!Result.bSucceeded)
		{
			Done(FAshlarToolOutcome::Fail(FString::Printf(TEXT("Monid discover failed (%s): %s"), *Result.Error.Code, *Result.Error.Message)));
			return;
		}
		const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("source"), Result.bPublicCatalog ? TEXT("public catalog (no key: no ranking or health)") : TEXT("monid"));
		Out->SetNumberField(TEXT("total"), Result.Total);
		TArray<TSharedPtr<FJsonValue>> Endpoints;
		for (const FAshlarMonidEndpoint& Card : Result.Endpoints)
		{
			This->Remember(Card);
			Endpoints.Add(MakeShared<FJsonValueObject>(This->CardJson(Card, false)));
		}
		Out->SetArrayField(TEXT("endpoints"), Endpoints);
		Done(FAshlarToolOutcome::Ok(Out));
	};

	if (Config.ApiKey.IsEmpty())
	{
		PublicClient->BrowsePublic(Request, MoveTemp(Handle));
	}
	else
	{
		Client->Discover(Request, MoveTemp(Handle));
	}
}

void FAshlarMonidTools::Inspect(const TSharedPtr<FJsonObject>& Args, FAshlarToolDone Done)
{
	const FString Provider = AshlarMonidTools::OptionalString(Args, TEXT("provider"));
	const FString Endpoint = AshlarMonidTools::OptionalString(Args, TEXT("endpoint"));
	if (Provider.IsEmpty() || Endpoint.IsEmpty())
	{
		Done(FAshlarToolOutcome::Fail(TEXT("provider and endpoint are required")));
		return;
	}

	if (Config.ApiKey.IsEmpty())
	{
		// The public catalog has prices and descriptions; input schemas need a key.
		if (const FAshlarMonidEndpoint* Card = FindCard(Provider, Endpoint))
		{
			const TSharedRef<FJsonObject> Out = CardJson(*Card, true);
			Out->SetStringField(TEXT("inputSchema"), TEXT("not in the public catalog: use the field names the description implies (query, limit, ...); the host runs the endpoint when the UI asks"));
			Done(FAshlarToolOutcome::Ok(Out));
		}
		else
		{
			Done(FAshlarToolOutcome::Fail(TEXT("Unknown endpoint: call monid_discover first")));
		}
		return;
	}

	const TWeakPtr<FAshlarMonidTools> WeakThis = StaticCastSharedRef<FAshlarMonidTools>(AsShared());
	Client->Inspect(Provider, Endpoint, [WeakThis, Done = MoveTemp(Done)](const FAshlarMonidInspectResult& Result)
	{
		const TSharedPtr<FAshlarMonidTools> This = WeakThis.Pin();
		if (!This.IsValid())
		{
			return;
		}
		if (!Result.bSucceeded)
		{
			Done(FAshlarToolOutcome::Fail(FString::Printf(TEXT("Monid inspect failed (%s): %s"), *Result.Error.Code, *Result.Error.Message)));
			return;
		}
		This->Remember(Result.Endpoint);
		Done(FAshlarToolOutcome::Ok(This->CardJson(*This->FindCard(Result.Endpoint.Provider, Result.Endpoint.Endpoint), true)));
	});
}

void FAshlarMonidTools::ObserveResult(const FString& Name, const FString& ResultJson)
{
	const TSharedPtr<FJsonObject> Json = AshlarJson::ParseObject(ResultJson);
	if (!Json.IsValid())
	{
		return;
	}
	auto Learn = [this](const TSharedPtr<FJsonObject>& CardJson)
	{
		if (!CardJson.IsValid())
		{
			return;
		}
		FAshlarMonidEndpoint Card;
		CardJson->TryGetStringField(TEXT("provider"), Card.Provider);
		CardJson->TryGetStringField(TEXT("endpoint"), Card.Endpoint);
		CardJson->TryGetStringField(TEXT("name"), Card.DisplayName);
		CardJson->TryGetStringField(TEXT("description"), Card.Description);
		CardJson->TryGetNumberField(TEXT("priceUsd"), Card.PriceUsd);
		CardJson->TryGetStringArrayField(TEXT("tags"), Card.Tags);
		CardJson->TryGetStringField(TEXT("health"), Card.Health);
		CardJson->TryGetStringField(TEXT("regularEndpoint"), Card.OfferRegularEndpoint);
		Card.PriceType = TEXT("PER_CALL");
		const TArray<TSharedPtr<FJsonValue>>* Alternatives = nullptr;
		if (CardJson->TryGetArrayField(TEXT("alternatives"), Alternatives))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Alternatives)
			{
				const TSharedPtr<FJsonObject> Alt = Value->AsObject();
				FAshlarMonidAlternative& Entry = Card.Alternatives.AddDefaulted_GetRef();
				Alt->TryGetStringField(TEXT("endpoint"), Entry.Endpoint);
				Alt->TryGetStringField(TEXT("label"), Entry.Label);
				Alt->TryGetNumberField(TEXT("priceUsd"), Entry.PriceUsd);
			}
		}
		Remember(Card);
	};
	if (Name == AshlarMonidTools::DiscoverTool)
	{
		const TArray<TSharedPtr<FJsonValue>>* Endpoints = nullptr;
		if (Json->TryGetArrayField(TEXT("endpoints"), Endpoints))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Endpoints)
			{
				Learn(Value->AsObject());
			}
		}
	}
	else if (Name == AshlarMonidTools::InspectTool)
	{
		Learn(Json);
	}
}

// ---------------------------------------------------------------------------------------------
// Runs

FString FAshlarMonidTools::IdempotencyKeyFor(int32 Turn, const FString& Provider, const FString& Endpoint, const FString& InputJson)
{
	const FString Request = Provider + TEXT("|") + Endpoint + TEXT("|") + InputJson;
	const uint32 Hash = GetTypeHash(Request);
	const FString Slot = FString::Printf(TEXT("%d-%08x"), Turn, Hash);
	const double Now = FPlatformTime::Seconds();
	if (const FSameAction* Same = SameActions.Find(Slot); Same && Now - Same->Seconds <= Config.SameActionSeconds)
	{
		return Same->Key;
	}
	const FString Key = FString::Printf(TEXT("ashlar-%s-t%d-%08x-%d"), *SessionId, Turn, Hash, ++KeySerial);
	SameActions.Add(Slot, { Key, Now });
	return Key;
}

TSharedRef<FJsonObject> FAshlarMonidTools::ReceiptJson(const FAshlarMonidReceipt& Receipt)
{
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("provider"), Receipt.Provider);
	Json->SetStringField(TEXT("endpoint"), Receipt.Endpoint);
	Json->SetStringField(TEXT("status"), Receipt.Status);
	Json->SetStringField(TEXT("runId"), Receipt.RunId);
	Json->SetNumberField(TEXT("costUsd"), Receipt.CostUsd);
	Json->SetNumberField(TEXT("maxCostUsd"), Receipt.MaxCostUsd);
	Json->SetNumberField(TEXT("latencyMs"), FMath::RoundToDouble(Receipt.LatencyMs));
	if (!Receipt.Tenant.IsEmpty()) Json->SetStringField(TEXT("tenant"), Receipt.Tenant);
	if (!Receipt.Health.IsEmpty()) Json->SetStringField(TEXT("health"), Receipt.Health);
	if (!Receipt.FailoverFrom.IsEmpty()) Json->SetStringField(TEXT("failoverFrom"), Receipt.FailoverFrom);
	if (!Receipt.ErrorCode.IsEmpty()) Json->SetStringField(TEXT("errorCode"), Receipt.ErrorCode);
	return Json;
}

bool FAshlarMonidTools::ShouldFailOver(const FAshlarMonidRunResult& Result)
{
	if (Result.Receipt.IsCompleted())
	{
		return false;
	}
	// Monid rejected the request itself (400 VALIDATION_FAILED, MAX_COST_EXCEEDED, 402 wallet,
	// 401/403/404): the same input would be rejected again, so it never fails over.
	const int32 Http = Result.Error.HttpStatus;
	if (Http >= 400 && Http < 500 && Http != 408 && Http != 429)
	{
		return false;
	}
	static const TSet<FString> Retryable = { TEXT("RATE_LIMITED"), TEXT("FREE_LOOKUPS_USED"), TEXT("SERVICE_UNAVAILABLE"), TEXT("BAD_GATEWAY"),
		TEXT("ENDPOINT_RETIRED"), TEXT("TIMED_OUT"), TEXT("FAILED"), TEXT("NETWORK_ERROR"), TEXT("POLL_TIMEOUT"), TEXT("INTERNAL_ERROR") };
	if (Retryable.Contains(Result.Error.Code) || Result.Receipt.Status == TEXT("FAILED") || Result.Receipt.Status == TEXT("TIMED_OUT"))
	{
		return true;
	}
	// A completed run whose provider failed or throttled.
	const int32 Provider = Result.Receipt.ProviderHttpStatus;
	return Result.Receipt.Status == TEXT("COMPLETED") && (Provider == 429 || Provider >= 500);
}

TArray<TSharedPtr<FJsonValue>> FAshlarMonidTools::ExtractRows(const TSharedPtr<FJsonValue>& Output)
{
	auto IsRecordArray = [](const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid() || Value->Type != EJson::Array)
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
		return Items.Num() > 0 && Items[0].IsValid() && Items[0]->Type == EJson::Object;
	};
	if (IsRecordArray(Output))
	{
		return Output->AsArray();
	}
	// Breadth first through objects, preferring the usual names.
	TArray<TSharedPtr<FJsonObject>> Level;
	if (Output.IsValid() && Output->Type == EJson::Object)
	{
		Level.Add(Output->AsObject());
	}
	static const TCHAR* Preferred[] = { TEXT("rows"), TEXT("items"), TEXT("results"), TEXT("data"), TEXT("posts"), TEXT("videos"), TEXT("comments") };
	for (int32 Depth = 0; Depth < 4 && Level.Num() > 0; ++Depth)
	{
		TArray<TSharedPtr<FJsonObject>> NextLevel;
		for (const TSharedPtr<FJsonObject>& Object : Level)
		{
			for (const TCHAR* Name : Preferred)
			{
				if (const TSharedPtr<FJsonValue> Field = Object->TryGetField(Name); IsRecordArray(Field))
				{
					return Field->AsArray();
				}
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Object->Values)
			{
				if (IsRecordArray(Field.Value))
				{
					return Field.Value->AsArray();
				}
				if (Field.Value.IsValid() && Field.Value->Type == EJson::Object)
				{
					NextLevel.Add(Field.Value->AsObject());
				}
			}
		}
		Level = MoveTemp(NextLevel);
	}
	return {};
}

FString FAshlarMonidTools::ExtractModelUrl(const TSharedPtr<FJsonValue>& Output)
{
	auto LooksLikeModel = [](const FString& Url)
	{
		const FString Lower = Url.ToLower();
		int32 Question = INDEX_NONE;
		const FString Path = Lower.FindChar(TEXT('?'), Question) ? Lower.Left(Question) : Lower;
		return Path.EndsWith(TEXT(".glb")) || Path.EndsWith(TEXT(".gltf"));
	};
	TArray<TSharedPtr<FJsonValue>> Queue = { Output };
	FString ByKey;
	for (int32 Index = 0; Index < Queue.Num() && Index < 512; ++Index)
	{
		const TSharedPtr<FJsonValue> Value = Queue[Index];
		if (!Value.IsValid())
		{
			continue;
		}
		if (Value->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			// A Monid file artifact: {download_link, content_type: model/gltf-binary}.
			FString ContentType, Link;
			if (Object->TryGetStringField(TEXT("content_type"), ContentType) && ContentType.StartsWith(TEXT("model/gltf"))
				&& Object->TryGetStringField(TEXT("download_link"), Link))
			{
				return Link;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Object->Values)
			{
				if (Field.Value.IsValid() && Field.Value->Type == EJson::String)
				{
					const FString Text = Field.Value->AsString();
					if (LooksLikeModel(Text))
					{
						return Text;
					}
					const FString Key = Field.Key.ToLower();
					if (ByKey.IsEmpty() && Text.StartsWith(TEXT("http")) && (Key == TEXT("glb") || Key == TEXT("model_url") || Key == TEXT("modelurl") || Key == TEXT("pbr_model")))
					{
						ByKey = Text;
					}
				}
				else
				{
					Queue.Add(Field.Value);
				}
			}
		}
		else if (Value->Type == EJson::Array)
		{
			Queue.Append(Value->AsArray());
		}
	}
	return ByKey;
}

void FAshlarMonidTools::Refuse(int32 Turn, const FString& Provider, const FString& Endpoint, const FString& Code, const FString& Message, double MaxCost, const FAshlarToolDone& Done)
{
	FAshlarMonidReceipt Receipt;
	Receipt.Provider = Provider;
	Receipt.Endpoint = Endpoint;
	Receipt.Status = TEXT("REFUSED");
	Receipt.ErrorCode = Code;
	Receipt.MaxCostUsd = MaxCost;
	Receipt.Tenant = Config.Tenant;
	Receipt.Timestamp = FDateTime::UtcNow();
	ReceiptEvent.Broadcast(Turn, Receipt);
	Done(FAshlarToolOutcome::Fail(Message));
}

void FAshlarMonidTools::Run(const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done)
{
	const FString Provider = AshlarMonidTools::OptionalString(Args, TEXT("provider"));
	const FString Endpoint = AshlarMonidTools::OptionalString(Args, TEXT("endpoint"));
	const int32 Turn = Context.TurnIndex;
	double Ceiling = Config.MaxCostPerCallUsd;
	double Asked = 0.0;
	if (Args->TryGetNumberField(TEXT("maxCost"), Asked) && Asked >= 0.0)
	{
		Ceiling = FMath::Min(Ceiling, Asked);
	}
	if (Provider.IsEmpty() || Endpoint.IsEmpty())
	{
		Done(FAshlarToolOutcome::Fail(TEXT("monid_run needs provider and endpoint")));
		return;
	}
	if (!CanRun())
	{
		Refuse(Turn, Provider, Endpoint, TEXT("NO_API_KEY"), TEXT("Monid runs need a key (set MONID_API_KEY). Discovery still works with the public catalog."), Ceiling, Done);
		return;
	}

	const FAshlarMonidEndpoint* Card = FindCard(Provider, Endpoint);
	if (Card && Card->PriceType == TEXT("PER_CALL") && Card->PriceUsd > Ceiling + 1e-9)
	{
		Refuse(Turn, Provider, Endpoint, TEXT("OVER_CEILING"), FString::Printf(TEXT("%s %s costs %s, over the $%.2f per-run ceiling."),
			*Provider, *Endpoint, *FormatPrice(*Card), Ceiling), Ceiling, Done);
		return;
	}

	// input: {body, queryParams, pathParams}, or the body fields directly.
	FAshlarMonidRunRequest Request;
	Request.Provider = Provider;
	Request.Endpoint = Endpoint;
	Request.MaxCostUsd = Ceiling;
	Request.Tenant = Config.Tenant;
	const TSharedPtr<FJsonObject>* Input = nullptr;
	FString InputJson = TEXT("{}");
	if (Args->TryGetObjectField(TEXT("input"), Input) && Input->IsValid())
	{
		InputJson = AshlarJson::Write(*Input);
		const bool bComposite = (*Input)->Values.Num() > 0 && Algo::AllOf((*Input)->Values, [](const TPair<FString, TSharedPtr<FJsonValue>>& Field)
		{
			return Field.Key == TEXT("body") || Field.Key == TEXT("queryParams") || Field.Key == TEXT("pathParams");
		});
		if (bComposite)
		{
			const TSharedPtr<FJsonObject>* Part = nullptr;
			if ((*Input)->TryGetObjectField(TEXT("body"), Part)) Request.Body = *Part;
			if ((*Input)->TryGetObjectField(TEXT("queryParams"), Part)) Request.QueryParams = *Part;
			if ((*Input)->TryGetObjectField(TEXT("pathParams"), Part)) Request.PathParams = *Part;
		}
		else if ((*Input)->Values.Num() > 0)
		{
			// Fields given flat go where the endpoint's schema puts them: a GET search takes
			// queryParams, a POST tool a body (Monid rejects a queryParams field sent in body).
			auto Properties = [Card](const TCHAR* Part) -> TSharedPtr<FJsonObject>
			{
				const TSharedPtr<FJsonObject>* Schema = nullptr;
				const TSharedPtr<FJsonObject>* Props = nullptr;
				return Card && Card->Input.IsValid() && Card->Input->TryGetObjectField(Part, Schema) && Schema->IsValid()
					&& (*Schema)->TryGetObjectField(TEXT("properties"), Props) ? *Props : nullptr;
			};
			const TSharedPtr<FJsonObject> QueryProps = Properties(TEXT("queryParams"));
			const TSharedPtr<FJsonObject> PathProps = Properties(TEXT("pathParams"));
			const TSharedPtr<FJsonObject> BodyProps = Properties(TEXT("body"));
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : (*Input)->Values)
			{
				TSharedPtr<FJsonObject>* Part = &Request.Body;
				if (!(BodyProps.IsValid() && BodyProps->HasField(Field.Key)))
				{
					if (QueryProps.IsValid() && QueryProps->HasField(Field.Key)) Part = &Request.QueryParams;
					else if (PathProps.IsValid() && PathProps->HasField(Field.Key)) Part = &Request.PathParams;
					else if (QueryProps.IsValid() && !BodyProps.IsValid()) Part = &Request.QueryParams;
				}
				if (!Part->IsValid())
				{
					*Part = MakeShared<FJsonObject>();
				}
				(*Part)->SetField(Field.Key, Field.Value);
			}
		}
	}
	Request.IdempotencyKey = IdempotencyKeyFor(Turn, Provider, Endpoint, InputJson);
	Request.Tag = FString::Printf(TEXT("ashlar-%s"), *SessionId);

	const TWeakPtr<FAshlarMonidTools> WeakThis = StaticCastSharedRef<FAshlarMonidTools>(AsShared());
	const FString Health = Card ? Card->Health : FString();
	Client->Run(Request, [WeakThis, Request, Turn, Health, Ceiling, InputJson, Done = MoveTemp(Done)](const FAshlarMonidRunResult& First) mutable
	{
		const TSharedPtr<FAshlarMonidTools> This = WeakThis.Pin();
		if (!This.IsValid())
		{
			return;
		}
		FAshlarMonidRunResult Result = First;
		Result.Receipt.Health = Health;
		if (!ShouldFailOver(Result))
		{
			This->Finish(Turn, Result, Done);
			return;
		}

		// One retry on the same provider's alternative (free tier <-> regular price: same input).
		FString AltEndpoint;
		if (const FAshlarMonidEndpoint* Card = This->FindCard(Request.Provider, Request.Endpoint))
		{
			for (const FAshlarMonidAlternative& Alt : Card->Alternatives)
			{
				if (Alt.PriceUsd <= Ceiling + 1e-9 && Alt.Endpoint != Request.Endpoint)
				{
					AltEndpoint = Alt.Endpoint;
					break;
				}
			}
			if (AltEndpoint.IsEmpty() && !Card->OfferRegularEndpoint.IsEmpty())
			{
				AltEndpoint = Card->OfferRegularEndpoint;
			}
		}
		const FString Reason = Result.Error.Code.IsEmpty()
			? FString::Printf(TEXT("provider HTTP %d"), Result.Receipt.ProviderHttpStatus)
			: Result.Error.Code;
		if (AltEndpoint.IsEmpty() || !This->Client->CanAfford(Ceiling))
		{
			This->Finish(Turn, Result, Done);
			return;
		}

		// The failed run still gets its receipt.
		This->ReceiptEvent.Broadcast(Turn, Result.Receipt);

		FAshlarMonidRunRequest Retry = Request;
		Retry.Endpoint = AltEndpoint;
		Retry.IdempotencyKey = This->IdempotencyKeyFor(Turn, Retry.Provider, AltEndpoint, InputJson);
		const FString From = FString::Printf(TEXT("%s %s: %s"), *Request.Provider, *Request.Endpoint, *Reason);
		const FAshlarMonidEndpoint* AltCard = This->FindCard(Retry.Provider, AltEndpoint);
		const FString AltHealth = AltCard ? AltCard->Health : Health;
		UE_LOG(LogAshlarChat, Log, TEXT("Monid failover: %s -> %s %s"), *From, *Retry.Provider, *AltEndpoint);
		This->Client->Run(Retry, [WeakThis, Turn, From, AltHealth, Done = MoveTemp(Done)](const FAshlarMonidRunResult& Second)
		{
			if (const TSharedPtr<FAshlarMonidTools> Again = WeakThis.Pin())
			{
				FAshlarMonidRunResult Final = Second;
				Final.Receipt.FailoverFrom = From;
				Final.Receipt.Health = AltHealth;
				Again->Finish(Turn, Final, Done);
			}
		});
	});
}

void FAshlarMonidTools::Finish(int32 Turn, const FAshlarMonidRunResult& Result, const FAshlarToolDone& Done)
{
	ReceiptEvent.Broadcast(Turn, Result.Receipt);
	if (!Result.Receipt.IsCompleted())
	{
		FString Message = Result.Error.Message;
		if (Message.IsEmpty() && Result.Receipt.ProviderHttpStatus != 0)
		{
			Message = FString::Printf(TEXT("The provider answered HTTP %d."), Result.Receipt.ProviderHttpStatus);
		}
		Done(FAshlarToolOutcome::Fail(FString::Printf(TEXT("Monid %s %s: %s%s"), *Result.Receipt.Provider, *Result.Receipt.Endpoint,
			*(Result.Error.Code.IsEmpty() ? Result.Receipt.Status : Result.Error.Code), Message.IsEmpty() ? TEXT("") : *(TEXT(" - ") + Message))));
		return;
	}

	const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetStringField(TEXT("status"), Result.Receipt.Status);
	TArray<TSharedPtr<FJsonValue>> Rows = ExtractRows(Result.Output);
	const int32 Count = Rows.Num();
	if (Rows.Num() > 100)
	{
		Rows.SetNum(100);
	}
	// A field holding an object of one value ({"author": {"handle": "x"}}, as the free social tools
	// answer) reads as that value in rows, so a column bound to rows.author shows the handle.
	// output keeps the provider's shape.
	for (TSharedPtr<FJsonValue>& Row : Rows)
	{
		const TSharedPtr<FJsonObject> Record = Row.IsValid() && Row->Type == EJson::Object ? Row->AsObject() : nullptr;
		if (!Record.IsValid())
		{
			continue;
		}
		TSharedPtr<FJsonObject> Flat;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Record->Values)
		{
			const TSharedPtr<FJsonObject> Nested = Field.Value.IsValid() && Field.Value->Type == EJson::Object ? Field.Value->AsObject() : nullptr;
			if (Nested.IsValid() && Nested->Values.Num() == 1)
			{
				const TSharedPtr<FJsonValue> Only = Nested->Values.CreateConstIterator()->Value;
				if (Only.IsValid() && (Only->Type == EJson::String || Only->Type == EJson::Number || Only->Type == EJson::Boolean))
				{
					if (!Flat.IsValid())
					{
						Flat = MakeShared<FJsonObject>(*Record);
					}
					Flat->SetField(Field.Key, Only);
				}
			}
		}
		if (Flat.IsValid())
		{
			Row = MakeShared<FJsonValueObject>(Flat);
		}
	}
	Out->SetArrayField(TEXT("rows"), Rows);
	Out->SetNumberField(TEXT("count"), Count);
	const FString ModelUrl = ExtractModelUrl(Result.Output);
	if (!ModelUrl.IsEmpty())
	{
		Out->SetStringField(TEXT("modelUrl"), ModelUrl);
	}
	Out->SetField(TEXT("output"), Result.Output.IsValid() ? Result.Output : MakeShared<FJsonValueNull>());
	Out->SetObjectField(TEXT("receipt"), ReceiptJson(Result.Receipt));
	Done(FAshlarToolOutcome::Ok(Out));
}
