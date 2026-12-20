#include "AshlarConversation.h"

#include "AshlarChat.h"
#include "AshlarLang.h"
#include "AshlarMonidTools.h"
#include "AshlarSettings.h"
#include "HAL/PlatformTime.h"

#include <ashlar/message.h>

namespace AshlarConversationText
{
	static const TCHAR* ContentMarker = TEXT("]]>openui:content");
	static const TCHAR* ContextMarker = TEXT("]]>openui:context");
	static const TCHAR* EndMarker = TEXT("]]>openui:end");

	static FString LibraryAttribute(const FString& LibraryId)
	{
		if (LibraryId.IsEmpty())
		{
			return FString();
		}
		// application/x-www-form-urlencoded, as URLSearchParams writes it.
		FString Encoded;
		for (const TCHAR Char : LibraryId)
		{
			if (FChar::IsAlnum(Char) || Char == TEXT('-') || Char == TEXT('_') || Char == TEXT('.') || Char == TEXT('*'))
			{
				Encoded.AppendChar(Char);
			}
			else
			{
				const FTCHARToUTF8 Utf8(FString(1, &Char));
				for (int32 Index = 0; Index < Utf8.Length(); ++Index)
				{
					Encoded += FString::Printf(TEXT("%%%02X"), static_cast<uint8>(Utf8.Get()[Index]));
				}
			}
		}
		return TEXT("?library=") + Encoded;
	}
}

// ---------------------------------------------------------------------------------------------
// Turn

FString FAshlarTurn::Stored(const FString& LibraryId) const
{
	if (bUser)
	{
		return FAshlarConversation::StoreUserMessage(Message, ContextJson);
	}
	const FString Latest = FAshlarConversation::StoreAssistantMessage(Program, LibraryId, Status == EAshlarTurnStatus::Done);
	return PreviousStored.IsEmpty() ? Latest : PreviousStored + TEXT("\n") + Latest;
}

FString FAshlarTurn::ModelText() const
{
	return bUser ? FAshlarConversation::UserModelText(Message, ContextJson, ErrorFeedbackJson) : Program;
}

// ---------------------------------------------------------------------------------------------
// Protocol

FString FAshlarConversation::StoreUserMessage(const FString& Message, const FString& ContextJson)
{
	FString Out = FString(AshlarConversationText::ContentMarker) + TEXT("\n") + Message;
	if (!ContextJson.IsEmpty())
	{
		Out += FString(TEXT("\n")) + AshlarConversationText::ContextMarker + TEXT("\n") + ContextJson;
	}
	return Out;
}

FString FAshlarConversation::StoreAssistantMessage(const FString& Program, const FString& LibraryId, bool bEnded)
{
	FString Out = FString(AshlarConversationText::ContentMarker) + AshlarConversationText::LibraryAttribute(LibraryId) + TEXT("\n") + Program;
	if (bEnded)
	{
		Out += FString(TEXT("\n")) + AshlarConversationText::EndMarker;
	}
	return Out;
}

FString FAshlarConversation::UserModelText(const FString& Message, const FString& ContextJson, const FString& ErrorFeedbackJson)
{
	FString Out = Message;
	if (!ContextJson.IsEmpty())
	{
		Out += TEXT("\ncontext and form values = ") + ContextJson;
	}
	if (!ErrorFeedbackJson.IsEmpty() && ErrorFeedbackJson != TEXT("[]"))
	{
		Out += TEXT("\n\nYour previous answer had these errors; fix them in this answer:\n") + ErrorFeedbackJson;
	}
	return Out;
}

FString FAshlarConversation::ActionContextJson(const FAshlarHostEvent& Event)
{
	TArray<TSharedPtr<FJsonValue>> Context;
	Context.Add(MakeShared<FJsonValueString>(TEXT("User clicked: ") + Event.HumanFriendlyMessage));
	const TSharedPtr<FJsonValue> FormState = AshlarJson::ParseValue(Event.FormStateJson);
	Context.Add(FormState.IsValid() ? FormState : MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()));
	if (const TSharedPtr<FJsonObject> Params = AshlarJson::ParseObject(Event.ParamsJson))
	{
		if (const TSharedPtr<FJsonValue> Value = Params->TryGetField(TEXT("context")); Value.IsValid() && !Value->IsNull())
		{
			Context.Add(Value);
		}
	}
	return AshlarJson::Write(Context);
}

FString FAshlarConversation::ProgramOf(const FString& Stored)
{
	return AshlarLang::ToFString(ashlar::parseMessage(AshlarLang::ToUtf8(Stored)).content);
}

// ---------------------------------------------------------------------------------------------
// Config

