// A conversation with a model whose answers are OpenUI Lang programs.
//
//   Send("Top posts on r/unrealengine")      user turn -> assistant turn
//     live:   system prompt (generateSystemPrompt from the library, its official options and the
//             tools; or the Gateway's ]]>openui:config in cloud mode) + history -> up to N tool
//             rounds (the model calls monid_discover, editor_list_actors, ...) -> the answer streams
//     replay: the closest recorded turn plays on its recorded clock (tool rounds included)
//   OnAssistantDelta -> the host appends each chunk to that turn's SAshlarSurface
//   ReportErrors(turn, errors)       the surface's error list, sent with the next request (prompt.md 6.2)
//   SendAction(continue_conversation) becomes the next user turn exactly as prompt.md 6.3 says:
//             "<message>\ncontext and form values = [\"User clicked: <message>\", formState, context]"
//
// Messages are stored with the ]]>openui: protocol (prompt.md 7): user turns as content +
// context, answers as content?library=... + end; the model only ever sees the text without markers.
#pragma once

#include "CoreMinimal.h"
#include "AshlarLibraryProfile.h"
#include "AshlarReplay.h"
#include "AshlarToolSet.h"
#include "AshlarTypes.h"
#include "Net/AshlarChatClient.h"
#include "Net/AshlarMonidClient.h"

class FAshlarMonidTools;

enum class EAshlarConversationMode : uint8
{
	/** Recorded streams: no key, no network. */
	Replay,
	/** The OpenUI Gateway. */
	Gateway,
	/** Any OpenAI-compatible endpoint. */
	Compatible,
};

enum class EAshlarTurnStatus : uint8
{
	Waiting,
	CallingTools,
	Streaming,
	Done,
	Cancelled,
	Failed,
};

/** One tool call the model made before writing its answer. */
struct FAshlarToolStep
{
	FString Name;
	FString Arguments;
	FString Result;
	FString Summary;
	bool bOk = true;
	double AtMs = 0.0;
};

struct ASHLARCHAT_API FAshlarTurn
{
	int32 Index = 0;
	bool bUser = false;

	// User turns ---------------------------------------------------------------------------
	/** What the user typed, or the action's message. */
	FString Message;
	/** prompt.md 6.3 context array as JSON (action turns only). */
	FString ContextJson;
	bool bFromAction = false;
	/** The previous answer's error list, sent with this turn (prompt.md 6.2). */
	FString ErrorFeedbackJson;

	// Assistant turns ----------------------------------------------------------------------
	/** The program as it streams (the latest attempt). */
	FString Program;
	EAshlarTurnStatus Status = EAshlarTurnStatus::Waiting;
	FString Model;
	FString ReplayId;
	FString FailureMessage;
	TArray<FAshlarToolStep> Steps;
	TArray<FAshlarMonidReceipt> Receipts;
	/** The rendered answer's error list (language.md 8.3 objects). */
	FString ErrorsJson = TEXT("[]");
	int32 ErrorCount = 0;
	int32 Attempts = 1;
	double StartSeconds = 0.0;
	double FirstTokenSeconds = 0.0;
	double EndSeconds = 0.0;
	TOptional<FAshlarChatUsage> Usage;

	/** Earlier attempts of this answer, already in the stored form (regenerate keeps them). */
	FString PreviousStored;
	/** The recording of the latest attempt: chunks with times from the start of the turn. */
	TArray<FString> Chunks;
	TArray<double> DeltaTimesMs;
	TArray<FAshlarReplayToolRound> Rounds;

	/** The turn in the stored-message protocol. */
	FString Stored(const FString& LibraryId) const;
	/** The text the model receives for this turn. */
	FString ModelText() const;
	bool IsFinished() const { return Status == EAshlarTurnStatus::Done || Status == EAshlarTurnStatus::Cancelled || Status == EAshlarTurnStatus::Failed; }
};

struct ASHLARCHAT_API FAshlarConversationConfig
{
	EAshlarConversationMode Mode = EAshlarConversationMode::Replay;
	FAshlarLibraryProfile Profile;

