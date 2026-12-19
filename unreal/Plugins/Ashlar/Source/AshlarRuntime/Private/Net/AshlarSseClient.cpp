#include "Net/AshlarSseClient.h"

#include "Async/Async.h"
#include "AshlarRuntimeModule.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformTime.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace AshlarSseClient
{
	static constexpr int32 MaxRawPrefixBytes = 16 * 1024;
	static constexpr int32 MaxErrorMessageChars = 400;
}

const TCHAR* LexToString(EAshlarStreamOutcome Outcome)
{
	switch (Outcome)
	{
	case EAshlarStreamOutcome::Completed: return TEXT("Completed");
	case EAshlarStreamOutcome::Cancelled: return TEXT("Cancelled");
	case EAshlarStreamOutcome::HttpError: return TEXT("HttpError");
	case EAshlarStreamOutcome::ConnectionError: return TEXT("ConnectionError");
	case EAshlarStreamOutcome::TimedOut: return TEXT("TimedOut");
	case EAshlarStreamOutcome::StreamError: return TEXT("StreamError");
	default: return TEXT("Unknown");
	}
}

TSharedRef<FAshlarSseClient, ESPMode::ThreadSafe> FAshlarSseClient::Create()
{
	return MakeShared<FAshlarSseClient, ESPMode::ThreadSafe>();
}

FAshlarSseClient::FAshlarSseClient() = default;

FAshlarSseClient::~FAshlarSseClient()
{
	if (HttpRequest.IsValid())
	{
		HttpRequest->OnProcessRequestComplete().Unbind();
		HttpRequest->CancelRequest();
	}
}

bool FAshlarSseClient::IsDoneSentinel(const FAshlarSseEvent& Event)
{
	return Event.Data.TrimStartAndEnd() == TEXT("[DONE]");
}

FString FAshlarSseClient::ExtractErrorMessage(const FString& Body)
{
	const FString Trimmed = Body.TrimStartAndEnd();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
	if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
	{
		FString Message;
		const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
		if (Root->TryGetObjectField(TEXT("error"), ErrorObject) && (*ErrorObject)->TryGetStringField(TEXT("message"), Message))
		{
			return Message;
		}
		if (Root->TryGetStringField(TEXT("error"), Message) || Root->TryGetStringField(TEXT("message"), Message)
			|| Root->TryGetStringField(TEXT("detail"), Message))
		{
			return Message;
		}
	}
	return Trimmed.Left(AshlarSseClient::MaxErrorMessageChars);
}

void FAshlarSseClient::BeginStream(FOnAshlarSseEvent OnEvent, FOnAshlarSseFinished OnFinished)
{
	check(IsInGameThread());
	{
		FScopeLock Lock(&ParserLock);
		Parser.Reset();
		RawPrefix.Reset();
		HttpStatusSeen = 0;
	}
	Queue.Empty();
	OnEventDelegate = MoveTemp(OnEvent);
	OnFinishedDelegate = MoveTemp(OnFinished);
	bCancelled = false;
	bDrainScheduled = false;
	bRunning = true;
	bFinished = false;
	bSawDone = false;
	EventCount = 0;
	StartTime = FPlatformTime::Seconds();
}