FAshlarConversationConfig FAshlarConversationConfig::FromSettings(FAshlarLibraryProfile Profile, TArray<FString> ReplayLibraries, TSharedPtr<FAshlarReplayLibrary> Replays)
{
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	FAshlarConversationConfig Config;
	Config.Profile = MoveTemp(Profile);
	Config.ReplayLibraries = MoveTemp(ReplayLibraries);
	Config.Replays = MoveTemp(Replays);
	Config.ReplaySpeed = Settings->ReplaySpeed;
	Config.MaxTokens = Settings->MaxTokens;
	Config.Temperature = Settings->Temperature;
	Config.MaxToolRounds = Settings->MaxToolRounds;
	Config.Chat.ActivityTimeoutSeconds = Settings->StreamIdleTimeoutSeconds;
	Config.Chat.TotalTimeoutSeconds = 300.f;

	const FString GatewayKey = Settings->ResolveApiKey();
	const FString CompatibleKey = Settings->ResolveCompatibleApiKey();
	EAshlarProviderSetting Provider = Settings->GetEffectiveProvider();
	if (Provider == EAshlarProviderSetting::Auto)
	{
		Provider = !GatewayKey.IsEmpty() ? EAshlarProviderSetting::Gateway
			: !CompatibleKey.IsEmpty() ? EAshlarProviderSetting::OpenAICompatible
			: EAshlarProviderSetting::Replay;
		if (Provider == EAshlarProviderSetting::Replay)
		{
			Config.ModeNote = FString::Printf(TEXT("No model key (%s or %s): recorded answers"), *Settings->ApiKeyEnvVar, *Settings->CompatibleApiKeyEnvVar);
		}
	}

	if (Provider == EAshlarProviderSetting::Gateway && !GatewayKey.IsEmpty())
	{
		Config.Mode = EAshlarConversationMode::Gateway;
		Config.Chat.BaseUrl = Settings->EndpointBaseUrl;
		Config.Chat.ApiKey = GatewayKey;
		Config.Model = Settings->ModelId;
		Config.bCloudMode = Settings->bGatewayCloudMode;
	}
	else if (Provider == EAshlarProviderSetting::OpenAICompatible && !CompatibleKey.IsEmpty())
	{
		Config.Mode = EAshlarConversationMode::Compatible;
		Config.Chat.BaseUrl = Settings->CompatibleBaseUrl;
		Config.Chat.ApiKey = CompatibleKey;
		Config.Model = Settings->CompatibleModelId;
		Config.ExtraBody = AshlarJson::ParseObject(Settings->CompatibleExtraBodyJson);
	}
	else
	{
		if (Provider != EAshlarProviderSetting::Replay)
		{
			Config.ModeNote = TEXT("The selected provider has no key: recorded answers");
		}
		Config.Mode = EAshlarConversationMode::Replay;
	}
	Config.Chat.DefaultModel = Config.Model;
	return Config;
}

// ---------------------------------------------------------------------------------------------
// Conversation

TSharedRef<FAshlarConversation> FAshlarConversation::Create(FAshlarConversationConfig Config, TSharedPtr<FAshlarToolHub> Tools)
{
	TSharedRef<FAshlarConversation> Conversation = MakeShareable(new FAshlarConversation(MoveTemp(Config), MoveTemp(Tools)));
	Conversation->Initialize();
	return Conversation;
}

FAshlarConversation::FAshlarConversation(FAshlarConversationConfig InConfig, TSharedPtr<FAshlarToolHub> InTools)
	: Config(MoveTemp(InConfig))
	, Tools(InTools.IsValid() ? MoveTemp(InTools) : MakeShared<FAshlarToolHub>())
{
}

FAshlarConversation::~FAshlarConversation()
{
	++Generation;
	if (ActiveStream.IsValid())
	{
		ActiveStream->Cancel();
	}
	if (Player.IsValid())
	{
		Player->Cancel();
	}
	if (const TSharedPtr<FAshlarMonidTools> Pinned = Monid.Pin())
	{
		for (const FDelegateHandle& Handle : MonidHandles)
		{
			Pinned->OnReceipt().Remove(Handle);
		}
	}
}

void FAshlarConversation::Initialize()
{
	if (Config.Mode == EAshlarConversationMode::Gateway && Config.bCloudMode)
	{
		SystemPrompt = AshlarPrompt::CloudConfig(Config.Profile, Tools.Get(), &SystemPromptError);
	}
	else
	{
		SystemPrompt = AshlarPrompt::SystemPrompt(Config.Profile, Tools.Get());
	}
	if (!SystemPromptError.IsEmpty())
	{
		UE_LOG(LogAshlarChat, Error, TEXT("System prompt: %s"), *SystemPromptError);
	}
}