	// Live ----------------------------------------------------------------------------------
	FAshlarChatClient::FConfig Chat;
	FString Model;
	int32 MaxTokens = 1500;
	float Temperature = 0.4f;
	int32 MaxToolRounds = 3;
	TSharedPtr<FJsonObject> ExtraBody;
	/** Gateway cloud mode: the ]]>openui:config system message instead of a written prompt. */
	bool bCloudMode = false;
	/**
	 * Tests: answers chat requests instead of the network (call the callbacks like a stream
	 * would: deltas, then OnCompleted once). Empty: FAshlarChatClient.
	 */
	TFunction<void(const FAshlarChatRequest&, FAshlarChatCallbacks)> StreamOverride;

	// Replay --------------------------------------------------------------------------------
	TSharedPtr<FAshlarReplayLibrary> Replays;
	/** Replay `library` values this conversation answers from. */
	TArray<FString> ReplayLibraries;
	float ReplaySpeed = 1.f;
	/** Tests: drive replays with AdvanceReplay() instead of the ticker. */
	bool bManualReplayClock = false;

	/** Why the mode is what it is ("no key: replay"), for the UI. */
	FString ModeNote;

	/** Provider, endpoint, model, limits and replay settings from Project Settings > Ashlar. */
	static FAshlarConversationConfig FromSettings(FAshlarLibraryProfile Profile, TArray<FString> ReplayLibraries, TSharedPtr<FAshlarReplayLibrary> Replays);
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnAshlarTurn, int32 /*TurnIndex*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAshlarTurnDelta, int32 /*TurnIndex*/, const FString& /*Chunk*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAshlarTurnStep, int32 /*TurnIndex*/, const FAshlarToolStep& /*Step*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAshlarTurnReceipt, int32 /*TurnIndex*/, const FAshlarMonidReceipt& /*Receipt*/);

class ASHLARCHAT_API FAshlarConversation : public TSharedFromThis<FAshlarConversation>
{
public:
	static TSharedRef<FAshlarConversation> Create(FAshlarConversationConfig Config, TSharedPtr<FAshlarToolHub> Tools = nullptr);
	~FAshlarConversation();

	// Turns ----------------------------------------------------------------------------------

	/** Starts a turn from typed text. False while an answer is still being written. */
	bool Send(const FString& Message);
	/** A continue_conversation event from a rendered answer becomes the next user turn. */
	bool SendAction(const FAshlarHostEvent& Event);
	/** Writes the last answer again (its earlier attempt stays in the stored message). */
	bool Regenerate();
	/** Stops the answer being written; what streamed so far stays. */
	void Cancel();
	void Clear();

	/** The rendered answer's errors (empty list on recovery); the next user turn carries them. */
	void ReportErrors(int32 TurnIndex, const FString& ErrorsJson, int32 Count);
	/** Receipts from a Monid tool set are attributed to turns and re-broadcast. */
	void AttachMonid(const TSharedRef<FAshlarMonidTools>& Monid);

	// State ----------------------------------------------------------------------------------

	bool IsBusy() const;
	/** Monid runs of this conversation's programs still in flight (0 without Monid). */
	int32 GetMonidRunsInFlight() const;
	const TArray<FAshlarTurn>& GetTurns() const { return Turns; }
	const FAshlarTurn* GetTurn(int32 Index) const { return Turns.IsValidIndex(Index) ? &Turns[Index] : nullptr; }
	const FAshlarConversationConfig& GetConfig() const { return Config; }
	EAshlarConversationMode GetMode() const { return Config.Mode; }
	bool IsReplay() const { return Config.Mode == EAshlarConversationMode::Replay; }
	/** "Replay", "Live · claude-haiku-5-5", "Gateway · ...". */
	FString GetModeLabel() const;
	TSharedPtr<FAshlarToolHub> GetTools() const { return Tools; }
	/** The system message sent with every request (the prompt, or the cloud config). */
	const FString& GetSystemPrompt() const { return SystemPrompt; }