bool FAshlarSseClient::Start(const FAshlarSseRequest& Request, FOnAshlarSseEvent OnEvent, FOnAshlarSseFinished OnFinished)
{
	check(IsInGameThread());
	if (bRunning || Request.Url.IsEmpty())
	{
		return false;
	}

	BeginStream(MoveTemp(OnEvent), MoveTemp(OnFinished));

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetURL(Request.Url);
	Http->SetVerb(Request.Verb);
	Http->SetHeader(TEXT("Accept"), TEXT("text/event-stream"));
	Http->SetHeader(TEXT("Cache-Control"), TEXT("no-cache"));
	for (const TPair<FString, FString>& Header : Request.Headers)
	{
		Http->SetHeader(Header.Key, Header.Value);
	}
	if (!Request.Body.IsEmpty())
	{
		Http->SetContentAsString(Request.Body);
	}
	if (Request.ActivityTimeoutSeconds > 0.f)
	{
		Http->SetActivityTimeout(Request.ActivityTimeoutSeconds);
	}
	if (Request.TotalTimeoutSeconds > 0.f)
	{
		Http->SetTimeout(Request.TotalTimeoutSeconds);
	}

	const TWeakPtr<FAshlarSseClient, ESPMode::ThreadSafe> WeakThis = AsShared();

	Http->OnStatusCodeReceived().BindLambda([WeakThis](FHttpRequestPtr, int32 StatusCode)
	{
		if (const TSharedPtr<FAshlarSseClient, ESPMode::ThreadSafe> This = WeakThis.Pin())
		{
			FScopeLock Lock(&This->ParserLock);
			This->HttpStatusSeen = StatusCode;
		}
	});

	Http->SetResponseBodyReceiveStreamDelegateV2(FHttpRequestStreamDelegateV2::CreateLambda([WeakThis](void* Ptr, int64& InOutLength)
	{
		// HTTP thread. Returning a zero length would abort the request, so only do that on cancel.
		const TSharedPtr<FAshlarSseClient, ESPMode::ThreadSafe> This = WeakThis.Pin();
		if (!This || This->bCancelled)
		{
			InOutLength = 0;
			return;
		}
		This->ReceiveBytes(TConstArrayView<uint8>(static_cast<const uint8*>(Ptr), static_cast<int32>(InOutLength)));
	}));

	Http->OnProcessRequestComplete().BindLambda([WeakThis](FHttpRequestPtr Req, FHttpResponsePtr Response, bool /*bConnected*/)
	{
		if (const TSharedPtr<FAshlarSseClient, ESPMode::ThreadSafe> This = WeakThis.Pin())
		{
			const int32 Status = Response.IsValid() ? Response->GetResponseCode() : 0;
			This->ReceiveCompletion(Status, Req->GetStatus(), Req->GetFailureReason());
		}
	});

	HttpRequest = Http;
	if (!Http->ProcessRequest())
	{
		FAshlarSseResult Result;
		Result.Outcome = EAshlarStreamOutcome::ConnectionError;
		Result.ErrorMessage = TEXT("The HTTP request could not be started.");
		Finish(MoveTemp(Result));
		return true;
	}
	return true;
}

void FAshlarSseClient::Cancel()
{
	check(IsInGameThread());
	if (!bRunning || bFinished)
	{
		return;
	}
	bCancelled = true;
	if (HttpRequest.IsValid())
	{
		HttpRequest->OnProcessRequestComplete().Unbind();
		HttpRequest->CancelRequest();
	}
	Queue.Empty();

	FAshlarSseResult Result;
	Result.Outcome = EAshlarStreamOutcome::Cancelled;
	Finish(MoveTemp(Result));
}

void FAshlarSseClient::ReceiveBytes(TConstArrayView<uint8> Bytes)
{
	TArray<FAshlarSseEvent> Events;
	{
		FScopeLock Lock(&ParserLock);
		if (RawPrefix.Num() < AshlarSseClient::MaxRawPrefixBytes)
		{
			const int32 Take = FMath::Min(Bytes.Num(), AshlarSseClient::MaxRawPrefixBytes - RawPrefix.Num());
			RawPrefix.Append(Bytes.GetData(), Take);
		}
		// Error bodies are plain JSON; keep them out of the event stream.
		if (HttpStatusSeen == 0 || (HttpStatusSeen >= 200 && HttpStatusSeen < 300))
		{
			Parser.Feed(Bytes, Events);
		}
	}

	for (FAshlarSseEvent& Event : Events)
	{
		Queue.Enqueue(FQueuedItem { MoveTemp(Event), {} });
	}
	if (Events.Num() > 0)
	{
		ScheduleDrain();
	}
}