void FAshlarConversation::AttachMonid(const TSharedRef<FAshlarMonidTools>& InMonid)
{
	Monid = InMonid;
	const TWeakPtr<FAshlarConversation> WeakThis = AsShared();
	MonidHandles.Add(InMonid->OnReceipt().AddLambda([WeakThis](int32 TurnIndex, const FAshlarMonidReceipt& Receipt)
	{
		if (const TSharedPtr<FAshlarConversation> This = WeakThis.Pin())
		{
			if (This->Turns.IsValidIndex(TurnIndex))
			{
				This->Turns[TurnIndex].Receipts.Add(Receipt);
			}
			This->OnReceipt.Broadcast(TurnIndex, Receipt);
			This->OnChanged.Broadcast();
		}
	}));
}

FString FAshlarConversation::GetModeLabel() const
{
	switch (Config.Mode)
	{
	case EAshlarConversationMode::Gateway: return TEXT("Gateway \u00B7 ") + Config.Model;
	case EAshlarConversationMode::Compatible: return TEXT("Live \u00B7 ") + Config.Model;
	default: return TEXT("Replay");
	}
}

bool FAshlarConversation::IsBusy() const
{
	return ActiveTurn != INDEX_NONE;
}

int32 FAshlarConversation::GetMonidRunsInFlight() const
{
	const TSharedPtr<FAshlarMonidTools> Pinned = Monid.Pin();
	return Pinned.IsValid() ? Pinned->GetRunsInFlight() : 0;
}

FString FAshlarConversation::LastReplayId() const
{
	for (int32 Index = Turns.Num() - 1; Index >= 0; --Index)
	{
		if (!Turns[Index].bUser && !Turns[Index].ReplayId.IsEmpty())
		{
			return Turns[Index].ReplayId;
		}
	}
	return FString();
}

TArray<FString> FAshlarConversation::GetSuggestions(int32 Max) const
{
	TArray<FString> Out;
	if (Config.Replays.IsValid())
	{
		for (const FAshlarReplayRecord* Record : Config.Replays->Suggestions(Config.ReplayLibraries, LastReplayId(), Max))
		{
			Out.AddUnique(Record->User);
		}
	}
	return Out;
}

TArray<FString> FAshlarConversation::GetFollowUpSuggestions(int32 Max) const
{
	TArray<FString> Out;
	const FString Previous = LastReplayId();
	if (Config.Replays.IsValid() && !Previous.IsEmpty())
	{
		for (const FAshlarReplayRecord* Record : Config.Replays->Suggestions(Config.ReplayLibraries, Previous, 0))
		{
			if (Record->After == Previous && Out.Num() < Max)
			{
				Out.AddUnique(Record->User);
			}
		}
	}
	return Out;
}

int32 FAshlarConversation::AddUserTurn(const FString& Message, const FString& ContextJson, bool bFromAction)
{
	FAshlarTurn& Turn = Turns.AddDefaulted_GetRef();
	Turn.Index = Turns.Num() - 1;
	Turn.bUser = true;
	Turn.Message = Message;
	Turn.ContextJson = ContextJson;
	Turn.bFromAction = bFromAction;
	Turn.Status = EAshlarTurnStatus::Done;
	// prompt.md 6.2: the previous answer's errors travel with the next request.
	for (int32 Index = Turns.Num() - 2; Index >= 0; --Index)
	{
		if (!Turns[Index].bUser)
		{
			if (Turns[Index].ErrorCount > 0)
			{
				Turn.ErrorFeedbackJson = Turns[Index].ErrorsJson;
			}
			break;
		}
	}
	OnTurnAdded.Broadcast(Turn.Index);
	return Turn.Index;
}

int32 FAshlarConversation::AddAssistantTurn()
{
	FAshlarTurn& Turn = Turns.AddDefaulted_GetRef();
	Turn.Index = Turns.Num() - 1;
	Turn.bUser = false;
	Turn.Status = EAshlarTurnStatus::Waiting;
	Turn.Model = Config.Mode == EAshlarConversationMode::Replay ? FString() : Config.Model;
	OnTurnAdded.Broadcast(Turn.Index);
	return Turn.Index;
}

bool FAshlarConversation::Send(const FString& Message)
{
	const FString Text = Message.TrimStartAndEnd();
	if (IsBusy() || Text.IsEmpty())
	{
		return false;
	}
	AddUserTurn(Text, FString(), false);
	StartAnswer(AddAssistantTurn());
	return true;
}