	/** The request for the assistant turn at `AssistantTurn`: system message, then history without markers. */
	TArray<FAshlarChatMessage> BuildRequestMessages(int32 AssistantTurn) const;
	/** Prompts that have a recorded answer (follow-ups of the last answer first). */
	TArray<FString> GetSuggestions(int32 Max) const;
	/** Recorded follow-ups of the answer on screen only. */
	TArray<FString> GetFollowUpSuggestions(int32 Max) const;

	/** The whole conversation as JSON: stored messages, model texts, steps, receipts, errors, timing. */
	FString ExportTranscriptJson() const;
	/** An assistant turn in the replay file format. */
	TSharedRef<FJsonObject> ExportReplay(int32 AssistantTurn) const;

	/** Tests: moves the replay clock (with bManualReplayClock). */
	void AdvanceReplay(double Seconds);

	// Events ---------------------------------------------------------------------------------

	FOnAshlarTurn OnTurnAdded;
	FOnAshlarTurnDelta OnAssistantDelta;
	/** The answer's text was dropped (the model called tools after writing prose); start the surface over. */
	FOnAshlarTurn OnProgramReset;
	FOnAshlarTurnStep OnToolStep;
	FOnAshlarTurn OnTurnFinished;
	FOnAshlarTurnReceipt OnReceipt;
	/** Anything changed (status, steps, budget). */
	FSimpleMulticastDelegate OnChanged;

	// The protocol, as pure functions ---------------------------------------------------------

	/** `]]>openui:content\n<message>` (+ `\n]]>openui:context\n<json>` when there is context). */
	static FString StoreUserMessage(const FString& Message, const FString& ContextJson);
	/** `]]>openui:content?library=<id>\n<program>` (+ `\n]]>openui:end` when the stream finished). */
	static FString StoreAssistantMessage(const FString& Program, const FString& LibraryId, bool bEnded);
	/** prompt.md 6.3: the message, then `context and form values = <context JSON>`; then the error feedback. */
	static FString UserModelText(const FString& Message, const FString& ContextJson, const FString& ErrorFeedbackJson);
	/** `["User clicked: <message>", <formState>, <context>?]` from a host event. */
	static FString ActionContextJson(const FAshlarHostEvent& Event);
	/** The program a stored answer shows (the last content section). */
	static FString ProgramOf(const FString& Stored);

private:
	explicit FAshlarConversation(FAshlarConversationConfig InConfig, TSharedPtr<FAshlarToolHub> InTools);
	void Initialize();

	int32 AddUserTurn(const FString& Message, const FString& ContextJson, bool bFromAction);
	int32 AddAssistantTurn();
	void StartAnswer(int32 TurnIndex);
	void StartLiveRound(int32 TurnIndex);
	void HandleLiveCompleted(int32 TurnIndex, const FAshlarChatResult& Result);
	void RunToolCalls(int32 TurnIndex, const TArray<FAshlarToolCall>& Calls);
	void StartReplay(int32 TurnIndex, const FString& UserText);
	void AppendDelta(int32 TurnIndex, const FString& Delta);
	void FinishTurn(int32 TurnIndex, EAshlarTurnStatus Status, const FString& Failure = FString());
	FString LastReplayId() const;
	double MsSinceStart(int32 TurnIndex) const;

	FAshlarConversationConfig Config;
	TSharedPtr<FAshlarToolHub> Tools;
	TArray<FAshlarTurn> Turns;
	FString SystemPrompt;
	FString SystemPromptError;

	int32 ActiveTurn = INDEX_NONE;
	int32 ActiveRound = 0;
	uint32 Generation = 0;
	TArray<FAshlarChatMessage> RoundMessages;
	TSharedPtr<FAshlarChatStream, ESPMode::ThreadSafe> ActiveStream;
	TSharedPtr<FAshlarReplayPlayer> Player;
	TArray<FDelegateHandle> MonidHandles;
	TWeakPtr<FAshlarMonidTools> Monid;
};