void FAshlarSseClient::ReceiveCompletion(int32 HttpStatus, EHttpRequestStatus::Type Status, EHttpFailureReason Failure)
{
	check(IsInGameThread());
	if (bFinished || bCancelled)
	{
		return;
	}

	FAshlarSseResult Result;
	Result.HttpStatus = HttpStatus;

	TArray<FAshlarSseEvent> TailEvents;
	FString RawBody;
	{
		FScopeLock Lock(&ParserLock);
		const bool bSuccessStatus = HttpStatus >= 200 && HttpStatus < 300;
		if (bSuccessStatus)
		{
			Parser.Finish(TailEvents);
		}
		Result.BytesReceived = Parser.GetBytesConsumed();
		if (!bSuccessStatus && RawPrefix.Num() > 0)
		{
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(RawPrefix.GetData()), RawPrefix.Num());
			RawBody = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			Result.BytesReceived = RawPrefix.Num();
		}
	}
	for (FAshlarSseEvent& Event : TailEvents)
	{
		Queue.Enqueue(FQueuedItem { MoveTemp(Event), {} });
	}

	if (Status == EHttpRequestStatus::Failed && HttpStatus == 0)
	{
		Result.Outcome = Failure == EHttpFailureReason::TimedOut ? EAshlarStreamOutcome::TimedOut
			: Failure == EHttpFailureReason::Cancelled ? EAshlarStreamOutcome::Cancelled
			: EAshlarStreamOutcome::ConnectionError;
		Result.ErrorMessage = Result.Outcome == EAshlarStreamOutcome::TimedOut
			? FString(TEXT("The stream timed out."))
			: FString(TEXT("Could not reach the server."));
	}
	else if (Status == EHttpRequestStatus::Failed && Failure == EHttpFailureReason::TimedOut)
	{
		Result.Outcome = EAshlarStreamOutcome::TimedOut;
		Result.ErrorMessage = TEXT("The stream stalled and timed out.");
	}
	else if (HttpStatus < 200 || HttpStatus >= 300)
	{
		Result.Outcome = EAshlarStreamOutcome::HttpError;
		const FString Detail = ExtractErrorMessage(RawBody);
		Result.ErrorMessage = Detail.IsEmpty()
			? FString::Printf(TEXT("HTTP %d"), HttpStatus)
			: FString::Printf(TEXT("HTTP %d: %s"), HttpStatus, *Detail);
	}
	else if (Status == EHttpRequestStatus::Failed)
	{
		// Connection dropped mid-stream: what arrived was delivered, but the answer is incomplete.
		Result.Outcome = EAshlarStreamOutcome::ConnectionError;
		Result.ErrorMessage = TEXT("The connection closed before the stream finished.");
	}

	Queue.Enqueue(FQueuedItem { {}, MoveTemp(Result) });
	DrainQueue();
}

void FAshlarSseClient::ScheduleDrain()
{
	if (bDrainScheduled.exchange(true))
	{
		return;
	}
	const TWeakPtr<FAshlarSseClient, ESPMode::ThreadSafe> WeakThis = AsShared();
	AsyncTask(ENamedThreads::GameThread, [WeakThis]()
	{
		if (const TSharedPtr<FAshlarSseClient, ESPMode::ThreadSafe> This = WeakThis.Pin())
		{
			This->DrainQueue();
		}
	});
}

void FAshlarSseClient::DrainQueue()
{
	check(IsInGameThread());
	bDrainScheduled = false;

	// Callbacks may cancel or destroy the owner; keep ourselves alive for the loop.
	const TSharedRef<FAshlarSseClient, ESPMode::ThreadSafe> KeepAlive = AsShared();

	FQueuedItem Item;
	while (!bFinished && !bCancelled && Queue.Dequeue(Item))
	{
		if (Item.Event.IsSet())
		{
			if (IsDoneSentinel(*Item.Event))
			{
				bSawDone = true;
				continue;
			}
			++EventCount;
			OnEventDelegate.ExecuteIfBound(*Item.Event);
		}
		else if (Item.Result.IsSet())
		{
			Finish(MoveTemp(*Item.Result));
		}
	}
}

void FAshlarSseClient::Finish(FAshlarSseResult Result)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;
	bRunning = false;
	Result.bReceivedDone = bSawDone;
	Result.EventCount = EventCount;
	Result.ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
	HttpRequest.Reset();

	if (!Result.Succeeded() && Result.Outcome != EAshlarStreamOutcome::Cancelled)
	{
		UE_LOG(LogAshlar, Warning, TEXT("SSE stream ended: %s (%s)"), LexToString(Result.Outcome), *Result.ErrorMessage);
	}

	FOnAshlarSseFinished Callback = MoveTemp(OnFinishedDelegate);
	OnEventDelegate.Unbind();
	Callback.ExecuteIfBound(Result);
}