bool FAshlarConversation::SendAction(const FAshlarHostEvent& Event)
{
	if (IsBusy() || Event.Type != TEXT("continue_conversation"))
	{
		return false;
	}
	AddUserTurn(Event.HumanFriendlyMessage, ActionContextJson(Event), true);
	StartAnswer(AddAssistantTurn());
	return true;
}

bool FAshlarConversation::Regenerate()
{
	if (IsBusy() || Turns.Num() == 0 || Turns.Last().bUser)
	{
		return false;
	}
	FAshlarTurn& Turn = Turns.Last();
	Turn.PreviousStored = Turn.Stored(Config.Profile.Id);
	Turn.Program.Reset();
	Turn.Steps.Reset();
	Turn.Receipts.Reset();
	Turn.Chunks.Reset();
	Turn.DeltaTimesMs.Reset();
	Turn.Rounds.Reset();
	Turn.ErrorsJson = TEXT("[]");
	Turn.ErrorCount = 0;
	Turn.FailureMessage.Reset();
	Turn.Status = EAshlarTurnStatus::Waiting;
	++Turn.Attempts;
	OnProgramReset.Broadcast(Turn.Index);
	StartAnswer(Turn.Index);
	return true;
}

void FAshlarConversation::Cancel()
{
	if (!IsBusy())
	{
		return;
	}
	++Generation;
	if (ActiveStream.IsValid())
	{
		ActiveStream->Cancel();
	}
	if (Player.IsValid())
	{
		Player->Cancel();
	}
	FinishTurn(ActiveTurn, EAshlarTurnStatus::Cancelled);
}

void FAshlarConversation::Clear()
{
	Cancel();
	Turns.Reset();
	OnChanged.Broadcast();
}

void FAshlarConversation::ReportErrors(int32 TurnIndex, const FString& ErrorsJson, int32 Count)
{
	if (Turns.IsValidIndex(TurnIndex) && !Turns[TurnIndex].bUser)
	{
		Turns[TurnIndex].ErrorsJson = ErrorsJson.IsEmpty() ? FString(TEXT("[]")) : ErrorsJson;
		Turns[TurnIndex].ErrorCount = Count;
		OnChanged.Broadcast();
	}
}

TArray<FAshlarChatMessage> FAshlarConversation::BuildRequestMessages(int32 AssistantTurn) const
{
	TArray<FAshlarChatMessage> Messages;
	Messages.Add(FAshlarChatMessage::System(SystemPrompt));
	for (int32 Index = 0; Index < AssistantTurn && Index < Turns.Num(); ++Index)
	{
		const FAshlarTurn& Turn = Turns[Index];
		if (Turn.bUser)
		{
			Messages.Add(FAshlarChatMessage::User(Turn.ModelText()));
		}
		else if (!Turn.Program.IsEmpty())
		{
			Messages.Add(FAshlarChatMessage::Assistant(Turn.Program));
		}
	}
	return Messages;
}

double FAshlarConversation::MsSinceStart(int32 TurnIndex) const
{
	return Turns.IsValidIndex(TurnIndex) ? (FPlatformTime::Seconds() - Turns[TurnIndex].StartSeconds) * 1000.0 : 0.0;
}

void FAshlarConversation::StartAnswer(int32 TurnIndex)
{
	ActiveTurn = TurnIndex;
	ActiveRound = 0;
	++Generation;
	FAshlarTurn& Turn = Turns[TurnIndex];
	Turn.StartSeconds = FPlatformTime::Seconds();
	Turn.FirstTokenSeconds = 0.0;
	OnChanged.Broadcast();

	if (Config.Mode == EAshlarConversationMode::Replay)
	{
		const FAshlarTurn* User = Turns.IsValidIndex(TurnIndex - 1) ? &Turns[TurnIndex - 1] : nullptr;
		StartReplay(TurnIndex, User ? User->Message : FString());
		return;
	}
	if (!SystemPromptError.IsEmpty())
	{
		FinishTurn(TurnIndex, EAshlarTurnStatus::Failed, TEXT("The system prompt could not be built: ") + SystemPromptError);
		return;
	}
	RoundMessages = BuildRequestMessages(TurnIndex);
	StartLiveRound(TurnIndex);
}

