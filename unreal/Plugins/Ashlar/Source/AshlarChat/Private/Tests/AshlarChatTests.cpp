// Conversation, replay and Monid tool tests. Everything runs on recorded or scripted data except
// Ashlar.Chat.Live.Venice, which streams one real answer when VENICE_API_KEY is set, and
// Ashlar.Chat.Live.Monid, which runs one free endpoint when MONID_API_KEY is set.

#include "AshlarChat.h"
#include "AshlarConversation.h"
#include "AshlarLang.h"
#include "AshlarMonidTools.h"
#include "AshlarReplay.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SAshlarSurface.h"
#include "Tests/AutomationCommon.h"

#include <ashlar/message.h>

namespace AshlarChatTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** Scripted transport: replies in order; scheduled work runs at once. */
	class FScriptedTransport : public IAshlarHttpTransport
	{
	public:
		TArray<FAshlarHttpRequest> Sent;
		TArray<FAshlarHttpResponse> Replies;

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

		virtual void Schedule(float, TFunction<void()> Function) override { Function(); }
	};

	static TSharedRef<FAshlarMonidTools> MakeMonid(const TSharedRef<FScriptedTransport>& Transport, double Budget = 1.0, double Ceiling = 0.3)
	{
		FAshlarMonidToolsConfig Config;
		Config.BaseUrl = TEXT("https://api.monid.test");
		Config.ApiKey = TEXT("test-key");
		Config.Tenant = TEXT("player-test01");
		Config.SessionBudgetUsd = Budget;
		Config.MaxCostPerCallUsd = Ceiling;
		Config.Transport = Transport;
		return FAshlarMonidTools::Create(Config);
	}

	static TSharedPtr<FJsonObject> Args(const TCHAR* Json)
	{
		return AshlarJson::ParseObject(Json);
	}

	/** Runs a tool and returns its outcome (scripted transports answer synchronously). */
	static TOptional<FAshlarToolOutcome> CallNow(IAshlarToolSet& Set, const FString& Name, const TCHAR* Json, int32 Turn = 1)
	{
		TOptional<FAshlarToolOutcome> Out;
		FAshlarToolCallContext Context;
		Context.TurnIndex = Turn;
		Context.Caller = Name == TEXT("monid_run") ? EAshlarToolCaller::Program : EAshlarToolCaller::Model;
		Set.Call(Name, Args(Json), Context, [&Out](FAshlarToolOutcome Outcome) { Out = MoveTemp(Outcome); });
		return Out;
	}

	static FAshlarReplayRecord MakeRecord(const FString& Id, const FString& User, const TArray<FString>& Chunks, const TArray<double>& Times, const FString& After = FString())
	{
		FAshlarReplayRecord Record;
		Record.Id = Id;
		Record.User = User;
		Record.Library = TEXT("chat");
		Record.Model = TEXT("test-model");
		Record.After = After;
		Record.Chunks = Chunks;
		Record.DeltaTimesMs = Times;
		return Record;
	}

	static FAshlarConversationConfig ReplayConfig(const TSharedRef<FAshlarReplayLibrary>& Replays)
	{
		FAshlarConversationConfig Config;
		Config.Mode = EAshlarConversationMode::Replay;
		Config.Profile = FAshlarLibraryProfile::Standard(EAshlarLibrary::Chat);
		Config.Replays = Replays;
		Config.ReplayLibraries = { TEXT("chat") };
		Config.bManualReplayClock = true;
		return Config;
	}
}

using namespace AshlarChatTests;

