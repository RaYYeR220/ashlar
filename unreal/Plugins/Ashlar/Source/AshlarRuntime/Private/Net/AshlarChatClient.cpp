#include "Net/AshlarChatClient.h"

#include "AshlarSettings.h"
#include "HAL/PlatformTime.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// ---------------------------------------------------------------------------------------------
// Accumulator

bool FAshlarChatStreamAccumulator::ApplyChunk(const FString& Json, FString& OutContentDelta)
{
	OutContentDelta.Reset();

	TSharedPtr<FJsonObject> Chunk;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Chunk) || !Chunk.IsValid())
	{
		Error = FString::Printf(TEXT("Malformed stream chunk: %s"), *Json.Left(120));
		return false;
	}

	// Some servers report failures inside the stream instead of with an HTTP status.
	if (Chunk->HasField(TEXT("error")))
	{
		Error = FAshlarSseClient::ExtractErrorMessage(Json);
		return false;
	}

	FString Text;
	if (Result.Id.IsEmpty() && Chunk->TryGetStringField(TEXT("id"), Text))
	{
		Result.Id = Text;
	}
	if (Result.Model.IsEmpty() && Chunk->TryGetStringField(TEXT("model"), Text))
	{
		Result.Model = Text;
	}

	const TSharedPtr<FJsonObject>* UsageObject = nullptr;
	if (Chunk->TryGetObjectField(TEXT("usage"), UsageObject) && UsageObject->IsValid())
	{
		FAshlarChatUsage Usage;
		(*UsageObject)->TryGetNumberField(TEXT("prompt_tokens"), Usage.PromptTokens);
		(*UsageObject)->TryGetNumberField(TEXT("completion_tokens"), Usage.CompletionTokens);
		(*UsageObject)->TryGetNumberField(TEXT("total_tokens"), Usage.TotalTokens);
		Result.Usage = Usage;
	}

	const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
	if (!Chunk->TryGetArrayField(TEXT("choices"), Choices))
	{
		return true;
	}

	for (const TSharedPtr<FJsonValue>& ChoiceValue : *Choices)
	{
		const TSharedPtr<FJsonObject> Choice = ChoiceValue.IsValid() ? ChoiceValue->AsObject() : nullptr;
		if (!Choice.IsValid())
		{
			continue;
		}
		int32 ChoiceIndex = 0;
		Choice->TryGetNumberField(TEXT("index"), ChoiceIndex);
		if (ChoiceIndex != 0)
		{
			continue;
		}

		FString FinishReason;
		if (Choice->TryGetStringField(TEXT("finish_reason"), FinishReason))
		{
			Result.FinishReason = FinishReason;
		}

		const TSharedPtr<FJsonObject>* Delta = nullptr;
		if (!Choice->TryGetObjectField(TEXT("delta"), Delta) || !Delta->IsValid())
		{
			continue;
		}

		FString Content;
		if ((*Delta)->TryGetStringField(TEXT("content"), Content) && !Content.IsEmpty())
		{
			Result.Content.Append(Content);
			OutContentDelta.Append(Content);
		}

		const TArray<TSharedPtr<FJsonValue>>* ToolCallDeltas = nullptr;
		if ((*Delta)->TryGetArrayField(TEXT("tool_calls"), ToolCallDeltas))
		{
			for (const TSharedPtr<FJsonValue>& CallValue : *ToolCallDeltas)
			{
				const TSharedPtr<FJsonObject> CallDelta = CallValue.IsValid() ? CallValue->AsObject() : nullptr;
				if (!CallDelta.IsValid())
				{
					continue;
				}
				int32 CallIndex = Result.ToolCalls.Num() > 0 ? Result.ToolCalls.Last().Index : 0;
				CallDelta->TryGetNumberField(TEXT("index"), CallIndex);

				FAshlarToolCall* Call = Result.ToolCalls.FindByPredicate([CallIndex](const FAshlarToolCall& C) { return C.Index == CallIndex; });
				if (!Call)
				{
					Call = &Result.ToolCalls.AddDefaulted_GetRef();
					Call->Index = CallIndex;
				}

				FString Id;
				if (CallDelta->TryGetStringField(TEXT("id"), Id) && !Id.IsEmpty())
				{
					Call->Id = Id;
				}
				const TSharedPtr<FJsonObject>* Function = nullptr;
				if (CallDelta->TryGetObjectField(TEXT("function"), Function) && Function->IsValid())
				{
					FString Fragment;
					if ((*Function)->TryGetStringField(TEXT("name"), Fragment))
					{
						Call->Name.Append(Fragment);
					}
					if ((*Function)->TryGetStringField(TEXT("arguments"), Fragment))
					{
						Call->Arguments.Append(Fragment);
					}
				}
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Stream handle

void FAshlarChatStream::Cancel()
{
	if (Sse.IsValid())
	{
		Sse->Cancel();
	}
}

bool FAshlarChatStream::IsRunning() const
{
	return Sse.IsValid() && Sse->IsRunning();
}

void FAshlarChatStream::HandleEvent(const FAshlarSseEvent& Event)
{
	if (bStreamError)
	{
		return;
	}

	FAshlarChatResult& Result = Accumulator.GetMutableResult();
	const int32 ToolCallsBefore = Result.ToolCalls.Num();
	TArray<int32> ArgumentLengthsBefore;
	for (const FAshlarToolCall& Call : Result.ToolCalls)
	{
		ArgumentLengthsBefore.Add(Call.Arguments.Len() + Call.Name.Len());
	}

	FString Delta;
	if (!Accumulator.ApplyChunk(Event.Data, Delta))
	{
		// Error payloads end the answer; a single malformed chunk does not.
		if (Event.Data.Contains(TEXT("\"error\"")) || Event.Event == TEXT("error"))
		{
			bStreamError = true;
			Result.Outcome = EAshlarStreamOutcome::StreamError;
			Result.ErrorMessage = Accumulator.GetError();
			Cancel();
		}
		return;
	}

	if (!Delta.IsEmpty())
	{
		if (Result.TimeToFirstTokenSeconds <= 0.0)
		{
			Result.TimeToFirstTokenSeconds = FPlatformTime::Seconds() - StartTime;
		}
		Callbacks.OnDelta.ExecuteIfBound(Delta);
	}

	for (int32 Index = 0; Index < Result.ToolCalls.Num(); ++Index)
	{
		const FAshlarToolCall& Call = Result.ToolCalls[Index];
		const bool bNew = Index >= ToolCallsBefore;
		if (bNew || ArgumentLengthsBefore[Index] != Call.Arguments.Len() + Call.Name.Len())
		{
			Callbacks.OnToolCallDelta.ExecuteIfBound(Call);
		}
	}
}

void FAshlarChatStream::HandleFinished(const FAshlarSseResult& SseResult)
{
	FAshlarChatResult& Result = Accumulator.GetMutableResult();
	if (!bStreamError)
	{
		Result.Outcome = SseResult.Outcome;
		Result.ErrorMessage = SseResult.ErrorMessage;
	}
	Result.HttpStatus = SseResult.HttpStatus;
	Result.ElapsedSeconds = SseResult.ElapsedSeconds;

	const TSharedRef<FAshlarChatStream, ESPMode::ThreadSafe> KeepAlive = AsShared();
	FOnAshlarChatCompleted Completed = MoveTemp(Callbacks.OnCompleted);
	Callbacks.OnDelta.Unbind();
	Callbacks.OnToolCallDelta.Unbind();
	Completed.ExecuteIfBound(Result);
}

// ---------------------------------------------------------------------------------------------
// Client

FAshlarChatClient::FAshlarChatClient(FConfig InConfig)
	: Config(MoveTemp(InConfig))
{
	Config.BaseUrl.RemoveFromEnd(TEXT("/"));
}

FAshlarChatClient FAshlarChatClient::FromSettings()
{
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	FConfig Config;
	Config.BaseUrl = Settings->EndpointBaseUrl;
	Config.ApiKey = Settings->ResolveApiKey();
	Config.DefaultModel = Settings->ModelId;
	Config.ActivityTimeoutSeconds = Settings->StreamIdleTimeoutSeconds;
	return FAshlarChatClient(MoveTemp(Config));
}

FString FAshlarChatClient::GetCompletionsUrl() const
{
	return Config.BaseUrl + TEXT("/chat/completions");
}

FString FAshlarChatClient::BuildRequestBody(const FAshlarChatRequest& Request) const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Request.Model.IsEmpty() ? Config.DefaultModel : Request.Model);
	Root->SetBoolField(TEXT("stream"), true);
	if (Request.bIncludeUsage)
	{
		const TSharedRef<FJsonObject> StreamOptions = MakeShared<FJsonObject>();
		StreamOptions->SetBoolField(TEXT("include_usage"), true);
		Root->SetObjectField(TEXT("stream_options"), StreamOptions);
	}
	if (Request.Temperature.IsSet())
	{
		Root->SetNumberField(TEXT("temperature"), *Request.Temperature);
	}
	if (Request.MaxTokens.IsSet())
	{
		Root->SetNumberField(TEXT("max_tokens"), *Request.MaxTokens);
	}

	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const FAshlarChatMessage& Message : Request.Messages)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("role"), Message.Role);
		if (Message.ToolCalls.Num() > 0 && Message.Content.IsEmpty())
		{
			Json->SetField(TEXT("content"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Json->SetStringField(TEXT("content"), Message.Content);
		}
		if (!Message.ToolCallId.IsEmpty())
		{
			Json->SetStringField(TEXT("tool_call_id"), Message.ToolCallId);
		}
		if (Message.ToolCalls.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> Calls;
			for (const FAshlarToolCall& Call : Message.ToolCalls)
			{
				const TSharedRef<FJsonObject> Function = MakeShared<FJsonObject>();
				Function->SetStringField(TEXT("name"), Call.Name);
				Function->SetStringField(TEXT("arguments"), Call.Arguments);
				const TSharedRef<FJsonObject> CallJson = MakeShared<FJsonObject>();
				CallJson->SetStringField(TEXT("id"), Call.Id);
				CallJson->SetStringField(TEXT("type"), TEXT("function"));
				CallJson->SetObjectField(TEXT("function"), Function);
				Calls.Add(MakeShared<FJsonValueObject>(CallJson));
			}
			Json->SetArrayField(TEXT("tool_calls"), Calls);
		}
		Messages.Add(MakeShared<FJsonValueObject>(Json));
	}
	Root->SetArrayField(TEXT("messages"), Messages);

	if (Request.Tools.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Tools;
		for (const FAshlarToolDefinition& Tool : Request.Tools)
		{
			const TSharedRef<FJsonObject> Function = MakeShared<FJsonObject>();
			Function->SetStringField(TEXT("name"), Tool.Name);
			Function->SetStringField(TEXT("description"), Tool.Description);
			TSharedPtr<FJsonObject> Parameters = Tool.Parameters;
			if (!Parameters.IsValid())
			{
				Parameters = MakeShared<FJsonObject>();
				Parameters->SetStringField(TEXT("type"), TEXT("object"));
				Parameters->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());
			}
			Function->SetObjectField(TEXT("parameters"), Parameters);
			const TSharedRef<FJsonObject> ToolJson = MakeShared<FJsonObject>();
			ToolJson->SetStringField(TEXT("type"), TEXT("function"));
			ToolJson->SetObjectField(TEXT("function"), Function);
			Tools.Add(MakeShared<FJsonValueObject>(ToolJson));
		}
		Root->SetArrayField(TEXT("tools"), Tools);
	}

	if (Request.ExtraBody.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Request.ExtraBody->Values)
		{
			if (!Root->HasField(Field.Key))
			{
				Root->SetField(Field.Key, Field.Value);
			}
		}
	}

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}