void FAshlarConversation::StartLiveRound(int32 TurnIndex)
{
	FAshlarChatRequest Request;
	Request.Model = Config.Model;
	Request.Messages = RoundMessages;
	Request.MaxTokens = Config.MaxTokens;
	Request.Temperature = Config.Temperature;
	Request.ExtraBody = Config.ExtraBody;
	if (ActiveRound < Config.MaxToolRounds)
	{
		Request.Tools = Tools->GetModelTools();
	}

	const TWeakPtr<FAshlarConversation> WeakThis = AsShared();
	const uint32 MyGeneration = Generation;
	FAshlarChatCallbacks Callbacks;
	Callbacks.OnDelta.BindLambda([WeakThis, MyGeneration, TurnIndex](const FString& Delta)
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (This.IsValid() && This->Generation == MyGeneration)
		{
			This->AppendDelta(TurnIndex, Delta);
		}
	});
	Callbacks.OnCompleted.BindLambda([WeakThis, MyGeneration, TurnIndex](const FAshlarChatResult& Result)
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (This.IsValid() && This->Generation == MyGeneration)
		{
			This->HandleLiveCompleted(TurnIndex, Result);
		}
	});
	if (Config.StreamOverride)
	{
		Config.StreamOverride(Request, MoveTemp(Callbacks));
		return;
	}
	ActiveStream = FAshlarChatClient(Config.Chat).Stream(Request, MoveTemp(Callbacks));
}

void FAshlarConversation::HandleLiveCompleted(int32 TurnIndex, const FAshlarChatResult& Result)
{
	ActiveStream.Reset();
	FAshlarTurn& Turn = Turns[TurnIndex];
	if (!Result.Model.IsEmpty())
	{
		Turn.Model = Result.Model;
	}
	if (Result.Usage.IsSet())
	{
		FAshlarChatUsage Total = Turn.Usage.Get(FAshlarChatUsage());
		Total.PromptTokens += Result.Usage->PromptTokens;
		Total.CompletionTokens += Result.Usage->CompletionTokens;
		Total.TotalTokens += Result.Usage->TotalTokens;
		Turn.Usage = Total;
	}
	if (!Result.Succeeded())
	{
		FinishTurn(TurnIndex, EAshlarTurnStatus::Failed, Result.ErrorMessage.IsEmpty() ? FString(TEXT("The model stream failed.")) : Result.ErrorMessage);
		return;
	}
	if (Result.ToolCalls.Num() > 0 && ActiveRound < Config.MaxToolRounds)
	{
		if (!Turn.Program.IsEmpty())
		{
			// Prose before a tool call is not the answer.
			Turn.Program.Reset();
			Turn.Chunks.Reset();
			Turn.DeltaTimesMs.Reset();
			OnProgramReset.Broadcast(TurnIndex);
		}
		RunToolCalls(TurnIndex, Result.ToolCalls);
		return;
	}
	if (Result.FinishReason == TEXT("length"))
	{
		UE_LOG(LogAshlarChat, Warning, TEXT("Answer %d hit the token limit (%d)"), TurnIndex, Config.MaxTokens);
	}
	FinishTurn(TurnIndex, EAshlarTurnStatus::Done);
}