// ---------------------------------------------------------------------------------------------
// The message protocol (prompt.md 6.3 and 7)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatProtocolTest, "Ashlar.Chat.Protocol", TestFlags)
bool FAshlarChatProtocolTest::RunTest(const FString&)
{
	FAshlarHostEvent Event;
	Event.Type = TEXT("continue_conversation");
	Event.HumanFriendlyMessage = TEXT("Save order");
	Event.FormStateJson = TEXT("{\"order\":{\"note\":{\"value\":\"rush\",\"componentType\":\"Input\"}}}");
	Event.ParamsJson = TEXT("{\"context\":{\"orderId\":42}}");

	const FString Context = FAshlarConversation::ActionContextJson(Event);
	TestEqual(TEXT("context array"), Context,
		TEXT("[\"User clicked: Save order\",{\"order\":{\"note\":{\"value\":\"rush\",\"componentType\":\"Input\"}}},{\"orderId\":42}]"));
	TestEqual(TEXT("model text (6.3)"), FAshlarConversation::UserModelText(Event.HumanFriendlyMessage, Context, FString()),
		TEXT("Save order\ncontext and form values = ") + Context);
	TestEqual(TEXT("stored user turn"), FAshlarConversation::StoreUserMessage(TEXT("Save order"), Context),
		TEXT("]]>openui:content\nSave order\n]]>openui:context\n") + Context);

	// No @ToAssistant context: the array has two elements.
	FAshlarHostEvent Plain = Event;
	Plain.ParamsJson = TEXT("{}");
	Plain.FormStateJson = TEXT("{}");
	TestEqual(TEXT("without context"), FAshlarConversation::ActionContextJson(Plain), TEXT("[\"User clicked: Save order\",{}]"));

	// Answers: content?library=..., end; the reader gets the program back.
	const FString Program = TEXT("root = Card([title])\ntitle = TextContent(\"Order\")");
	const FString Stored = FAshlarConversation::StoreAssistantMessage(Program, TEXT("ashlar-unreal"), true);
	TestEqual(TEXT("stored answer"), Stored, TEXT("]]>openui:content?library=ashlar-unreal\n") + Program + TEXT("\n]]>openui:end"));
	const ashlar::ParsedMessage Parsed = ashlar::parseMessage(AshlarLang::ToUtf8(Stored));
	TestEqual(TEXT("program back"), AshlarLang::ToFString(Parsed.content), Program);
	TestTrue(TEXT("end seen"), Parsed.end);
	TestEqual(TEXT("library attribute"), AshlarLang::ToFString(Parsed.attributes.find("library") ? Parsed.attributes.find("library")->asStringOr() : std::string()), TEXT("ashlar-unreal"));
	TestEqual(TEXT("ids with @ are encoded"), FAshlarConversation::StoreAssistantMessage(TEXT("x"), TEXT("support@1.2.0"), false),
		TEXT("]]>openui:content?library=support%401.2.0\nx"));

	// A regenerated answer: the last content section wins (7.3 rule 1).
	const FString Regenerated = FAshlarConversation::StoreAssistantMessage(TEXT("root = Card([a])"), TEXT("x"), false) + TEXT("\n")
		+ FAshlarConversation::StoreAssistantMessage(TEXT("root = Card([b])"), TEXT("x"), true);
	TestEqual(TEXT("last content wins"), FAshlarConversation::ProgramOf(Regenerated), TEXT("root = Card([b])"));

	// Error feedback (6.2) follows the message.
	const FString Errors = TEXT("[{\"source\":\"parser\",\"code\":\"unknown-component\",\"message\":\"x\"}]");
	TestTrue(TEXT("errors appended"), FAshlarConversation::UserModelText(TEXT("Again"), FString(), Errors).EndsWith(TEXT("fix them in this answer:\n") + Errors));
	TestEqual(TEXT("empty error list adds nothing"), FAshlarConversation::UserModelText(TEXT("Again"), FString(), TEXT("[]")), TEXT("Again"));

	// Prompt hashes (recorded with replays) are SHA-256 of the UTF-8 text.
	TestEqual(TEXT("sha-256"), AshlarPrompt::Hash(TEXT("abc")), TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Replay

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatReplayTimingTest, "Ashlar.Chat.Replay.TimingFidelity", TestFlags)
bool FAshlarChatReplayTimingTest::RunTest(const FString&)
{
	FAshlarReplayRecord Record = MakeRecord(TEXT("r"), TEXT("hi"), { TEXT("root = "), TEXT("Card(["), TEXT("t])\nt = TextContent(\"Hi\")") }, { 100.0, 100.0, 900.0 });
	FAshlarReplayToolRound Round;
	Round.AtMs = 50.0;
	Round.Calls.Add({ 0, TEXT("call_0"), TEXT("monid_discover"), TEXT("{\"query\":\"x\"}") });
	Round.Results.Add(TEXT("{\"endpoints\":[]}"));
	Record.ToolRounds.Add(Round);

	for (const float Speed : { 1.f, 2.f })
	{
		const TSharedRef<FAshlarReplayPlayer> Player = MakeShared<FAshlarReplayPlayer>();
		TArray<FString> Events;
		TArray<double> Times;
		FString Joined;
		bool bFinished = false;
		Player->OnToolRound.BindLambda([&](const FAshlarReplayToolRound&) { Events.Add(TEXT("round")); Times.Add(Player->GetElapsedMs()); });
		Player->OnDelta.BindLambda([&](const FString& Chunk) { Events.Add(TEXT("chunk")); Times.Add(Player->GetElapsedMs()); Joined += Chunk; });
		Player->OnFinished.BindLambda([&]() { bFinished = true; });
		Player->Start(Record, Speed, true);

		// Step the clock in 10 ms frames; every event lands on the first frame at or after its recorded time / speed.
		for (int32 Frame = 0; Frame < 200 && !bFinished; ++Frame)
		{
			Player->Advance(0.01);
		}
		TestTrue(TEXT("finished"), bFinished);
		TestEqual(TEXT("order"), FString::Join(Events, TEXT(",")), TEXT("round,chunk,chunk,chunk"));
		TestEqual(TEXT("byte-identical text"), Joined, Record.Program());
		const double Frame = 10.0 * Speed;
		TestTrue(TEXT("round on time"), Times.Num() == 4 && Times[0] >= 50.0 && Times[0] < 50.0 + Frame + 0.001);
		TestTrue(TEXT("chunks share a read"), Times.Num() == 4 && Times[1] == Times[2] && Times[1] >= 100.0 && Times[1] < 100.0 + Frame + 0.001);
		TestTrue(TEXT("last chunk on time"), Times.Num() == 4 && Times[3] >= 900.0 && Times[3] < 900.0 + Frame + 0.001);
	}

	// A record's own playback speed multiplies the player's: at 0.5 the stream takes twice as long
	// on the wall clock, and the recorded times are not changed.
	FAshlarReplayRecord Slow = Record;
	Slow.PlaybackSpeed = 0.5f;
	const TSharedRef<FAshlarReplayPlayer> Player = MakeShared<FAshlarReplayPlayer>();
	bool bFinished = false;
	Player->OnFinished.BindLambda([&]() { bFinished = true; });
	Player->Start(Slow, 1.f, true);
	int32 Frames = 0;
	while (!bFinished && Frames < 400)
	{
		Player->Advance(0.01);
		++Frames;
	}
	TestTrue(TEXT("half speed: the last chunk at 1.8 s"), bFinished && Frames >= 180 && Frames <= 181);
	TestEqual(TEXT("recorded times untouched"), Slow.DeltaTimesMs.Last(), 900.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatReplayMatchTest, "Ashlar.Chat.Replay.Matching", TestFlags)
bool FAshlarChatReplayMatchTest::RunTest(const FString&)
{
	FAshlarReplayLibrary Library;
	Library.Add(MakeRecord(TEXT("shop"), TEXT("A blacksmith shop with prices in gold: potions, arrows and a shield."), { TEXT("x") }, { 1.0 }));
	Library.Add(MakeRecord(TEXT("posts"), TEXT("Top posts on r/unrealengine this week with a score chart"), { TEXT("x") }, { 1.0 }));
	Library.Add(MakeRecord(TEXT("posts-more"), TEXT("Show more posts"), { TEXT("x") }, { 1.0 }, TEXT("posts")));
	FAshlarReplayRecord Hidden = MakeRecord(TEXT("hidden"), TEXT("Hidden prompt"), { TEXT("x") }, { 1.0 });
	Hidden.Order = -1;
	Library.Add(Hidden);

	float Score = 0.f;
	const FAshlarReplayRecord* Exact = Library.Match(TEXT("top posts on r/UnrealEngine this week, with a score chart!"), FString(), {}, 0.34f, &Score);
	TestTrue(TEXT("exact after normalizing"), Exact && Exact->Id == TEXT("posts") && Score == 1.f);
	const FAshlarReplayRecord* Close = Library.Match(TEXT("what are the top posts in unrealengine"), FString(), {});
	TestTrue(TEXT("closest by words"), Close && Close->Id == TEXT("posts"));
	TestNull(TEXT("unrelated"), Library.Match(TEXT("weather in Paris tomorrow"), FString(), {}));
	TestNull(TEXT("a follow-up needs its answer on screen"), Library.Match(TEXT("Show more posts"), TEXT("shop"), {}, 0.9f));
	const FAshlarReplayRecord* FollowUp = Library.Match(TEXT("Show more posts"), TEXT("posts"), {});
	TestTrue(TEXT("follow-up of the answer on screen"), FollowUp && FollowUp->Id == TEXT("posts-more"));
	TestNull(TEXT("library filter"), Library.Match(TEXT("Top posts on r/unrealengine this week with a score chart"), FString(), { TEXT("editor") }));

	const TArray<const FAshlarReplayRecord*> Chips = Library.Suggestions({}, TEXT("posts"), 10);
	TestEqual(TEXT("chips: follow-ups first, hidden left out"), Chips.Num(), 3);
	TestTrue(TEXT("follow-up first"), Chips.Num() > 0 && Chips[0]->Id == TEXT("posts-more"));

	// The file format round-trips.
	FAshlarReplayRecord Full = MakeRecord(TEXT("full"), TEXT("u"), { TEXT("a"), TEXT("b") }, { 10.0, 20.0 });
	Full.Monid.Add({ TEXT("POST"), TEXT("/v1/run"), TEXT("sft"), TEXT("/free/x"), 200, TEXT("{\"runId\":\"r1\",\"status\":\"COMPLETED\"}"), 120.0 });
	const TOptional<FAshlarReplayRecord> Back = FAshlarReplayRecord::FromJson(Full.ToJson());
	TestTrue(TEXT("round trip"), Back.IsSet() && Back->Program() == TEXT("ab") && Back->Monid.Num() == 1 && Back->Monid[0].Endpoint == TEXT("/free/x"));
	Full.PlaybackSpeed = 0.25f;
	const TOptional<FAshlarReplayRecord> Slowed = FAshlarReplayRecord::FromJson(Full.ToJson());
	TestTrue(TEXT("playback speed round trip"), Slowed.IsSet() && Slowed->PlaybackSpeed == 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatReplayFilesTest, "Ashlar.Chat.Replay.Files", TestFlags)
bool FAshlarChatReplayFilesTest::RunTest(const FString&)
{
	// Every committed replay loads, has matching chunk and time arrays, and non-decreasing times.
	FAshlarReplayLibrary Library;
	// The demo project's replays; a packaged plugin in another project carries a copy in Resources/TestData.
	FString Directory = FPaths::ProjectDir() / TEXT("Replays");
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar")); Plugin.IsValid() && !FPaths::DirectoryExists(Directory))
	{
		Directory = Plugin->GetBaseDir() / TEXT("Resources/TestData/unreal/AshlarDemo/Replays");
	}
	const int32 Loaded = Library.LoadDirectory(Directory);
	TestTrue(TEXT("replays found"), Loaded >= 12);
	for (const FAshlarReplayRecord& Record : Library.GetRecords())
	{
		bool bOrdered = true;
		for (int32 Index = 1; Index < Record.DeltaTimesMs.Num(); ++Index)
		{
			bOrdered &= Record.DeltaTimesMs[Index] >= Record.DeltaTimesMs[Index - 1];
		}
		TestTrue(FString::Printf(TEXT("%s: times non-decreasing"), *Record.Id), bOrdered);
		TestFalse(FString::Printf(TEXT("%s: has text"), *Record.Id), Record.Program().IsEmpty());
		TestFalse(FString::Printf(TEXT("%s: has a prompt"), *Record.Id), Record.User.IsEmpty());
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Conversation

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatConversationTest, "Ashlar.Chat.Conversation.TurnsAndErrorFeedback", TestFlags)
bool FAshlarChatConversationTest::RunTest(const FString&)
{
	const TSharedRef<FAshlarReplayLibrary> Replays = MakeShared<FAshlarReplayLibrary>();
	const FString ProgramA = TEXT("root = Card([t, b])\nt = TextContent(\"Order 42\")\nb = Button(\"Save\", @ToAssistant(\"Save order\", {orderId: 42}))");
	Replays->Add(MakeRecord(TEXT("a"), TEXT("Show my order"), { ProgramA.Left(20), ProgramA.Mid(20) }, { 50.0, 120.0 }));
	Replays->Add(MakeRecord(TEXT("b"), TEXT("Save order"), { TEXT("root = Card([t])\nt = TextContent(\"Saved\")") }, { 80.0 }, TEXT("a")));

	const TSharedRef<FAshlarConversation> Conversation = FAshlarConversation::Create(ReplayConfig(Replays));
	TestTrue(TEXT("system prompt built"), Conversation->GetSystemPrompt().Contains(TEXT("Card(")));
	TArray<FString> Deltas;
	Conversation->OnAssistantDelta.AddLambda([&Deltas](int32, const FString& Chunk) { Deltas.Add(Chunk); });

	TestTrue(TEXT("send"), Conversation->Send(TEXT("Show my order")));
	TestTrue(TEXT("busy while replaying"), Conversation->IsBusy());
	TestFalse(TEXT("no second send while busy"), Conversation->Send(TEXT("again")));
	Conversation->AdvanceReplay(1.0);
	TestFalse(TEXT("done"), Conversation->IsBusy());
	TestEqual(TEXT("two turns"), Conversation->GetTurns().Num(), 2);
	const FAshlarTurn* Answer = Conversation->GetTurn(1);
	TestTrue(TEXT("answer streamed as recorded"), Answer && Answer->Program == ProgramA && Deltas.Num() == 2 && Answer->ReplayId == TEXT("a"));
	TestEqual(TEXT("stored with markers"), Answer->Stored(TEXT("openui-chat")), FAshlarConversation::StoreAssistantMessage(ProgramA, TEXT("openui-chat"), true));

	// The rendered answer had an error: it travels with the next turn (6.2).
	const FString Errors = TEXT("[{\"source\":\"parser\",\"code\":\"unknown-component\",\"message\":\"Unknown component Foo\",\"statementId\":\"t\"}]");
	Conversation->ReportErrors(1, Errors, 1);

	// The button's action becomes the next user turn (6.3) and plays the follow-up replay.
	FAshlarHostEvent Event;
	Event.Type = TEXT("continue_conversation");
	Event.HumanFriendlyMessage = TEXT("Save order");
	Event.ParamsJson = TEXT("{\"context\":{\"orderId\":42}}");
	Event.FormStateJson = TEXT("{}");
	TestTrue(TEXT("action sent"), Conversation->SendAction(Event));
	const FAshlarTurn* User = Conversation->GetTurn(2);
	TestTrue(TEXT("action turn"), User && User->bFromAction && User->ErrorFeedbackJson == Errors);
	const TArray<FAshlarChatMessage> Request = Conversation->BuildRequestMessages(3);
	if (TestEqual(TEXT("system + 3 turns"), Request.Num(), 4))
	{
		TestEqual(TEXT("system first"), Request[0].Role, TEXT("system"));
		TestEqual(TEXT("assistant sees the program only"), Request[2].Content, ProgramA);
		TestEqual(TEXT("6.3 user text + 6.2 errors"), Request[3].Content, FAshlarConversation::UserModelText(TEXT("Save order"),
			TEXT("[\"User clicked: Save order\",{},{\"orderId\":42}]"), Errors));
	}
	Conversation->AdvanceReplay(1.0);
	TestEqual(TEXT("follow-up replay"), Conversation->GetTurn(3) ? Conversation->GetTurn(3)->ReplayId : FString(), TEXT("b"));

	// Regenerate keeps the earlier attempt in the stored message.
	TestTrue(TEXT("regenerate"), Conversation->Regenerate());
	Conversation->AdvanceReplay(1.0);
	const FAshlarTurn* Again = Conversation->GetTurn(3);
	TestTrue(TEXT("second attempt"), Again && Again->Attempts == 2);
	TestEqual(TEXT("stored keeps both, last wins"), FAshlarConversation::ProgramOf(Again->Stored(TEXT("openui-chat"))), Again->Program);

	// No recording: a clear failure, never a silent answer.
	AddExpectedMessage(TEXT("No recorded answer"), EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("unmatched send"), Conversation->Send(TEXT("Weather in Paris")));
	TestEqual(TEXT("failed"), static_cast<int32>(Conversation->GetTurns().Last().Status), static_cast<int32>(EAshlarTurnStatus::Failed));

	const TSharedPtr<FJsonObject> Transcript = AshlarJson::ParseObject(Conversation->ExportTranscriptJson());
	const TArray<TSharedPtr<FJsonValue>>* Turns = nullptr;
	TestTrue(TEXT("transcript"), Transcript.IsValid() && Transcript->TryGetArrayField(TEXT("turns"), Turns) && Turns->Num() == 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatToolLoopTest, "Ashlar.Chat.Conversation.ToolLoop", TestFlags)
bool FAshlarChatToolLoopTest::RunTest(const FString&)
{
	// A model that calls monid_discover (two fragmented calls in one round), then writes UI.
	const TArray<FString> RoundOne = {
		TEXT("{\"id\":\"c1\",\"model\":\"m\",\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_a\",\"type\":\"function\",\"function\":{\"name\":\"monid_discover\",\"arguments\":\"\"}}]}}]}"),
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"{\\\"query\\\":\\\"subreddit \"}}]}}]}"),
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":1,\"id\":\"call_b\",\"type\":\"function\",\"function\":{\"name\":\"monid_discover\",\"arguments\":\"{\\\"query\\\":\\\"youtube\\\"}\"}}]}}]}"),
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\"posts\\\",\\\"tags\\\":[\\\"free\\\"]}\"}}]}}]}"),
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\"}]}"),
	};
	const TArray<FString> RoundTwo = {
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"root = Card([t])\\n\"}}]}"),
		TEXT("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"t = TextContent(\\\"Posts\\\")\"},\"finish_reason\":\"stop\"}]}"),
	};

	TArray<FAshlarChatRequest> Requests;
	FAshlarConversationConfig Config;
	Config.Mode = EAshlarConversationMode::Compatible;
	Config.Model = TEXT("m");
	Config.MaxToolRounds = 3;
	Config.Profile = FAshlarLibraryProfile::Standard(EAshlarLibrary::Chat);
	Config.StreamOverride = [&Requests, RoundOne, RoundTwo](const FAshlarChatRequest& Request, FAshlarChatCallbacks Callbacks)
	{
		Requests.Add(Request);
		FAshlarChatStreamAccumulator Accumulator;
		for (const FString& Chunk : Requests.Num() == 1 ? RoundOne : RoundTwo)
		{
			FString Delta;
			Accumulator.ApplyChunk(Chunk, Delta);
			if (!Delta.IsEmpty())
			{
				Callbacks.OnDelta.ExecuteIfBound(Delta);
			}
		}
		Callbacks.OnCompleted.ExecuteIfBound(Accumulator.GetResult());
	};

	// The Monid tools answer discover from a scripted transport.
	const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
	const FString Cards = TEXT("{\"items\":[{\"provider\":\"sft\",\"providerDisplayName\":\"Simple Free Tools\",\"endpoint\":\"/free/reddit/subreddit-posts\",")
		TEXT("\"displayName\":\"Subreddit Posts\",\"displayDescription\":\"Get a subreddit's hot, new or top posts for free.\",")
		TEXT("\"price\":{\"type\":\"PER_CALL\",\"amount\":{\"value\":0,\"currency\":\"USD\"}},\"tags\":[\"free\"],\"metrics\":{\"status\":\"healthy\",\"runTimeMs\":{\"p50\":900,\"p95\":2100}},\"score\":0.93}],\"total\":1}");
	Transport->Reply(200, Cards);
	Transport->Reply(200, TEXT("{\"items\":[],\"total\":0}"));
	const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport);
	const TSharedRef<FAshlarToolHub> Hub = MakeShared<FAshlarToolHub>();
	Hub->Add(Monid);

	const TSharedRef<FAshlarConversation> Conversation = FAshlarConversation::Create(MoveTemp(Config), Hub);
	TestTrue(TEXT("prompt teaches monid_run"), Conversation->GetSystemPrompt().Contains(TEXT("monid_run")));
	Conversation->Send(TEXT("Top posts on r/unrealengine"));

	TestEqual(TEXT("two model rounds"), Requests.Num(), 2);
	if (Requests.Num() == 2)
	{
		TestEqual(TEXT("round one offers the model tools"), Requests[0].Tools.Num(), 2);
		const TArray<FAshlarChatMessage>& Messages = Requests[1].Messages;
		TestTrue(TEXT("assistant tool calls then results"), Messages.Num() == 5 && Messages[2].ToolCalls.Num() == 2
			&& Messages[3].ToolCallId == TEXT("call_a") && Messages[4].ToolCallId == TEXT("call_b"));
		TestEqual(TEXT("fragments accumulated"), Messages.Num() == 5 ? Messages[2].ToolCalls[0].Arguments : FString(),
			TEXT("{\"query\":\"subreddit posts\",\"tags\":[\"free\"]}"));
		TestTrue(TEXT("tool result is the discover card"), Messages.Num() == 5 && Messages[3].Content.Contains(TEXT("/free/reddit/subreddit-posts")));
	}
	TestTrue(TEXT("discover sent tags"), Transport->Sent.Num() == 2 && Transport->Sent[0].Url.EndsWith(TEXT("/v1/discover/endpoints"))
		&& Transport->Sent[0].Body.Contains(TEXT("\"tags\":[\"free\"]")));
	const FAshlarTurn* Answer = Conversation->GetTurn(1);
	TestTrue(TEXT("answer"), Answer && Answer->Status == EAshlarTurnStatus::Done && Answer->Program == TEXT("root = Card([t])\nt = TextContent(\"Posts\")"));
	TestTrue(TEXT("two steps"), Answer && Answer->Steps.Num() == 2 && Answer->Steps[0].Summary.Contains(TEXT("1 endpoints")));
	TestTrue(TEXT("card cached for runs"), Monid->FindCard(TEXT("sft"), TEXT("/free/reddit/subreddit-posts")) != nullptr);

	// The turn exports as a replay with its tool round.
	const TOptional<FAshlarReplayRecord> Replay = FAshlarReplayRecord::FromJson(Conversation->ExportReplay(1));
	TestTrue(TEXT("replay export"), Replay.IsSet() && Replay->ToolRounds.Num() == 1 && Replay->ToolRounds[0].Calls.Num() == 2 && Replay->Program() == Answer->Program);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Monid tools

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidRunTest, "Ashlar.Chat.Monid.RunHeadersAndReceipt", TestFlags)
bool FAshlarChatMonidRunTest::RunTest(const FString&)
{
	const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
	const FString Completed = TEXT("{\"runId\":\"01RUN\",\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\",\"status\":\"COMPLETED\",")
		TEXT("\"providerResponse\":{\"httpStatus\":200},\"cost\":{\"value\":0,\"currency\":\"USD\"},")
		TEXT("\"output\":{\"subreddit\":\"unrealengine\",\"posts\":[{\"title\":\"Nanite foliage\",\"score\":812},{\"title\":\"Lumen tips\",\"score\":455}]}}");
	Transport->Reply(200, Completed);
	Transport->Reply(200, Completed);
	Transport->Reply(200, Completed);
	const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport);
	TArray<FAshlarMonidReceipt> Receipts;
	Monid->OnReceipt().AddLambda([&Receipts](int32 Turn, const FAshlarMonidReceipt& Receipt) { Receipts.Add(Receipt); });

	const TCHAR* Run = TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\",\"input\":{\"subreddit\":\"unrealengine\",\"sort\":\"top\"},\"maxCost\":0.01}");
	const TOptional<FAshlarToolOutcome> First = CallNow(*Monid, TEXT("monid_run"), Run);
	TestTrue(TEXT("run ok"), First.IsSet() && First->bOk);
	if (Transport->Sent.Num() == 1)
	{
		const FAshlarHttpRequest& Sent = Transport->Sent[0];
		TestEqual(TEXT("tenant"), Sent.Headers.FindRef(TEXT("X-Monid-Tenant")), TEXT("player-test01"));
		TestTrue(TEXT("idempotency key"), Sent.Headers.FindRef(TEXT("Idempotency-Key")).StartsWith(TEXT("ashlar-")));
		TestTrue(TEXT("body fields go in input.body"), Sent.Body.Contains(TEXT("\"input\":{\"body\":{\"subreddit\":\"unrealengine\",\"sort\":\"top\"}}")));
		TestTrue(TEXT("program maxCost under the ceiling"), Sent.Body.Contains(TEXT("\"maxCost\":0.01")));
	}
	const TSharedPtr<FJsonObject> Data = First.IsSet() && First->Data.IsValid() ? First->Data->AsObject() : nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	TestTrue(TEXT("rows found in output.posts"), Data.IsValid() && Data->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() == 2);
	const TSharedPtr<FJsonObject>* Receipt = nullptr;
	TestTrue(TEXT("receipt in the result"), Data.IsValid() && Data->TryGetObjectField(TEXT("receipt"), Receipt) && (*Receipt)->GetStringField(TEXT("runId")) == TEXT("01RUN"));
	TestTrue(TEXT("receipt broadcast"), Receipts.Num() == 1 && Receipts[0].Status == TEXT("COMPLETED") && Receipts[0].Tenant == TEXT("player-test01"));

	// The same request in the same user action reuses its key (no second charge); other input does not.
	CallNow(*Monid, TEXT("monid_run"), Run);
	CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\",\"input\":{\"subreddit\":\"gamedev\"}}"));
	if (TestEqual(TEXT("three runs sent"), Transport->Sent.Num(), 3))
	{
		TestEqual(TEXT("same action, same key"), Transport->Sent[1].Headers.FindRef(TEXT("Idempotency-Key")), Transport->Sent[0].Headers.FindRef(TEXT("Idempotency-Key")));
		TestNotEqual(TEXT("new input, new key"), Transport->Sent[2].Headers.FindRef(TEXT("Idempotency-Key")), Transport->Sent[0].Headers.FindRef(TEXT("Idempotency-Key")));
		TestTrue(TEXT("default ceiling"), Transport->Sent[2].Body.Contains(TEXT("\"maxCost\":0.3")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidBudgetTest, "Ashlar.Chat.Monid.BudgetAndKey", TestFlags)
bool FAshlarChatMonidBudgetTest::RunTest(const FString&)
{
	// Budget: the ceiling is checked before anything is sent.
	{
		const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
		const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport, 0.05, 0.3);
		TArray<FAshlarMonidReceipt> Receipts;
		Monid->OnReceipt().AddLambda([&Receipts](int32, const FAshlarMonidReceipt& Receipt) { Receipts.Add(Receipt); });
		const TOptional<FAshlarToolOutcome> Refused = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"tripo\",\"endpoint\":\"/text-to-model/h-series\",\"input\":{\"prompt\":\"a lantern\"}}"));
		TestTrue(TEXT("refused"), Refused.IsSet() && !Refused->bOk && Refused->Error.Contains(TEXT("budget")));
		TestEqual(TEXT("nothing sent"), Transport->Sent.Num(), 0);
		TestTrue(TEXT("refusal receipt"), Receipts.Num() == 1 && Receipts[0].Status == TEXT("REFUSED") && Receipts[0].ErrorCode == TEXT("SESSION_BUDGET_EXCEEDED"));
	}
	// Over the per-run ceiling (known price): refused with the price.
	{
		const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
		const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport, 5.0, 0.3);
		Monid->ObserveResult(TEXT("monid_discover"), TEXT("{\"endpoints\":[{\"provider\":\"tripo\",\"endpoint\":\"/multiview-to-model/p-series\",\"priceUsd\":0.4,\"tags\":[\"no-markup\"]}]}"));
		const TOptional<FAshlarToolOutcome> Over = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"tripo\",\"endpoint\":\"/multiview-to-model/p-series\"}"));
		TestTrue(TEXT("over ceiling"), Over.IsSet() && !Over->bOk && Over->Error.Contains(TEXT("ceiling")));
		TestEqual(TEXT("nothing sent"), Transport->Sent.Num(), 0);
	}
	// No key: runs are refused with the reason; discovery uses the public catalog.
	{
		const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
		FAshlarMonidToolsConfig Config;
		Config.BaseUrl = TEXT("https://api.monid.test");
		Config.Transport = Transport;
		const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(Config);
		const TOptional<FAshlarToolOutcome> NoKey = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/youtube/search\"}"));
		TestTrue(TEXT("no key refusal"), NoKey.IsSet() && !NoKey->bOk && NoKey->Error.Contains(TEXT("MONID_API_KEY")));
		Transport->Reply(200, TEXT("{\"items\":[{\"provider\":\"sft\",\"endpoint\":\"/free/youtube/search\",\"displayName\":\"YouTube Search\",\"price\":{\"type\":\"PER_CALL\",\"amount\":{\"value\":0,\"currency\":\"USD\"}},\"tags\":[\"free\"]}],\"cursor\":null,\"total\":1}"));
		const TOptional<FAshlarToolOutcome> Catalog = CallNow(*Monid, TEXT("monid_discover"), TEXT("{\"query\":\"youtube search\",\"tags\":[\"free\"]}"));
		TestTrue(TEXT("public catalog"), Catalog.IsSet() && Catalog->bOk && Transport->Sent.Num() == 1
			&& Transport->Sent[0].Verb == TEXT("GET") && Transport->Sent[0].Url.Contains(TEXT("/public/v1/endpoints?q=youtube")) && Transport->Sent[0].Url.Contains(TEXT("tags=free"))
			&& !Transport->Sent[0].Headers.Contains(TEXT("Authorization")));
		TestTrue(TEXT("labelled"), Catalog.IsSet() && Catalog->ToModelText().Contains(TEXT("public catalog")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidAsyncTest, "Ashlar.Chat.Monid.AsyncModel", TestFlags)
bool FAshlarChatMonidAsyncTest::RunTest(const FString&)
{
	const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
	Transport->Reply(202, TEXT("{\"runId\":\"01TRIPO\",\"provider\":\"tripo\",\"endpoint\":\"/text-to-model/h-series\",\"status\":\"READY\"}"));
	Transport->Reply(200, TEXT("{\"runId\":\"01TRIPO\",\"status\":\"RUNNING\"}"));
	Transport->Reply(200, TEXT("{\"runId\":\"01TRIPO\",\"status\":\"COMPLETED\",\"providerResponse\":{\"httpStatus\":200},\"cost\":{\"value\":0.2,\"currency\":\"USD\"},")
		TEXT("\"output\":{\"task_id\":\"t1\",\"model\":{\"download_link\":\"https://files.monid.test/lantern.glb?sig=1\",\"content_type\":\"model/gltf-binary\"},")
		TEXT("\"rendered_image\":{\"download_link\":\"https://files.monid.test/lantern.webp\",\"content_type\":\"image/webp\"}}}"));
	const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport, 1.0, 0.3);
	const TOptional<FAshlarToolOutcome> Result = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"tripo\",\"endpoint\":\"/text-to-model/h-series\",\"input\":{\"prompt\":\"a brass lantern\"}}"));
	TestTrue(TEXT("completed after polling"), Result.IsSet() && Result->bOk);
	TestTrue(TEXT("polled the run"), Transport->Sent.Num() == 3 && Transport->Sent[1].Url.EndsWith(TEXT("/v1/runs/01TRIPO")) && Transport->Sent[1].Verb == TEXT("GET"));
	TestTrue(TEXT("polls keep the tenant"), Transport->Sent.Num() == 3 && Transport->Sent[2].Headers.FindRef(TEXT("X-Monid-Tenant")) == TEXT("player-test01"));
	const TSharedPtr<FJsonObject> Data = Result.IsSet() && Result->bOk ? Result->Data->AsObject() : nullptr;
	TestEqual(TEXT("model URL found"), Data.IsValid() ? Data->GetStringField(TEXT("modelUrl")) : FString(), TEXT("https://files.monid.test/lantern.glb?sig=1"));
	TestTrue(TEXT("charged"), FMath::IsNearlyEqual(Monid->GetSpentUsd(), 0.2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidFailoverTest, "Ashlar.Chat.Monid.Failover", TestFlags)
bool FAshlarChatMonidFailoverTest::RunTest(const FString&)
{
	const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
	// The free tier is rate limited (nothing charged); its regular-price twin answers.
	Transport->Reply(429, TEXT("{\"code\":429,\"errorCode\":\"RATE_LIMITED\",\"message\":\"Free tier limit reached: 30/min.\"}"));
	Transport->Reply(200, TEXT("{\"runId\":\"01PAID\",\"status\":\"COMPLETED\",\"providerResponse\":{\"httpStatus\":200},\"cost\":{\"value\":0.004,\"currency\":\"USD\"},")
		TEXT("\"output\":{\"results\":[{\"title\":\"Unreal Engine 5.8 released\",\"url\":\"https://example.com/a\"}]}}"));
	const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport);
	Monid->ObserveResult(TEXT("monid_discover"), TEXT("{\"endpoints\":[{\"provider\":\"tinyfish\",\"endpoint\":\"/free/search\",\"priceUsd\":0,\"tags\":[\"free\"],")
		TEXT("\"health\":\"healthy\",\"alternatives\":[{\"endpoint\":\"/search\",\"label\":\"Regular price\",\"priceUsd\":0.004}]}]}"));
	TArray<FAshlarMonidReceipt> Receipts;
	Monid->OnReceipt().AddLambda([&Receipts](int32, const FAshlarMonidReceipt& Receipt) { Receipts.Add(Receipt); });

	const TOptional<FAshlarToolOutcome> Result = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"tinyfish\",\"endpoint\":\"/free/search\",\"input\":{\"query\":\"unreal engine 5.8\"}}"));
	TestTrue(TEXT("answered by the alternative"), Result.IsSet() && Result->bOk);
	if (TestEqual(TEXT("two runs"), Transport->Sent.Num(), 2))
	{
		TestTrue(TEXT("second run on /search"), Transport->Sent[1].Body.Contains(TEXT("\"endpoint\":\"/search\"")));
		TestNotEqual(TEXT("a different request gets a new key"), Transport->Sent[1].Headers.FindRef(TEXT("Idempotency-Key")), Transport->Sent[0].Headers.FindRef(TEXT("Idempotency-Key")));
	}
	if (TestEqual(TEXT("two receipts"), Receipts.Num(), 2))
	{
		TestEqual(TEXT("first failed"), Receipts[0].ErrorCode, TEXT("RATE_LIMITED"));
		TestEqual(TEXT("not charged"), Receipts[0].CostUsd, 0.0);
		TestEqual(TEXT("failover noted"), Receipts[1].FailoverFrom, TEXT("tinyfish /free/search: RATE_LIMITED"));
		TestTrue(TEXT("second charged"), FMath::IsNearlyEqual(Receipts[1].CostUsd, 0.004));
	}
	const TSharedPtr<FJsonObject> Data = Result.IsSet() && Result->bOk ? Result->Data->AsObject() : nullptr;
	const TSharedPtr<FJsonObject>* Receipt = nullptr;
	TestTrue(TEXT("the program sees the failover"), Data.IsValid() && Data->TryGetObjectField(TEXT("receipt"), Receipt)
		&& (*Receipt)->GetStringField(TEXT("failoverFrom")).Contains(TEXT("RATE_LIMITED")));

	// Budget refusals and bad requests never fail over.
	FAshlarMonidRunResult Blocked;
	Blocked.Receipt.Status = TEXT("BLOCKED");
	Blocked.Error.Code = TEXT("BLOCKED");
	TestFalse(TEXT("no failover when blocked"), FAshlarMonidTools::ShouldFailOver(Blocked));
	FAshlarMonidRunResult Throttled;
	Throttled.Receipt.Status = TEXT("COMPLETED");
	Throttled.Receipt.ProviderHttpStatus = 429;
	TestTrue(TEXT("failover when the provider throttles"), FAshlarMonidTools::ShouldFailOver(Throttled));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidReplayTest, "Ashlar.Chat.Monid.ReplayTransport", TestFlags)
