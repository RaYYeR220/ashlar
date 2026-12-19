// Streaming HTTP client for Server-Sent Events.
//
// The response body is received through IHttpRequest's stream delegate on the HTTP thread,
// parsed there, and handed to the game thread through a FIFO queue, so callbacks always run
// on the game thread and in arrival order. The terminal callback is queued behind the last
// event and fires exactly once, whatever ends the stream (done, error, timeout or Cancel()).
#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "Interfaces/IHttpRequest.h"
#include "Net/AshlarSseParser.h"

enum class EAshlarStreamOutcome : uint8
{
	/** The server closed the stream normally (or sent the [DONE] sentinel). */
	Completed,
	Cancelled,
	/** The server answered with a non-2xx status; ErrorMessage holds its explanation. */
	HttpError,
	/** DNS, TLS, connection reset, or the request could not be started. */
	ConnectionError,
	/** No byte for longer than the activity timeout, or the total timeout elapsed. */
	TimedOut,
	/** The stream itself reported an error (an "error" event or payload). */
	StreamError,
};

ASHLARRUNTIME_API const TCHAR* LexToString(EAshlarStreamOutcome Outcome);

struct FAshlarSseRequest
{
	FString Url;
	FString Verb = TEXT("POST");
	TMap<FString, FString> Headers;
	FString Body;

	/** Abandon the request when nothing arrives for this long. 0 disables it. */
	float ActivityTimeoutSeconds = 60.f;
	/** Hard limit for the whole request. 0 disables it. */
	float TotalTimeoutSeconds = 0.f;
};

struct FAshlarSseResult
{
	EAshlarStreamOutcome Outcome = EAshlarStreamOutcome::Completed;
	int32 HttpStatus = 0;
	FString ErrorMessage;
	/** The OpenAI-style "data: [DONE]" sentinel was received. */
	bool bReceivedDone = false;
	int32 EventCount = 0;
	int64 BytesReceived = 0;
	double ElapsedSeconds = 0.0;

	bool Succeeded() const { return Outcome == EAshlarStreamOutcome::Completed; }
};

DECLARE_DELEGATE_OneParam(FOnAshlarSseEvent, const FAshlarSseEvent& /*Event*/);
DECLARE_DELEGATE_OneParam(FOnAshlarSseFinished, const FAshlarSseResult& /*Result*/);

class ASHLARRUNTIME_API FAshlarSseClient : public TSharedFromThis<FAshlarSseClient, ESPMode::ThreadSafe>
{
public:
	static TSharedRef<FAshlarSseClient, ESPMode::ThreadSafe> Create();

	FAshlarSseClient();
	virtual ~FAshlarSseClient();

	/**
	 * Starts the request. Returns false (and calls nothing) when a stream is already running
	 * or the URL is empty. Must be called on the game thread.
	 */
	bool Start(const FAshlarSseRequest& Request, FOnAshlarSseEvent OnEvent, FOnAshlarSseFinished OnFinished);

	/** Stops delivery immediately; OnFinished fires once with Outcome = Cancelled. Game thread. */
	void Cancel();

	bool IsRunning() const { return bRunning; }

	/** True for the OpenAI terminator "data: [DONE]". */
	static bool IsDoneSentinel(const FAshlarSseEvent& Event);

	/**
	 * Human readable message from an error body or error event: OpenAI's {"error":{"message"}},
	 * {"message"}, {"detail"} or {"error":"..."}; otherwise the trimmed raw text (capped).
	 */
	static FString ExtractErrorMessage(const FString& Body);

protected:
	// Transport entry points. The HTTP binding below calls these; tests drive them directly.

	/** Any thread. Parses the chunk and queues the events it completes. */
	void ReceiveBytes(TConstArrayView<uint8> Bytes);

	/** Game thread, after the last ReceiveBytes. Queues the terminal result behind the events. */
	void ReceiveCompletion(int32 HttpStatus, EHttpRequestStatus::Type Status, EHttpFailureReason Failure);

	/** Game thread. Delivers everything queued so far, in order. */
	void DrainQueue();

	/** Arms a stream without opening a connection (used by Start and by tests). */
	void BeginStream(FOnAshlarSseEvent OnEvent, FOnAshlarSseFinished OnFinished);

private:
	struct FQueuedItem
	{
		TOptional<FAshlarSseEvent> Event;
		TOptional<FAshlarSseResult> Result;
	};

	void ScheduleDrain();
	void Finish(FAshlarSseResult Result);

	FCriticalSection ParserLock;
	FAshlarSseParser Parser;
	/** First bytes of the body, kept to explain non-2xx answers (those bodies are JSON, not SSE). */
	TArray<uint8> RawPrefix;
	int32 HttpStatusSeen = 0;

	TQueue<FQueuedItem, EQueueMode::Mpsc> Queue;
	std::atomic<bool> bDrainScheduled { false };
	std::atomic<bool> bCancelled { false };
	bool bRunning = false;
	bool bFinished = false;
	bool bSawDone = false;
	int32 EventCount = 0;
	double StartTime = 0.0;

	FHttpRequestPtr HttpRequest;
	FOnAshlarSseEvent OnEventDelegate;
	FOnAshlarSseFinished OnFinishedDelegate;
};