void FAshlarConversation::RunToolCalls(int32 TurnIndex, const TArray<FAshlarToolCall>& InCalls)
{
	Turns[TurnIndex].Status = EAshlarTurnStatus::CallingTools;
	OnChanged.Broadcast();

	TArray<FAshlarToolCall> Calls = InCalls;
	for (int32 Index = 0; Index < Calls.Num(); ++Index)
	{
		if (Calls[Index].Id.IsEmpty())
		{
			Calls[Index].Id = FString::Printf(TEXT("call_%d_%d"), ActiveRound, Index);
		}
	}

	struct FPending
	{
		TArray<FAshlarToolOutcome> Outcomes;
		TArray<bool> Done;
		int32 Remaining = 0;
	};
	const TSharedRef<FPending> Pending = MakeShared<FPending>();
	Pending->Outcomes.SetNum(Calls.Num());
	Pending->Done.Init(false, Calls.Num());
	Pending->Remaining = Calls.Num();

	const TWeakPtr<FAshlarConversation> WeakThis = AsShared();
	const uint32 MyGeneration = Generation;
	auto Complete = [WeakThis, MyGeneration, TurnIndex, Calls, Pending]()
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (!This.IsValid() || This->Generation != MyGeneration)
		{
			return;
		}
		FAshlarChatMessage AssistantCalls = FAshlarChatMessage::Assistant(FString());
		AssistantCalls.ToolCalls = Calls;
		This->RoundMessages.Add(AssistantCalls);

		FAshlarReplayToolRound Round;
		Round.AtMs = This->MsSinceStart(TurnIndex);
		for (int32 Index = 0; Index < Calls.Num(); ++Index)
		{
			const FAshlarToolOutcome& Outcome = Pending->Outcomes[Index];
			const FString ResultText = Outcome.ToModelText();
			This->RoundMessages.Add(FAshlarChatMessage::ToolResult(Calls[Index].Id, ResultText));

			FAshlarToolStep Step;
			Step.Name = Calls[Index].Name;
			Step.Arguments = Calls[Index].Arguments;
			Step.Result = ResultText;
			Step.bOk = Outcome.bOk;
			Step.AtMs = Round.AtMs;
			Step.Summary = This->Tools->Summarize(Step.Name, AshlarJson::ParseObject(Step.Arguments), Outcome);
			This->Turns[TurnIndex].Steps.Add(Step);
			This->OnToolStep.Broadcast(TurnIndex, Step);

			Round.Calls.Add(Calls[Index]);
			Round.Results.Add(ResultText);
			Round.Summaries.Add(Step.Summary);
		}
		This->Turns[TurnIndex].Rounds.Add(MoveTemp(Round));
		++This->ActiveRound;
		This->Turns[TurnIndex].Status = EAshlarTurnStatus::Waiting;
		This->OnChanged.Broadcast();
		This->StartLiveRound(TurnIndex);
	};

	for (int32 Index = 0; Index < Calls.Num(); ++Index)
	{
		FAshlarToolCallContext Context;
		Context.Caller = EAshlarToolCaller::Model;
		Context.TurnIndex = TurnIndex;
		TSharedPtr<FJsonObject> Args = AshlarJson::ParseObject(Calls[Index].Arguments.IsEmpty() ? FString(TEXT("{}")) : Calls[Index].Arguments);
		if (!Args.IsValid())
		{
			Pending->Outcomes[Index] = FAshlarToolOutcome::Fail(TEXT("The arguments are not a JSON object."));
			Pending->Done[Index] = true;
			if (--Pending->Remaining == 0)
			{
				Complete();
			}
			continue;
		}
		Tools->Call(Calls[Index].Name, Args, Context, [Pending, Index, Complete](FAshlarToolOutcome Outcome)
		{
			if (Pending->Done[Index])
			{
				return;
			}
			Pending->Outcomes[Index] = MoveTemp(Outcome);
			Pending->Done[Index] = true;
			if (--Pending->Remaining == 0)
			{
				Complete();
			}
		});
	}
}

void FAshlarConversation::StartReplay(int32 TurnIndex, const FString& UserText)
{
	const FAshlarReplayRecord* Record = Config.Replays.IsValid()
		? Config.Replays->Match(UserText, LastReplayId(), Config.ReplayLibraries)
		: nullptr;
	if (!Record)
	{
		FinishTurn(TurnIndex, EAshlarTurnStatus::Failed, FString::Printf(
			TEXT("No recorded answer for \u201C%s\u201D. In Replay mode, pick one of the suggestions; set a model key for live answers."), *UserText));
		return;
	}

	FAshlarTurn& Turn = Turns[TurnIndex];
	Turn.ReplayId = Record->Id;
	Turn.Model = Record->Model;

	Player = MakeShared<FAshlarReplayPlayer>();
	const TWeakPtr<FAshlarConversation> WeakThis = AsShared();
	const uint32 MyGeneration = Generation;
	Player->OnToolRound.BindLambda([WeakThis, MyGeneration, TurnIndex](const FAshlarReplayToolRound& Round)
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (!This.IsValid() || This->Generation != MyGeneration)
		{
			return;
		}
		This->Turns[TurnIndex].Status = EAshlarTurnStatus::CallingTools;
		for (int32 Index = 0; Index < Round.Calls.Num(); ++Index)
		{
			FAshlarToolStep Step;
			Step.Name = Round.Calls[Index].Name;
			Step.Arguments = Round.Calls[Index].Arguments;
			Step.Result = Round.Results.IsValidIndex(Index) ? Round.Results[Index] : FString();
			Step.bOk = !Step.Result.StartsWith(TEXT("{\"error\""));
			Step.AtMs = Round.AtMs;
			Step.Summary = Round.Summaries.IsValidIndex(Index) ? Round.Summaries[Index] : Step.Name;
			This->Tools->ObserveResult(Step.Name, Step.Result);
			This->Turns[TurnIndex].Steps.Add(Step);
			This->OnToolStep.Broadcast(TurnIndex, Step);
		}
		This->Turns[TurnIndex].Rounds.Add(Round);
		This->OnChanged.Broadcast();
	});
	Player->OnDelta.BindLambda([WeakThis, MyGeneration, TurnIndex](const FString& Chunk)
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (This.IsValid() && This->Generation == MyGeneration)
		{
			This->AppendDelta(TurnIndex, Chunk);
		}
	});
	Player->OnFinished.BindLambda([WeakThis, MyGeneration, TurnIndex]()
	{
		const TSharedPtr<FAshlarConversation> This = WeakThis.Pin();
		if (This.IsValid() && This->Generation == MyGeneration)
		{
			This->FinishTurn(TurnIndex, EAshlarTurnStatus::Done);
		}
	});
	Player->Start(*Record, Config.ReplaySpeed, Config.bManualReplayClock);
}