TSharedRef<FAshlarChatStream, ESPMode::ThreadSafe> FAshlarChatClient::Stream(const FAshlarChatRequest& Request, FAshlarChatCallbacks Callbacks) const
{
	const TSharedRef<FAshlarChatStream, ESPMode::ThreadSafe> Handle = MakeShared<FAshlarChatStream, ESPMode::ThreadSafe>();
	Handle->Callbacks = MoveTemp(Callbacks);
	Handle->StartTime = FPlatformTime::Seconds();
	Handle->Sse = FAshlarSseClient::Create();

	FAshlarSseRequest Http;
	Http.Url = GetCompletionsUrl();
	Http.Body = BuildRequestBody(Request);
	Http.ActivityTimeoutSeconds = Config.ActivityTimeoutSeconds;
	Http.TotalTimeoutSeconds = Config.TotalTimeoutSeconds;
	Http.Headers.Add(TEXT("Content-Type"), TEXT("application/json"));
	if (!Config.ApiKey.IsEmpty())
	{
		Http.Headers.Add(TEXT("Authorization"), TEXT("Bearer ") + Config.ApiKey);
	}
	Http.Headers.Append(Config.ExtraHeaders);

	const TWeakPtr<FAshlarChatStream, ESPMode::ThreadSafe> Weak = Handle;
	const bool bStarted = Handle->Sse->Start(Http,
		FOnAshlarSseEvent::CreateLambda([Weak](const FAshlarSseEvent& Event)
		{
			if (const TSharedPtr<FAshlarChatStream, ESPMode::ThreadSafe> Pinned = Weak.Pin())
			{
				Pinned->HandleEvent(Event);
			}
		}),
		FOnAshlarSseFinished::CreateLambda([Handle](const FAshlarSseResult& Result)
		{
			// Holding the handle strongly until the end keeps fire-and-forget streams alive.
			Handle->HandleFinished(Result);
		}));

	if (!bStarted)
	{
		FAshlarSseResult Failed;
		Failed.Outcome = EAshlarStreamOutcome::ConnectionError;
		Failed.ErrorMessage = Config.BaseUrl.IsEmpty() ? TEXT("No endpoint configured.") : TEXT("The stream could not be started.");
		Handle->HandleFinished(Failed);
	}
	return Handle;
}
