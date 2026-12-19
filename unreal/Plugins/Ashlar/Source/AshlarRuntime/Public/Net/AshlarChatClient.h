// OpenAI-compatible streaming chat completions (the OpenUI Gateway, or any compatible server).
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Net/AshlarSseClient.h"

struct FAshlarToolCall
{
	/** Position in the assistant message; deltas for one call share it. */
	int32 Index = 0;
	FString Id;
	FString Name;
	/** JSON text, accumulated from argument fragments. */
	FString Arguments;
};

struct FAshlarChatMessage
{
	/** "system", "user", "assistant" or "tool". */
	FString Role;
	FString Content;
	/** For role "tool": the call this message answers. */
	FString ToolCallId;
	/** For role "assistant": calls it requested. */
	TArray<FAshlarToolCall> ToolCalls;

	static FAshlarChatMessage System(FString Text) { return { TEXT("system"), MoveTemp(Text) }; }
	static FAshlarChatMessage User(FString Text) { return { TEXT("user"), MoveTemp(Text) }; }
	static FAshlarChatMessage Assistant(FString Text) { return { TEXT("assistant"), MoveTemp(Text) }; }
	static FAshlarChatMessage ToolResult(FString CallId, FString Json)
	{
		FAshlarChatMessage Message { TEXT("tool"), MoveTemp(Json) };
		Message.ToolCallId = MoveTemp(CallId);
		return Message;
	}
};

struct FAshlarToolDefinition
{
	FString Name;
	FString Description;
	/** JSON Schema for the arguments object. */
	TSharedPtr<FJsonObject> Parameters;
};

struct FAshlarChatUsage
{
	int32 PromptTokens = 0;
	int32 CompletionTokens = 0;
	int32 TotalTokens = 0;
};

struct FAshlarChatRequest
{
	/** Empty: the model from UAshlarSettings. */
	FString Model;
	TArray<FAshlarChatMessage> Messages;
	TArray<FAshlarToolDefinition> Tools;
	TOptional<float> Temperature;
	TOptional<int32> MaxTokens;
	/** Ask for a final usage chunk (stream_options.include_usage). */
	bool bIncludeUsage = true;
	/** Server-specific fields merged into the request body (e.g. Venice's venice_parameters). */
	TSharedPtr<FJsonObject> ExtraBody;
};

struct FAshlarChatResult
{
	FString Id;
	FString Model;
	FString Content;
	TArray<FAshlarToolCall> ToolCalls;
	/** "stop", "length", "tool_calls", "content_filter", or empty when the stream was cut. */
	FString FinishReason;
	TOptional<FAshlarChatUsage> Usage;

	EAshlarStreamOutcome Outcome = EAshlarStreamOutcome::Completed;
	int32 HttpStatus = 0;
	FString ErrorMessage;
	double ElapsedSeconds = 0.0;
	/** Seconds from the request until the first content delta. */
	double TimeToFirstTokenSeconds = 0.0;

	bool Succeeded() const { return Outcome == EAshlarStreamOutcome::Completed; }
};

/**
 * Folds chat.completion.chunk payloads into a result. Pure and synchronous: the streaming
 * client feeds it, and tests feed it recorded payloads.
 */
class ASHLARRUNTIME_API FAshlarChatStreamAccumulator
{
public:
	/**
	 * Applies one SSE data payload. Returns false when it is not a chunk (malformed JSON) or
	 * carries an error, in which case GetError() explains. OutContentDelta receives new text.
	 */
	bool ApplyChunk(const FString& Json, FString& OutContentDelta);

	const FAshlarChatResult& GetResult() const { return Result; }
	FAshlarChatResult& GetMutableResult() { return Result; }
	const FString& GetError() const { return Error; }

private:
	FAshlarChatResult Result;
	FString Error;
};

DECLARE_DELEGATE_OneParam(FOnAshlarChatDelta, const FString& /*ContentDelta*/);
DECLARE_DELEGATE_OneParam(FOnAshlarChatToolCallDelta, const FAshlarToolCall& /*CallSoFar*/);
DECLARE_DELEGATE_OneParam(FOnAshlarChatCompleted, const FAshlarChatResult& /*Result*/);

struct FAshlarChatCallbacks
{
	/** Each content fragment as it arrives (game thread, in order). */
	FOnAshlarChatDelta OnDelta;
	/** A tool call grew (name known, arguments partially accumulated). */
	FOnAshlarChatToolCallDelta OnToolCallDelta;
	/** Fires exactly once, including on error and cancel. */
	FOnAshlarChatCompleted OnCompleted;
};

/** One in-flight streamed completion. Keep the handle to cancel it. */
class ASHLARRUNTIME_API FAshlarChatStream : public TSharedFromThis<FAshlarChatStream, ESPMode::ThreadSafe>
{
public:
	void Cancel();
	bool IsRunning() const;
	const FAshlarChatResult& GetResultSoFar() const { return Accumulator.GetResult(); }

private:
	friend class FAshlarChatClient;

	void HandleEvent(const FAshlarSseEvent& Event);
	void HandleFinished(const FAshlarSseResult& SseResult);

	TSharedPtr<FAshlarSseClient, ESPMode::ThreadSafe> Sse;
	FAshlarChatStreamAccumulator Accumulator;
	FAshlarChatCallbacks Callbacks;
	double StartTime = 0.0;
	bool bStreamError = false;
};

class ASHLARRUNTIME_API FAshlarChatClient
{
public:
	struct FConfig
	{
		/** e.g. https://api.thesys.dev/v1 (".../chat/completions" is appended). */
		FString BaseUrl;
		FString ApiKey;
		FString DefaultModel;
		float ActivityTimeoutSeconds = 60.f;
		float TotalTimeoutSeconds = 300.f;
		TMap<FString, FString> ExtraHeaders;
	};

	explicit FAshlarChatClient(FConfig InConfig);

	/** Endpoint, model and key from Project Settings > Plugins > Ashlar (key read from its env var). */
	static FAshlarChatClient FromSettings();

	/** Starts a streamed completion. The returned handle is already running. */
	TSharedRef<FAshlarChatStream, ESPMode::ThreadSafe> Stream(const FAshlarChatRequest& Request, FAshlarChatCallbacks Callbacks) const;

	/** Request JSON as sent on the wire (stream: true). */
	FString BuildRequestBody(const FAshlarChatRequest& Request) const;
	FString GetCompletionsUrl() const;

	const FConfig& GetConfig() const { return Config; }

private:
	FConfig Config;
};