bool FAshlarChatMonidReplayTest::RunTest(const FString&)
{
	// Runs in replay mode go through the same client against recorded exchanges.
	TArray<FAshlarReplayExchange> Exchanges;
	Exchanges.Add({ TEXT("POST"), TEXT("/v1/run"), TEXT("sft"), TEXT("/free/reddit/subreddit-posts"), 200,
		TEXT("{\"runId\":\"01REC\",\"status\":\"COMPLETED\",\"providerResponse\":{\"httpStatus\":200},\"cost\":{\"value\":0,\"currency\":\"USD\"},\"output\":{\"posts\":[{\"title\":\"a\"}]}}"), 0.0 });
	FAshlarMonidToolsConfig Config;
	Config.bReplay = true;
	Config.Tenant = TEXT("player-replay");
	const TSharedRef<FAshlarReplayHttpTransport> Transport = MakeShared<FAshlarReplayHttpTransport>(Exchanges, 1.f, true);
	Config.Transport = Transport;
	const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(Config);
	TestTrue(TEXT("can run without a key in replay"), Monid->CanRun());
	const TOptional<FAshlarToolOutcome> Result = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\",\"input\":{\"subreddit\":\"unrealengine\"}}"));
	TestTrue(TEXT("recorded answer"), Result.IsSet() && Result->bOk);
	TestTrue(TEXT("headers still sent"), Transport->GetSent().Num() == 1 && Transport->GetSent()[0].Headers.Contains(TEXT("Idempotency-Key"))
		&& Transport->GetSent()[0].Headers.FindRef(TEXT("X-Monid-Tenant")) == TEXT("player-replay"));
	const TOptional<FAshlarToolOutcome> Missing = CallNow(*Monid, TEXT("monid_run"), TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/tiktok/search\"}"));
	TestTrue(TEXT("unrecorded run says so"), Missing.IsSet() && !Missing->bOk && Missing->Error.Contains(TEXT("no recording")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidInputRoutingTest, "Ashlar.Chat.Monid.InputRouting", TestFlags)
bool FAshlarChatMonidInputRoutingTest::RunTest(const FString&)
{
	// TinyFish's free search is a GET: its fields are queryParams (inspect says so). A program
	// writes them flat; they go to input.queryParams. Monid rejects the same fields in body with
	// 400 VALIDATION_FAILED (recorded 2026-12-20), and a rejected request never fails over.
	const TSharedRef<FScriptedTransport> Transport = MakeShared<FScriptedTransport>();
	Transport->Reply(200, TEXT(R"({"provider":"tinyfish","endpoint":"/free/search","method":"GET","description":"Search the live web.",)")
		TEXT(R"("input":{"queryParams":{"type":"object","properties":{"query":{"type":"string"},"domain_type":{"type":"string"}},"required":["query"]}},)")
		TEXT(R"("price":{"type":"PER_CALL","amount":{"value":0,"currency":"USD"}},"offer":{"label":"Free tier","regularEndpoint":"/search","limits":"30/min"},"tags":["free"]})"));
	Transport->Reply(400, TEXT(R"({"code":400,"message":"Invalid input for /free/search: queryParams.query: Invalid input: expected string, received undefined.","errorCode":"VALIDATION_FAILED"})"));
	const TSharedRef<FAshlarMonidTools> Monid = MakeMonid(Transport);
	TestTrue(TEXT("inspected"), CallNow(*Monid, TEXT("monid_inspect"), TEXT("{\"provider\":\"tinyfish\",\"endpoint\":\"/free/search\"}"), 1)->bOk);
	const TOptional<FAshlarToolOutcome> Result = CallNow(*Monid, TEXT("monid_run"),
		TEXT("{\"provider\":\"tinyfish\",\"endpoint\":\"/free/search\",\"input\":{\"query\":\"Unreal Engine 5.8 news\",\"domain_type\":\"news\"}}"));
	if (TestEqual(TEXT("inspect and one run, no failover"), Transport->Sent.Num(), 2))
	{
		TestTrue(TEXT("flat fields sent as queryParams"), Transport->Sent[1].Body.Contains(TEXT("\"input\":{\"queryParams\":{\"query\":\"Unreal Engine 5.8 news\",\"domain_type\":\"news\"}}")));
	}
	TestTrue(TEXT("rejection reported"), Result.IsSet() && !Result->bOk && Result->Error.Contains(TEXT("VALIDATION_FAILED")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatMonidLiveReplaysTest, "Ashlar.Chat.Monid.LiveReplays", TestFlags)
bool FAshlarChatMonidLiveReplaysTest::RunTest(const FString&)
{
	// The replays recorded against api.monid.ai: every run they recorded plays back through the
	// real client and tools (receipts, rows, a generated model), and no file carries a key.
	FString Directory = FPaths::ProjectDir() / TEXT("Replays");
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar")); Plugin.IsValid() && !FPaths::DirectoryExists(Directory))
	{
		Directory = Plugin->GetBaseDir() / TEXT("Resources/TestData/unreal/AshlarDemo/Replays");
	}
	FAshlarReplayLibrary Library;
	Library.LoadDirectory(Directory);
	int32 Live = 0;
	int32 Runs = 0;
	for (const FAshlarReplayRecord& Record : Library.GetRecords())
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Record.File);
		// Monid's hints in a run body name the header with a placeholder ("Bearer <API_KEY>"); a real key never appears.
		TestFalse(FString::Printf(TEXT("%s: no API key"), *Record.Id), Text.Contains(TEXT("monid_live_")) || Text.Contains(TEXT("Bearer monid")) || Text.Contains(TEXT("\"Authorization\"")));
		if (Record.MonidSource != TEXT("live"))
		{
			continue;
		}
		++Live;
		for (const FAshlarReplayExchange& Exchange : Record.Monid)
		{
			if (Exchange.Method != TEXT("POST") || Exchange.Path != TEXT("/v1/run"))
			{
				continue;
			}
			++Runs;
			const TSharedPtr<FJsonObject> Recorded = AshlarJson::ParseObject(Exchange.Body);
			FString RecordedRunId;
			if (Recorded.IsValid())
			{
				Recorded->TryGetStringField(TEXT("runId"), RecordedRunId);
			}
			TestFalse(FString::Printf(TEXT("%s: not a sample run"), *Record.Id), RecordedRunId.Contains(TEXT("SAMPLE")));

			FAshlarMonidToolsConfig Config;
			Config.bReplay = true;
			Config.Tenant = TEXT("player-replay");
			Config.Transport = MakeShared<FAshlarReplayHttpTransport>(Record.Monid, 1.f, true);
			const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(Config);
			TArray<FAshlarMonidReceipt> Receipts;
			Monid->OnReceipt().AddLambda([&Receipts](int32, const FAshlarMonidReceipt& Receipt) { Receipts.Add(Receipt); });

			const TSharedRef<FJsonObject> Call = MakeShared<FJsonObject>();
			Call->SetStringField(TEXT("provider"), Exchange.Provider);
			Call->SetStringField(TEXT("endpoint"), Exchange.Endpoint);
			if (const TSharedPtr<FJsonObject> Input = AshlarJson::ParseObject(Exchange.RequestInput))
			{
				Call->SetObjectField(TEXT("input"), Input);
			}
			const TOptional<FAshlarToolOutcome> Result = CallNow(*Monid, TEXT("monid_run"), *AshlarJson::Write(Call));
			const FString What = FString::Printf(TEXT("%s: %s %s %s"), *Record.Id, *Exchange.Provider, *Exchange.Endpoint, *Exchange.RequestInput);
			if (!TestTrue(What + TEXT(" plays back"), Result.IsSet() && Receipts.Num() > 0))
			{
				continue;
			}
			const FAshlarMonidReceipt& Receipt = Receipts.Last();
			if (!Result->bOk)
			{
				AddInfo(What + TEXT(" was recorded failing: ") + Result->Error);
				continue;
			}
			TestTrue(What + TEXT(" receipt"), Receipt.IsCompleted() && !Receipt.RunId.IsEmpty() && Receipt.CostUsd >= 0.0);
			const TSharedPtr<FJsonObject> Data = Result->Data.IsValid() ? Result->Data->AsObject() : nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
			FString ModelUrl;
			const bool bRows = Data.IsValid() && Data->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() > 0;
			const bool bModel = Data.IsValid() && Data->TryGetStringField(TEXT("modelUrl"), ModelUrl) && !ModelUrl.IsEmpty();
			TestTrue(What + TEXT(" has rows or a model"), bRows || bModel);
			if (bRows)
			{
				// {"author": {"handle": "x"}} reads as "x" in rows.
				const TSharedPtr<FJsonObject> First = (*Rows)[0]->AsObject();
				const TSharedPtr<FJsonObject>* Author = nullptr;
				TestFalse(What + TEXT(" single-value objects flattened"), First.IsValid() && First->TryGetObjectField(TEXT("author"), Author) && (*Author)->Values.Num() == 1);
			}
			if (bModel)
			{
				// Signed download links expire; the replay points at the file the run made, stored with the replays.
				TestTrue(What + TEXT(" model stored with the replays"), ModelUrl.StartsWith(TEXT("ashlar-replay://assets/")));
				const FString File = Directory / ModelUrl.Mid(FCString::Strlen(TEXT("ashlar-replay://")));
				if (!FPaths::FileExists(File))
				{
					AddInfo(FString::Printf(TEXT("%s is not in this checkout (it ships in the demo build)"), *FPaths::GetCleanFilename(File)));
				}
			}
		}
	}
	TestTrue(TEXT("live Monid replays"), Live >= 1 && Runs >= 1);
	AddInfo(FString::Printf(TEXT("%d live Monid replays, %d recorded runs played back"), Live, Runs));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Live (skipped without a key)

DEFINE_LATENT_AUTOMATION_COMMAND_FOUR_PARAMETER(FAshlarWaitForConversation, TSharedPtr<FAshlarConversation>, Conversation, TSharedPtr<SAshlarSurface>, Surface,
	FAutomationTestBase*, Test, double, StartSeconds);
bool FAshlarWaitForConversation::Update()
{
	if (Conversation->IsBusy() && FPlatformTime::Seconds() - StartSeconds < 120.0)
	{
		Surface->Flush();
		return false;
	}
	const FAshlarTurn* Answer = Conversation->GetTurn(1);
	Surface->EndStream();
	Surface->Flush();
	Test->TestTrue(TEXT("answer done"), Answer && Answer->Status == EAshlarTurnStatus::Done);
	Test->TestTrue(TEXT("streamed in chunks"), Answer && Answer->Chunks.Num() > 3);
	int32 Errors = 0;
	for (const FAshlarError& Error : Surface->GetErrors())
	{
		Errors += Error.bWarning ? 0 : 1;
	}
	Test->TestEqual(TEXT("rendered with no errors"), Errors, 0);
	Test->TestTrue(TEXT("a root widget"), Surface->GetReconciler().GetRootWidget().IsValid());
	Test->AddInfo(FString::Printf(TEXT("live answer: %d chunks, %.1f s, model %s, errors %s"), Answer ? Answer->Chunks.Num() : 0,
		Answer ? Answer->EndSeconds - Answer->StartSeconds : 0.0, Answer ? *Answer->Model : TEXT(""), *Surface->GetErrorsJson()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatLiveTest, "Ashlar.Chat.Live.Venice", TestFlags)
bool FAshlarChatLiveTest::RunTest(const FString&)
{
	const FString Key = FPlatformMisc::GetEnvironmentVariable(TEXT("VENICE_API_KEY")).TrimStartAndEnd();
	if (Key.IsEmpty())
	{
		AddInfo(TEXT("VENICE_API_KEY is not set: skipped"));
		return true;
	}
	FAshlarConversationConfig Config;
	Config.Mode = EAshlarConversationMode::Compatible;
	Config.Profile = FAshlarLibraryProfile::Standard(EAshlarLibrary::Chat);
	Config.Chat.BaseUrl = TEXT("https://api.venice.ai/api/v1");
	Config.Chat.ApiKey = Key;
	Config.Model = TEXT("claude-haiku-5-5");
	Config.Chat.DefaultModel = Config.Model;
	Config.MaxTokens = 700;
	Config.Temperature = 0.3f;
	Config.ExtraBody = AshlarJson::ParseObject(TEXT("{\"venice_parameters\":{\"include_venice_system_prompt\":false,\"disable_thinking\":true}}"));
	const TSharedRef<FAshlarConversation> Conversation = FAshlarConversation::Create(MoveTemp(Config));

	const TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).Library(EAshlarLibrary::Chat);
	Conversation->OnAssistantDelta.AddLambda([Surface](int32, const FString& Chunk) { Surface->AppendChunk(Chunk); });
	Conversation->Send(TEXT("A compact shop panel: three potions with prices in gold in a table, and a Buy button."));
	ADD_LATENT_AUTOMATION_COMMAND(FAshlarWaitForConversation(Conversation, Surface, this, FPlatformTime::Seconds()));
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_THREE_PARAMETER(FAshlarWaitForMonid, TSharedPtr<TOptional<FAshlarToolOutcome>>, Outcome, FAutomationTestBase*, Test, double, StartSeconds);
bool FAshlarWaitForMonid::Update()
{
	if (!Outcome->IsSet() && FPlatformTime::Seconds() - StartSeconds < 60.0)
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Data = Outcome->IsSet() && (*Outcome)->bOk && (*Outcome)->Data.IsValid() ? (*Outcome)->Data->AsObject() : nullptr;
	Test->TestTrue(TEXT("free run completed"), Data.IsValid());
	if (Data.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		const TSharedPtr<FJsonObject>* Receipt = nullptr;
		Test->TestTrue(TEXT("rows"), Data->TryGetArrayField(TEXT("rows"), Rows) && Rows->Num() > 0);
		Test->TestTrue(TEXT("receipt"), Data->TryGetObjectField(TEXT("receipt"), Receipt) && !(*Receipt)->GetStringField(TEXT("runId")).IsEmpty()
			&& (*Receipt)->GetNumberField(TEXT("costUsd")) == 0.0);
		Test->AddInfo(FString::Printf(TEXT("live run %s: %d rows, %.0f ms"), Receipt ? *(*Receipt)->GetStringField(TEXT("runId")) : TEXT(""),
			Rows ? Rows->Num() : 0, Receipt ? (*Receipt)->GetNumberField(TEXT("latencyMs")) : 0.0));
	}
	else if (Outcome->IsSet())
	{
		Test->AddError((*Outcome)->Error);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarChatLiveMonidTest, "Ashlar.Chat.Live.Monid", TestFlags)
bool FAshlarChatLiveMonidTest::RunTest(const FString&)
{
	// Inspect and one run of a free endpoint against api.monid.ai (costs nothing).
	const FString Key = FPlatformMisc::GetEnvironmentVariable(TEXT("MONID_API_KEY")).TrimStartAndEnd();
	if (Key.IsEmpty())
	{
		AddInfo(TEXT("MONID_API_KEY is not set: skipped"));
		return true;
	}
	FAshlarMonidToolsConfig Config;
	Config.ApiKey = Key;
	Config.Tenant = TEXT("ashlar-tests");
	Config.SessionBudgetUsd = 0.05;
	Config.MaxCostPerCallUsd = 0.01;
	const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(Config);
	const TSharedPtr<TOptional<FAshlarToolOutcome>> Outcome = MakeShared<TOptional<FAshlarToolOutcome>>();
	FAshlarToolCallContext Context;
	Context.TurnIndex = 1;
	Context.Caller = EAshlarToolCaller::Model;
	const TWeakPtr<FAshlarMonidTools> Weak = Monid;
	Monid->Call(TEXT("monid_inspect"), Args(TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\"}")), Context,
		[this, Weak, Outcome, Context](FAshlarToolOutcome Inspected) mutable
		{
			const TSharedPtr<FAshlarMonidTools> Tools = Weak.Pin();
			const TSharedPtr<FJsonObject> Card = Inspected.bOk && Inspected.Data.IsValid() ? Inspected.Data->AsObject() : nullptr;
			TestTrue(TEXT("inspect: input schema and output summary"), Card.IsValid() && Card->HasField(TEXT("input")) && Card->HasField(TEXT("summary")));
			if (!Tools.IsValid())
			{
				return;
			}
			Context.Caller = EAshlarToolCaller::Program;
			Tools->Call(TEXT("monid_run"), Args(TEXT("{\"provider\":\"sft\",\"endpoint\":\"/free/reddit/subreddit-posts\",\"input\":{\"subreddit\":\"unrealengine\",\"sort\":\"top\",\"postedWithin\":\"this-week\",\"limit\":3},\"maxCost\":0.01}")),
				Context, [Outcome](FAshlarToolOutcome Ran) { *Outcome = MoveTemp(Ran); });
		});
	ADD_LATENT_AUTOMATION_COMMAND(FAshlarWaitForMonid(Outcome, this, FPlatformTime::Seconds()));
	// Keeps the tools alive until the run is done.
	ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Monid]() {}, 0.f));
	return true;
}
