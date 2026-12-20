#include "Misc/AutomationTest.h"
#include "Net/AshlarChatClient.h"
#include "Net/AshlarMonidClient.h"
#include "Net/AshlarSseClient.h"
#include "Net/AshlarSseParser.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AshlarNetTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	static TArray<uint8> Bytes(const char* Utf8)
	{
		return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8), FCStringAnsi::Strlen(Utf8));
	}

	static TArray<FAshlarSseEvent> FeedChunks(FAshlarSseParser& Parser, const TArray<TArray<uint8>>& Chunks, bool bFinish = true)
	{
		TArray<FAshlarSseEvent> Events;
		for (const TArray<uint8>& Chunk : Chunks)
		{
			Parser.Feed(Chunk, Events);
		}
		if (bFinish)
		{
			Parser.Finish(Events);
		}
		return Events;
	}

	/** Splits a byte string at every given offset. */
	static TArray<TArray<uint8>> SplitAt(const TArray<uint8>& All, std::initializer_list<int32> Offsets)
	{
		TArray<TArray<uint8>> Out;
		int32 Start = 0;
		for (int32 Offset : Offsets)
		{
			Out.Add(TArray<uint8>(All.GetData() + Start, Offset - Start));
			Start = Offset;
		}
		Out.Add(TArray<uint8>(All.GetData() + Start, All.Num() - Start));
		return Out;
	}

	/** Drives the SSE client's transport entry points without a socket. */
	class FSseDriver : public FAshlarSseClient
	{
	public:
		using FAshlarSseClient::BeginStream;
		using FAshlarSseClient::ReceiveBytes;
		using FAshlarSseClient::ReceiveCompletion;
		using FAshlarSseClient::DrainQueue;
	};

	/** Scripted transport: answers requests from a queue and runs scheduled work at once. */
	class FFakeTransport : public IAshlarHttpTransport
	{
	public:
		TArray<FAshlarHttpRequest> Sent;
		TArray<FAshlarHttpResponse> Replies;
		int32 Scheduled = 0;

		void Reply(int32 Status, const FString& Body)
		{
			FAshlarHttpResponse Response;
			Response.Status = Status;
			Response.Body = Body;
			Replies.Add(Response);
		}

		virtual void Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback) override
		{
			Sent.Add(Request);
			FAshlarHttpResponse Response;
			if (Replies.Num() > 0)
			{
				Response = Replies[0];
				Replies.RemoveAt(0);
			}
			Callback(Response);
		}

		virtual void Schedule(float, TFunction<void()> Function) override
		{
			++Scheduled;
			Function();
		}
	};

	static TSharedRef<FAshlarMonidClient> MakeMonid(const TSharedRef<FFakeTransport>& Transport, double Budget = 1.0, double MaxCost = 0.01)
	{
		FAshlarMonidClient::FConfig Config;
		Config.BaseUrl = TEXT("https://api.monid.test/");
		Config.ApiKey = TEXT("test-key");
		Config.Tenant = TEXT("tenant-7");
		Config.SessionBudgetUsd = Budget;
		Config.DefaultMaxCostUsd = MaxCost;
		return FAshlarMonidClient::Create(Config, Transport);
	}
}

using namespace AshlarNetTests;