void FAshlarConversation::AdvanceReplay(double Seconds)
{
	if (Player.IsValid())
	{
		Player->Advance(Seconds);
	}
}

void FAshlarConversation::AppendDelta(int32 TurnIndex, const FString& Delta)
{
	FAshlarTurn& Turn = Turns[TurnIndex];
	if (Turn.Status != EAshlarTurnStatus::Streaming)
	{
		Turn.Status = EAshlarTurnStatus::Streaming;
		if (Turn.FirstTokenSeconds <= 0.0)
		{
			Turn.FirstTokenSeconds = FPlatformTime::Seconds();
		}
		OnChanged.Broadcast();
	}
	Turn.Program += Delta;
	Turn.Chunks.Add(Delta);
	Turn.DeltaTimesMs.Add(MsSinceStart(TurnIndex));
	OnAssistantDelta.Broadcast(TurnIndex, Delta);
}

void FAshlarConversation::FinishTurn(int32 TurnIndex, EAshlarTurnStatus Status, const FString& Failure)
{
	if (!Turns.IsValidIndex(TurnIndex))
	{
		return;
	}
	FAshlarTurn& Turn = Turns[TurnIndex];
	Turn.Status = Status;
	Turn.FailureMessage = Failure;
	Turn.EndSeconds = FPlatformTime::Seconds();
	if (ActiveTurn == TurnIndex)
	{
		ActiveTurn = INDEX_NONE;
		ActiveStream.Reset();
		if (Player.IsValid())
		{
			Player->Cancel();
		}
	}
	if (!Failure.IsEmpty())
	{
		UE_LOG(LogAshlarChat, Warning, TEXT("Turn %d: %s"), TurnIndex, *Failure);
	}
	OnTurnFinished.Broadcast(TurnIndex);
	OnChanged.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Export

FString FAshlarConversation::ExportTranscriptJson() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("format"), TEXT("ashlar-transcript"));
	Root->SetNumberField(TEXT("version"), 1);
	Root->SetStringField(TEXT("mode"), GetModeLabel());
	Root->SetStringField(TEXT("library"), Config.Profile.Id);
	Root->SetStringField(TEXT("systemPromptHash"), AshlarPrompt::Hash(SystemPrompt));
	Root->SetStringField(TEXT("exportedAt"), FDateTime::UtcNow().ToIso8601());
	if (const TSharedPtr<FAshlarMonidTools> Pinned = Monid.Pin())
	{
		const TSharedRef<FJsonObject> Budget = MakeShared<FJsonObject>();
		Budget->SetNumberField(TEXT("budgetUsd"), Pinned->GetBudgetUsd());
		Budget->SetNumberField(TEXT("spentUsd"), Pinned->GetSpentUsd());
		Budget->SetNumberField(TEXT("remainingUsd"), Pinned->GetRemainingUsd());
		Budget->SetStringField(TEXT("tenant"), Pinned->GetConfig().Tenant);
		Budget->SetBoolField(TEXT("replay"), Pinned->IsReplay());
		Root->SetObjectField(TEXT("monid"), Budget);
	}

	static const TCHAR* StatusNames[] = { TEXT("waiting"), TEXT("calling-tools"), TEXT("streaming"), TEXT("done"), TEXT("cancelled"), TEXT("failed") };
	TArray<TSharedPtr<FJsonValue>> TurnValues;
	for (const FAshlarTurn& Turn : Turns)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("role"), Turn.bUser ? TEXT("user") : TEXT("assistant"));
		Json->SetStringField(TEXT("stored"), Turn.Stored(Config.Profile.Id));
		Json->SetStringField(TEXT("modelText"), Turn.ModelText());
		if (Turn.bUser)
		{
			Json->SetBoolField(TEXT("fromAction"), Turn.bFromAction);
		}
		else
		{
			Json->SetStringField(TEXT("status"), StatusNames[static_cast<int32>(Turn.Status)]);
			Json->SetStringField(TEXT("model"), Turn.Model);
			if (!Turn.ReplayId.IsEmpty()) Json->SetStringField(TEXT("replay"), Turn.ReplayId);
			if (!Turn.FailureMessage.IsEmpty()) Json->SetStringField(TEXT("failure"), Turn.FailureMessage);
			Json->SetNumberField(TEXT("attempts"), Turn.Attempts);
			Json->SetField(TEXT("errors"), AshlarJson::ParseValue(Turn.ErrorsJson));
			TArray<TSharedPtr<FJsonValue>> Steps;
			for (const FAshlarToolStep& Step : Turn.Steps)
			{
				const TSharedRef<FJsonObject> StepJson = MakeShared<FJsonObject>();
				StepJson->SetStringField(TEXT("tool"), Step.Name);
				StepJson->SetStringField(TEXT("arguments"), Step.Arguments);
				StepJson->SetStringField(TEXT("summary"), Step.Summary);
				StepJson->SetBoolField(TEXT("ok"), Step.bOk);
				Steps.Add(MakeShared<FJsonValueObject>(StepJson));
			}
			Json->SetArrayField(TEXT("toolSteps"), Steps);
			TArray<TSharedPtr<FJsonValue>> Receipts;
			for (const FAshlarMonidReceipt& Receipt : Turn.Receipts)
			{
				Receipts.Add(MakeShared<FJsonValueObject>(FAshlarMonidTools::ReceiptJson(Receipt)));
			}
			Json->SetArrayField(TEXT("receipts"), Receipts);
			if (Turn.FirstTokenSeconds > 0.0)
			{
				Json->SetNumberField(TEXT("ttftMs"), FMath::RoundToDouble((Turn.FirstTokenSeconds - Turn.StartSeconds) * 1000.0));
			}
			if (Turn.EndSeconds > 0.0)
			{
				Json->SetNumberField(TEXT("totalMs"), FMath::RoundToDouble((Turn.EndSeconds - Turn.StartSeconds) * 1000.0));
			}
			if (Turn.Usage.IsSet())
			{
				const TSharedRef<FJsonObject> Usage = MakeShared<FJsonObject>();
				Usage->SetNumberField(TEXT("prompt_tokens"), Turn.Usage->PromptTokens);
				Usage->SetNumberField(TEXT("completion_tokens"), Turn.Usage->CompletionTokens);
				Json->SetObjectField(TEXT("usage"), Usage);
			}
		}
		TurnValues.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("turns"), TurnValues);
	return AshlarJson::WritePretty(Root);
}