// ---------------------------------------------------------------------------------------------
// SSE parser

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSseSplitLinesTest, "Ashlar.Net.Sse.SplitLines", AshlarNetTests::TestFlags)
bool FAshlarSseSplitLinesTest::RunTest(const FString&)
{
	const TArray<uint8> All = Bytes("data: {\"a\":1}\n\ndata: second\n\n");
	for (int32 Cut = 1; Cut < All.Num(); ++Cut)
	{
		FAshlarSseParser Parser;
		const TArray<FAshlarSseEvent> Events = FeedChunks(Parser, SplitAt(All, { Cut }));
		if (!TestEqual(FString::Printf(TEXT("event count when split at %d"), Cut), Events.Num(), 2))
		{
			return false;
		}
		TestEqual(TEXT("first data"), Events[0].Data, TEXT("{\"a\":1}"));
		TestEqual(TEXT("second data"), Events[1].Data, TEXT("second"));
	}

	// One byte at a time.
	FAshlarSseParser Parser;
	TArray<FAshlarSseEvent> Events;
	for (uint8 Byte : All)
	{
		Parser.Feed(TConstArrayView<uint8>(&Byte, 1), Events);
	}
	TestEqual(TEXT("byte by byte"), Events.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSseSplitUtf8Test, "Ashlar.Net.Sse.SplitUtf8", AshlarNetTests::TestFlags)
bool FAshlarSseSplitUtf8Test::RunTest(const FString&)
{
	// "Größe 😀" : two 2-byte sequences and a 4-byte emoji, split inside each of them.
	const TArray<uint8> All = Bytes("data: Gr\xC3\xB6\xC3\x9F" "e \xF0\x9F\x98\x80\n\n");
	const int32 Prefix = 8; // "data: Gr"
	const TArray<TArray<uint8>> Chunks = SplitAt(All, { Prefix + 1, Prefix + 3, Prefix + 7, Prefix + 9 });

	FAshlarSseParser Parser;
	const TArray<FAshlarSseEvent> Events = FeedChunks(Parser, Chunks);
	if (!TestEqual(TEXT("one event"), Events.Num(), 1))
	{
		return false;
	}
	const FString Expected = FString(TEXT("Gr")) + TCHAR(0x00F6) + TCHAR(0x00DF) + TEXT("e ") + FString(UTF8_TO_TCHAR("\xF0\x9F\x98\x80"));
	TestEqual(TEXT("decoded text"), Events[0].Data, Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSseFieldsTest, "Ashlar.Net.Sse.Fields", AshlarNetTests::TestFlags)
bool FAshlarSseFieldsTest::RunTest(const FString&)
{
	// BOM, comments, CRLF split across chunks, multi-line data, event/id/retry fields.
	const TArray<uint8> All = Bytes("\xEF\xBB\xBF: keep-alive\r\nevent: delta\r\nid: 7\r\nretry: 1500\r\ndata: line one\r\ndata: line two\r\n\r\ndata:no-space\n\n");
	FAshlarSseParser Parser;
	const TArray<FAshlarSseEvent> Events = FeedChunks(Parser, SplitAt(All, { 2, 20, 47, 48 }));
	if (!TestEqual(TEXT("events"), Events.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("event name"), Events[0].Event, TEXT("delta"));
	TestEqual(TEXT("multi-line data"), Events[0].Data, TEXT("line one\nline two"));
	TestEqual(TEXT("id"), Events[0].Id, TEXT("7"));
	TestTrue(TEXT("retry"), Events[0].RetryMs.IsSet() && *Events[0].RetryMs == 1500);
	TestEqual(TEXT("default event name"), Events[1].Event, TEXT("message"));
	TestEqual(TEXT("value without space"), Events[1].Data, TEXT("no-space"));
	TestEqual(TEXT("id persists"), Events[1].Id, TEXT("7"));

	// A stream that closes without the final blank line still delivers its last event.
	FAshlarSseParser Tail;
	const TArray<FAshlarSseEvent> TailEvents = FeedChunks(Tail, { Bytes("data: last") });
	TestEqual(TEXT("unterminated tail"), TailEvents.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSseDoneAndErrorsTest, "Ashlar.Net.Sse.DoneAndErrors", AshlarNetTests::TestFlags)
bool FAshlarSseDoneAndErrorsTest::RunTest(const FString&)
{
	FAshlarSseEvent Done;
	Done.Data = TEXT("[DONE]");
	TestTrue(TEXT("[DONE] sentinel"), FAshlarSseClient::IsDoneSentinel(Done));
	Done.Data = TEXT("{\"choices\":[]}");
	TestFalse(TEXT("regular payload"), FAshlarSseClient::IsDoneSentinel(Done));

	TestEqual(TEXT("OpenAI error"), FAshlarSseClient::ExtractErrorMessage(TEXT("{\"error\":{\"message\":\"Invalid API key\",\"type\":\"auth\"}}")), TEXT("Invalid API key"));
	TestEqual(TEXT("flat message"), FAshlarSseClient::ExtractErrorMessage(TEXT("{\"message\":\"Rate limited\"}")), TEXT("Rate limited"));
	TestEqual(TEXT("string error"), FAshlarSseClient::ExtractErrorMessage(TEXT("{\"error\":\"model not found\"}")), TEXT("model not found"));
	TestEqual(TEXT("plain text"), FAshlarSseClient::ExtractErrorMessage(TEXT("  Bad Gateway \n")), TEXT("Bad Gateway"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSseClientFlowTest, "Ashlar.Net.Sse.ClientFlow", AshlarNetTests::TestFlags)
bool FAshlarSseClientFlowTest::RunTest(const FString&)
{
	// Failed streams log a warning by design.
	AddExpectedMessagePlain(TEXT("SSE stream ended: HttpError"), ELogVerbosity::Warning);
	AddExpectedMessagePlain(TEXT("SSE stream ended: TimedOut"), ELogVerbosity::Warning);

	// Events arrive in order, [DONE] is swallowed, the terminal callback fires exactly once.
	{
		const TSharedRef<FSseDriver, ESPMode::ThreadSafe> Client = MakeShared<FSseDriver, ESPMode::ThreadSafe>();
		TArray<FString> Seen;
		int32 Finished = 0;
		FAshlarSseResult Last;
		Client->BeginStream(
			FOnAshlarSseEvent::CreateLambda([&Seen](const FAshlarSseEvent& Event) { Seen.Add(Event.Data); }),
			FOnAshlarSseFinished::CreateLambda([&Finished, &Last](const FAshlarSseResult& Result) { ++Finished; Last = Result; }));

		const TArray<uint8> All = Bytes("data: one\n\ndata: two\n\ndata: [DONE]\n\n");
		for (const TArray<uint8>& Chunk : SplitAt(All, { 5, 13, 22 }))
		{
			Client->ReceiveBytes(Chunk);
		}
		Client->ReceiveCompletion(200, EHttpRequestStatus::Succeeded, EHttpFailureReason::None);
		Client->DrainQueue();

		TestTrue(TEXT("events"), Seen == TArray<FString> { TEXT("one"), TEXT("two") });
		TestEqual(TEXT("finished once"), Finished, 1);
		TestTrue(TEXT("completed"), Last.Succeeded());
		TestTrue(TEXT("saw [DONE]"), Last.bReceivedDone);
		TestEqual(TEXT("event count"), Last.EventCount, 2);
	}

	// HTTP errors surface the server's message; no event is delivered.
	{
		const TSharedRef<FSseDriver, ESPMode::ThreadSafe> Client = MakeShared<FSseDriver, ESPMode::ThreadSafe>();
		int32 Events = 0;
		FAshlarSseResult Last;
		Client->BeginStream(
			FOnAshlarSseEvent::CreateLambda([&Events](const FAshlarSseEvent&) { ++Events; }),
			FOnAshlarSseFinished::CreateLambda([&Last](const FAshlarSseResult& Result) { Last = Result; }));
		Client->ReceiveBytes(Bytes("{\"error\":{\"message\":\"Incorrect API key provided\"}}"));
		Client->ReceiveCompletion(401, EHttpRequestStatus::Succeeded, EHttpFailureReason::None);
		TestTrue(TEXT("http error outcome"), Last.Outcome == EAshlarStreamOutcome::HttpError);
		TestEqual(TEXT("status"), Last.HttpStatus, 401);
		TestTrue(TEXT("message"), Last.ErrorMessage.Contains(TEXT("Incorrect API key provided")));
		TestEqual(TEXT("no events"), Events, 0);
	}

	// Timeouts and cancellation.
	{
		const TSharedRef<FSseDriver, ESPMode::ThreadSafe> Client = MakeShared<FSseDriver, ESPMode::ThreadSafe>();
		FAshlarSseResult Last;
		Client->BeginStream(FOnAshlarSseEvent(), FOnAshlarSseFinished::CreateLambda([&Last](const FAshlarSseResult& Result) { Last = Result; }));
		Client->ReceiveCompletion(0, EHttpRequestStatus::Failed, EHttpFailureReason::TimedOut);
		TestTrue(TEXT("timeout outcome"), Last.Outcome == EAshlarStreamOutcome::TimedOut);
	}
	{
		const TSharedRef<FSseDriver, ESPMode::ThreadSafe> Client = MakeShared<FSseDriver, ESPMode::ThreadSafe>();
		int32 Finished = 0;
		int32 Events = 0;
		FAshlarSseResult Last;
		Client->BeginStream(
			FOnAshlarSseEvent::CreateLambda([&Events](const FAshlarSseEvent&) { ++Events; }),
			FOnAshlarSseFinished::CreateLambda([&Finished, &Last](const FAshlarSseResult& Result) { ++Finished; Last = Result; }));
		Client->ReceiveBytes(Bytes("data: queued\n\n"));
		Client->Cancel();
		Client->ReceiveCompletion(200, EHttpRequestStatus::Succeeded, EHttpFailureReason::None);
		Client->DrainQueue();
		TestTrue(TEXT("cancelled outcome"), Last.Outcome == EAshlarStreamOutcome::Cancelled);
		TestEqual(TEXT("finished once after cancel"), Finished, 1);
		TestEqual(TEXT("queued events dropped"), Events, 0);
		TestFalse(TEXT("not running"), Client->IsRunning());
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Chat

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatAccumulatorTest, "Ashlar.Net.Chat.Accumulator", AshlarNetTests::TestFlags)
bool FAshlarChatAccumulatorTest::RunTest(const FString&)
{
	FAshlarChatStreamAccumulator Acc;
	FString Delta;
	TestTrue(TEXT("role chunk"), Acc.ApplyChunk(TEXT("{\"id\":\"c1\",\"model\":\"m\",\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\"}}]}"), Delta));
	TestTrue(TEXT("empty delta"), Delta.IsEmpty());
	Acc.ApplyChunk(TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"root = \"}}]}"), Delta);
	TestEqual(TEXT("first delta"), Delta, TEXT("root = "));
	Acc.ApplyChunk(TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Card([title])\"}}]}"), Delta);
	TestEqual(TEXT("second delta"), Delta, TEXT("Card([title])"));

	// A tool call whose name and arguments arrive in fragments.
	Acc.ApplyChunk(TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_1\",\"type\":\"function\",\"function\":{\"name\":\"monid_\",\"arguments\":\"{\\\"q\\\":\"}}]}}]}"), Delta);
	Acc.ApplyChunk(TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"name\":\"run\",\"arguments\":\"\\\"weather\\\"}\"}}]}}]}"), Delta);
	Acc.ApplyChunk(TEXT("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\"}]}"), Delta);
	Acc.ApplyChunk(TEXT("{\"choices\":[],\"usage\":{\"prompt_tokens\":12,\"completion_tokens\":34,\"total_tokens\":46}}"), Delta);

	const FAshlarChatResult& Result = Acc.GetResult();
	TestEqual(TEXT("content"), Result.Content, TEXT("root = Card([title])"));
	TestEqual(TEXT("id"), Result.Id, TEXT("c1"));
	TestEqual(TEXT("finish reason"), Result.FinishReason, TEXT("tool_calls"));
	if (TestEqual(TEXT("tool calls"), Result.ToolCalls.Num(), 1))
	{
		TestEqual(TEXT("tool id"), Result.ToolCalls[0].Id, TEXT("call_1"));
		TestEqual(TEXT("tool name"), Result.ToolCalls[0].Name, TEXT("monid_run"));
		TestEqual(TEXT("tool args"), Result.ToolCalls[0].Arguments, TEXT("{\"q\":\"weather\"}"));
	}
	TestTrue(TEXT("usage"), Result.Usage.IsSet() && Result.Usage->TotalTokens == 46 && Result.Usage->PromptTokens == 12);

	FAshlarChatStreamAccumulator Failing;
	TestFalse(TEXT("error chunk"), Failing.ApplyChunk(TEXT("{\"error\":{\"message\":\"overloaded\"}}"), Delta));
	TestEqual(TEXT("error text"), Failing.GetError(), TEXT("overloaded"));
	TestFalse(TEXT("malformed chunk"), Failing.ApplyChunk(TEXT("{not json"), Delta));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatRequestBodyTest, "Ashlar.Net.Chat.RequestBody", AshlarNetTests::TestFlags)
bool FAshlarChatRequestBodyTest::RunTest(const FString&)
{
	FAshlarChatClient::FConfig Config;
	Config.BaseUrl = TEXT("https://api.example.test/v1/");
	Config.DefaultModel = TEXT("default-model");
	const FAshlarChatClient Client(Config);
	TestEqual(TEXT("url"), Client.GetCompletionsUrl(), TEXT("https://api.example.test/v1/chat/completions"));

	FAshlarChatRequest Request;
	Request.Messages = { FAshlarChatMessage::System(TEXT("You write OpenUI Lang.")), FAshlarChatMessage::User(TEXT("Show sales")) };
	Request.MaxTokens = 300;
	FAshlarToolDefinition Tool;
	Tool.Name = TEXT("monid_run");
	Tool.Description = TEXT("Run a tool");
	Request.Tools.Add(Tool);

	const FString Body = Client.BuildRequestBody(Request);
	TestTrue(TEXT("stream"), Body.Contains(TEXT("\"stream\":true")));
	TestTrue(TEXT("usage option"), Body.Contains(TEXT("\"include_usage\":true")));
	TestTrue(TEXT("default model"), Body.Contains(TEXT("\"model\":\"default-model\"")));
	TestTrue(TEXT("max tokens"), Body.Contains(TEXT("\"max_tokens\":300")));
	TestTrue(TEXT("tool"), Body.Contains(TEXT("\"name\":\"monid_run\"")) && Body.Contains(TEXT("\"type\":\"function\"")));
	TestTrue(TEXT("messages"), Body.Contains(TEXT("\"role\":\"system\"")) && Body.Contains(TEXT("Show sales")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Monid

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMonidRunTest, "Ashlar.Net.Monid.SyncRun", AshlarNetTests::TestFlags)
bool FAshlarMonidRunTest::RunTest(const FString&)
{
	const TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
	Transport->Reply(200, TEXT("{\"runId\":\"run_123\",\"provider\":\"sft\",\"endpoint\":\"/free/reddit/search\",\"status\":\"COMPLETED\",")
		TEXT("\"price\":{\"type\":\"PER_CALL\",\"amount\":{\"value\":0.002,\"currency\":\"USD\"}},\"cost\":{\"value\":0.0019,\"currency\":\"USD\"},")
		TEXT("\"output\":{\"posts\":[1,2,3]},\"providerResponse\":{\"httpStatus\":200}}"));
	const TSharedRef<FAshlarMonidClient> Monid = MakeMonid(Transport, 1.0, 0.01);

	FAshlarMonidRunRequest Request;
	Request.Provider = TEXT("sft");
	Request.Endpoint = TEXT("/free/reddit/search");
	Request.Body = MakeShared<FJsonObject>();
	Request.Body->SetStringField(TEXT("query"), TEXT("unreal engine"));
	Request.IdempotencyKey = TEXT("fixed-key");

	TOptional<FAshlarMonidRunResult> Result;
	Monid->Run(Request, [&Result](const FAshlarMonidRunResult& R) { Result = R; });

	if (!TestTrue(TEXT("completed synchronously"), Result.IsSet()) || !TestEqual(TEXT("one request"), Transport->Sent.Num(), 1))
	{
		return false;
	}
	const FAshlarHttpRequest& Sent = Transport->Sent[0];
	TestEqual(TEXT("url"), Sent.Url, TEXT("https://api.monid.test/v1/run"));
	TestEqual(TEXT("idempotency key"), Sent.Headers.FindRef(TEXT("Idempotency-Key")), TEXT("fixed-key"));
	TestEqual(TEXT("tenant"), Sent.Headers.FindRef(TEXT("X-Monid-Tenant")), TEXT("tenant-7"));
	TestEqual(TEXT("auth"), Sent.Headers.FindRef(TEXT("Authorization")), TEXT("Bearer test-key"));
	TestTrue(TEXT("maxCost"), Sent.Body.Contains(TEXT("\"maxCost\":0.01")));
	TestTrue(TEXT("input body"), Sent.Body.Contains(TEXT("\"input\":{\"body\":{\"query\":\"unreal engine\"}}")));

	TestTrue(TEXT("succeeded"), Result->bSucceeded);
	TestEqual(TEXT("receipt run id"), Result->Receipt.RunId, TEXT("run_123"));
	TestEqual(TEXT("receipt status"), Result->Receipt.Status, TEXT("COMPLETED"));
	TestEqual(TEXT("receipt provider"), Result->Receipt.Provider, TEXT("sft"));
	TestTrue(TEXT("receipt cost"), FMath::IsNearlyEqual(Result->Receipt.CostUsd, 0.0019));
	TestTrue(TEXT("latency measured"), Result->Receipt.LatencyMs >= 0.0);
	TestEqual(TEXT("provider status"), Result->ProviderHttpStatus, 200);
	TestTrue(TEXT("output"), Result->Output.IsValid() && Result->Output->Type == EJson::Object);
	TestTrue(TEXT("spent"), FMath::IsNearlyEqual(Monid->GetSpentUsd(), 0.0019));
	TestTrue(TEXT("nothing reserved"), FMath::IsNearlyZero(Monid->GetReservedUsd()));
	TestEqual(TEXT("receipt kept"), Monid->GetReceipts().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMonidAsyncTest, "Ashlar.Net.Monid.AsyncPolling", AshlarNetTests::TestFlags)
bool FAshlarMonidAsyncTest::RunTest(const FString&)
{
	const TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
	Transport->Reply(202, TEXT("{\"runId\":\"run_async\",\"status\":\"RUNNING\",\"price\":{\"type\":\"PER_CALL\",\"amount\":0.05}}"));
	Transport->Reply(200, TEXT("{\"runId\":\"run_async\",\"status\":\"RUNNING\"}"));
	Transport->Reply(200, TEXT("{\"runId\":\"run_async\",\"status\":\"COMPLETED\",\"cost\":{\"value\":4200,\"unit\":\"MICRO_DOLLAR\"},\"output\":[]}"));
	const TSharedRef<FAshlarMonidClient> Monid = MakeMonid(Transport, 1.0, 0.05);

	FAshlarMonidRunRequest Request;
	Request.Provider = TEXT("tripo");
	Request.Endpoint = TEXT("/text-to-3d");
	TOptional<FAshlarMonidRunResult> Result;
	Monid->Run(Request, [&Result](const FAshlarMonidRunResult& R) { Result = R; });

	if (!TestTrue(TEXT("finished"), Result.IsSet()))
	{
		return false;
	}
	TestEqual(TEXT("requests: run + two polls"), Transport->Sent.Num(), 3);
	TestEqual(TEXT("poll verb"), Transport->Sent[1].Verb, TEXT("GET"));
	TestEqual(TEXT("poll url"), Transport->Sent[1].Url, TEXT("https://api.monid.test/v1/runs/run_async"));
	TestEqual(TEXT("scheduled polls"), Transport->Scheduled, 2);
	TestTrue(TEXT("succeeded"), Result->bSucceeded);
	TestTrue(TEXT("micro dollars"), FMath::IsNearlyEqual(Result->Receipt.CostUsd, 0.0042));
	TestTrue(TEXT("idempotency key generated"), !Result->Receipt.IdempotencyKey.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMonidBudgetTest, "Ashlar.Net.Monid.Budget", AshlarNetTests::TestFlags)
bool FAshlarMonidBudgetTest::RunTest(const FString&)
{
	const TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
	const TSharedRef<FAshlarMonidClient> Monid = MakeMonid(Transport, 0.03, 0.02);

	Transport->Reply(200, TEXT("{\"runId\":\"r1\",\"status\":\"COMPLETED\",\"cost\":{\"value\":0.015,\"currency\":\"USD\"}}"));
	FAshlarMonidRunRequest Request;
	Request.Provider = TEXT("p");
	Request.Endpoint = TEXT("/e");
	TOptional<FAshlarMonidRunResult> First, Second;
	Monid->Run(Request, [&First](const FAshlarMonidRunResult& R) { First = R; });
	TestTrue(TEXT("first run allowed"), First.IsSet() && First->bSucceeded);

	// 0.015 spent; a 0.02 ceiling no longer fits a 0.03 budget, so nothing is sent.
	Monid->Run(Request, [&Second](const FAshlarMonidRunResult& R) { Second = R; });
	TestTrue(TEXT("refused"), Second.IsSet() && !Second->bSucceeded);
	TestEqual(TEXT("refusal code"), Second->Error.Code, TEXT("SESSION_BUDGET_EXCEEDED"));
	TestEqual(TEXT("refused receipt"), Second->Receipt.Status, TEXT("REFUSED"));
	TestEqual(TEXT("no request sent"), Transport->Sent.Num(), 1);
	TestFalse(TEXT("cannot afford"), Monid->CanAfford(0.02));
	TestTrue(TEXT("can afford smaller"), Monid->CanAfford(0.01));

	// A smaller explicit ceiling still fits.
	Transport->Reply(400, TEXT("{\"errorCode\":\"MAX_COST_EXCEEDED\",\"message\":\"Price 0.02 exceeds maxCost 0.01\"}"));
	Request.MaxCostUsd = 0.01;
	TOptional<FAshlarMonidRunResult> Third;
	Monid->Run(Request, [&Third](const FAshlarMonidRunResult& R) { Third = R; });
	TestTrue(TEXT("server rejection"), Third.IsSet() && !Third->bSucceeded);
	TestEqual(TEXT("server code"), Third->Error.Code, TEXT("MAX_COST_EXCEEDED"));
	TestTrue(TEXT("rejections are free"), FMath::IsNearlyEqual(Monid->GetSpentUsd(), 0.015));
	TestTrue(TEXT("reservation released"), FMath::IsNearlyZero(Monid->GetReservedUsd()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMonidParseTest, "Ashlar.Net.Monid.Parsing", AshlarNetTests::TestFlags)
bool FAshlarMonidParseTest::RunTest(const FString&)
{
	const TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
	Transport->Reply(200, TEXT("{\"query\":\"weather\",\"count\":1,\"results\":[{\"provider\":\"openweather\",\"providerName\":\"OpenWeather\",")
		TEXT("\"endpoint\":\"/current\",\"description\":\"Current weather\",\"price\":{\"type\":\"PER_CALL\",\"amount\":{\"value\":0.0013,\"currency\":\"USD\"}},")
		TEXT("\"score\":0.91,\"tags\":[\"no-markup\"],\"metrics\":{\"status\":\"healthy\",\"runTimeMs\":{\"p50\":420,\"p95\":1300}}}]}"));
	const TSharedRef<FAshlarMonidClient> Monid = MakeMonid(Transport);

	TOptional<FAshlarMonidDiscoverResult> Found;
	Monid->Discover(TEXT("weather"), 5, [&Found](const FAshlarMonidDiscoverResult& R) { Found = R; });
	if (TestTrue(TEXT("discover ok"), Found.IsSet() && Found->bSucceeded && Found->Endpoints.Num() == 1))
	{
		const FAshlarMonidEndpoint& E = Found->Endpoints[0];
		TestEqual(TEXT("provider"), E.Provider, TEXT("openweather"));
		TestEqual(TEXT("endpoint"), E.Endpoint, TEXT("/current"));
		TestTrue(TEXT("price"), FMath::IsNearlyEqual(E.PriceUsd, 0.0013));
		TestEqual(TEXT("price type"), E.PriceType, TEXT("PER_CALL"));
		TestEqual(TEXT("health"), E.Health, TEXT("healthy"));
		TestTrue(TEXT("p50"), E.P50Ms.IsSet() && *E.P50Ms == 420.0);
		TestTrue(TEXT("limit sent"), Transport->Sent[0].Body.Contains(TEXT("\"limit\":5")));
	}

	TestTrue(TEXT("bare number"), FMath::IsNearlyEqual(FAshlarMonidClient::ParseMoneyUsd(MakeShared<FJsonValueNumber>(0.25)), 0.25));
	const TSharedRef<FJsonObject> Cents = MakeShared<FJsonObject>();
	Cents->SetNumberField(TEXT("value"), 12.0);
	Cents->SetStringField(TEXT("unit"), TEXT("CENT"));
	TestTrue(TEXT("cents"), FMath::IsNearlyEqual(FAshlarMonidClient::ParseMoneyUsd(MakeShared<FJsonValueObject>(Cents)), 0.12));
	TestTrue(TEXT("null cost"), FMath::IsNearlyZero(FAshlarMonidClient::ParseMoneyUsd(MakeShared<FJsonValueNull>())));

	FAshlarHttpResponse RateLimited;
	RateLimited.Status = 429;
	RateLimited.Body = TEXT("<html>slow down</html>");
	TestEqual(TEXT("status default code"), FAshlarMonidClient::ParseError(RateLimited).Code, TEXT("RATE_LIMITED"));

	FAshlarHttpResponse Offline;
	TestEqual(TEXT("network error"), FAshlarMonidClient::ParseError(Offline).Code, TEXT("NETWORK_ERROR"));

	// BLOCKED runs are terminal, not charged, and explain why.
	Transport->Reply(200, TEXT("{\"runId\":\"rb\",\"status\":\"BLOCKED\",\"controls\":[]}"));
	FAshlarMonidRunRequest Request;
	Request.Provider = TEXT("p");
	Request.Endpoint = TEXT("/e");
	TOptional<FAshlarMonidRunResult> Blocked;
	Monid->Run(Request, [&Blocked](const FAshlarMonidRunResult& R) { Blocked = R; });
	TestTrue(TEXT("blocked"), Blocked.IsSet() && !Blocked->bSucceeded && Blocked->Error.Code == TEXT("BLOCKED"));
	TestTrue(TEXT("blocked is free"), FMath::IsNearlyZero(Monid->GetSpentUsd()));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarMonidLiveShapesTest, "Ashlar.Net.Monid.LiveShapes", AshlarNetTests::TestFlags)
bool FAshlarMonidLiveShapesTest::RunTest(const FString&)
{
	// Bodies as api.monid.ai answered them on 2026-12-20 (trimmed): inspect puts the output's field
	// names in summary, tiered prices list their options, and a free run carries cost and billing.
	const TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
	Transport->Reply(200, TEXT(R"({"provider":"sft","providerName":"Simple Free Tools","endpoint":"/free/reddit/subreddit-posts",)")
		TEXT(R"("description":"Get a subreddit's hot, new or top posts for free.","summary":"Returns up to limit posts (at most 25), each with id, url (the Reddit post), title, subreddit, author, text, likes (score), comments and postedAt.",)")
		TEXT(R"("method":"POST","input":{"body":{"type":"object","properties":{"subreddit":{"type":"string"},"sort":{"type":"string","enum":["hot","new","top"]}},"required":["subreddit"]},"bodyType":"json"},)")
		TEXT(R"("price":{"type":"PER_CALL","amount":{"value":0,"currency":"USD"}},"docUrl":"","notes":[],"offer":{"label":"Free tier","limits":"50/hour, 200/day"},)")
		TEXT(R"("tags":["free"],"categories":["reddit","sft"],"metrics":{"status":"healthy","runTimeMs":{"p50":10618,"p95":16819}}})"));
	Transport->Reply(200, TEXT(R"({"provider":"tripo","endpoint":"/text-to-model/h-series","description":"Generate a detailed, textured 3D model from a text prompt.",)")
		TEXT(R"("price":{"type":"TIERED","amount":{"value":0.1,"currency":"USD"},"tiers":[{"label":"H3.1 base","when":{"model":"v3.1-20260211"},"price":{"type":"PER_CALL","amount":{"value":0.1,"currency":"USD"}},"role":"primary"},)")
		TEXT(R"({"label":"Texture","when":{"texture":true},"price":{"type":"PER_CALL","amount":{"value":0.1,"currency":"USD"}}}]},"tags":["no-markup"],"metrics":{"status":"unknown"}})"));
	Transport->Reply(200, TEXT(R"({"runId":"01MAAQZJ6HPSYYDJTXP74BKDBX","provider":"sft","endpoint":"/free/reddit/subreddit-posts","tenantId":"tnt_01MAAQZHWERKPTV5RV3A605P2J",)")
		TEXT(R"("status":"COMPLETED","outputSizeBytes":2200,"providerResponse":{"httpStatus":200},"price":{"type":"PER_CALL","amount":{"value":0,"currency":"USD"}},)")
		TEXT(R"("cost":{"value":0,"currency":"USD"},"billing":{"reportedCost":{"currency":"USD","value":0,"unit":"MICRO_DOLLAR"}},"resultCount":1,"billedUnits":1,)")
		TEXT(R"("createdAt":"2026-12-20T22:08:30.706Z","completedAt":"2026-12-20T22:08:38.263Z",)")
		TEXT(R"("output":{"subreddit":"unrealengine","posts":[{"id":"1ym26y3","author":{"handle":"Scifi_fans"},"title":"A post","likes":95,"comments":202}]}})"));
	const TSharedRef<FAshlarMonidClient> Monid = MakeMonid(Transport, 1.0, 0.3);

	TOptional<FAshlarMonidInspectResult> Reddit, Tripo;
	Monid->Inspect(TEXT("sft"), TEXT("/free/reddit/subreddit-posts"), [&Reddit](const FAshlarMonidInspectResult& R) { Reddit = R; });
	Monid->Inspect(TEXT("tripo"), TEXT("/text-to-model/h-series"), [&Tripo](const FAshlarMonidInspectResult& R) { Tripo = R; });
	if (TestTrue(TEXT("inspect ok"), Reddit.IsSet() && Reddit->bSucceeded && Tripo.IsSet() && Tripo->bSucceeded))
	{
		TestTrue(TEXT("summary names the output fields"), Reddit->Endpoint.Summary.Contains(TEXT("likes (score), comments")));
		TestEqual(TEXT("description kept"), Reddit->Endpoint.Description, TEXT("Get a subreddit's hot, new or top posts for free."));
		TestTrue(TEXT("free"), Reddit->Endpoint.IsFree());
		TestEqual(TEXT("offer limits"), Reddit->Endpoint.OfferLimits, TEXT("50/hour, 200/day"));
		TestTrue(TEXT("p95"), Reddit->Endpoint.P95Ms.IsSet() && *Reddit->Endpoint.P95Ms == 16819.0);
		TestTrue(TEXT("input schema"), Reddit->Endpoint.Input.IsValid() && Reddit->Endpoint.Input->HasField(TEXT("body")));
		TestTrue(TEXT("tiered price: lowest"), FMath::IsNearlyEqual(Tripo->Endpoint.PriceUsd, 0.1));
		TestEqual(TEXT("tier options"), FString::Join(Tripo->Endpoint.PriceOptions, TEXT(" | ")),
			TEXT("H3.1 base: $0.10 when model=v3.1-20260211 | Texture: $0.10 when texture=true"));
	}

	FAshlarMonidRunRequest Request;
	Request.Provider = TEXT("sft");
	Request.Endpoint = TEXT("/free/reddit/subreddit-posts");
	Request.Body = MakeShared<FJsonObject>();
	Request.Body->SetStringField(TEXT("subreddit"), TEXT("unrealengine"));
	TOptional<FAshlarMonidRunResult> Run;
	Monid->Run(Request, [&Run](const FAshlarMonidRunResult& R) { Run = R; });
	if (TestTrue(TEXT("free run completed"), Run.IsSet() && Run->bSucceeded))
	{
		TestEqual(TEXT("run id"), Run->Receipt.RunId, TEXT("01MAAQZJ6HPSYYDJTXP74BKDBX"));
		TestEqual(TEXT("provider status"), Run->Receipt.ProviderHttpStatus, 200);
		TestTrue(TEXT("cost {value: 0}"), FMath::IsNearlyZero(Run->Receipt.CostUsd));
		TestTrue(TEXT("output kept"), Run->Output.IsValid() && Run->Output->Type == EJson::Object);
	}
	// A synchronous run is held open while the provider works (p95 17 s): longer than discover's timeout.
	TestTrue(TEXT("run timeout"), Transport->Sent.Num() == 3 && Transport->Sent[2].TimeoutSeconds >= 90.f && Transport->Sent[0].TimeoutSeconds < 90.f);
	TestEqual(TEXT("nothing in flight"), Monid->GetRunsInFlight(), 0);
	return true;
}

#endif