TSharedRef<FJsonObject> FAshlarConversation::ExportReplay(int32 AssistantTurn) const
{
	FAshlarReplayRecord Record;
	if (const FAshlarTurn* Turn = GetTurn(AssistantTurn); Turn && !Turn->bUser)
	{
		const FAshlarTurn* User = GetTurn(AssistantTurn - 1);
		Record.User = User ? User->Message : FString();
		Record.Library = Config.ReplayLibraries.Num() > 0 ? Config.ReplayLibraries[0] : Config.Profile.Id;
		Record.Model = Turn->Model;
		Record.Chunks = Turn->Chunks;
		Record.DeltaTimesMs = Turn->DeltaTimesMs;
		Record.ToolRounds = Turn->Rounds;
		Record.TtftMs = Turn->FirstTokenSeconds > 0.0 ? (Turn->FirstTokenSeconds - Turn->StartSeconds) * 1000.0 : 0.0;
		Record.TotalMs = Turn->EndSeconds > 0.0 ? (Turn->EndSeconds - Turn->StartSeconds) * 1000.0 : 0.0;
		Record.Extra = MakeShared<FJsonObject>();
		Record.Extra->SetStringField(TEXT("systemPromptHash"), AshlarPrompt::Hash(SystemPrompt));
		Record.Extra->SetStringField(TEXT("capturedAt"), FDateTime::UtcNow().ToIso8601());
		Record.Extra->SetStringField(TEXT("provider"), GetModeLabel());
		if (Turn->Usage.IsSet())
		{
			const TSharedRef<FJsonObject> Usage = MakeShared<FJsonObject>();
			Usage->SetNumberField(TEXT("prompt_tokens"), Turn->Usage->PromptTokens);
			Usage->SetNumberField(TEXT("completion_tokens"), Turn->Usage->CompletionTokens);
			Record.Extra->SetObjectField(TEXT("usage"), Usage);
		}
		if (const TSharedPtr<FAshlarMonidTools> Pinned = Monid.Pin())
		{
			Record.Monid = Pinned->GetRecordedExchanges();
			if (Record.Monid.Num() > 0)
			{
				Record.MonidSource = TEXT("live");
			}
		}
		if (const FAshlarTurn* Previous = GetTurn(AssistantTurn - 2); Previous && !Previous->ReplayId.IsEmpty())
		{
			Record.After = Previous->ReplayId;
		}
	}
	return Record.ToJson();
}
