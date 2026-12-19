#include "AshlarSharedTools.h"

#include "HAL/PlatformTime.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FString FAshlarSharedTools::KeyOf(const FString& Name, const TSharedPtr<FJsonObject>& Args, int32 TurnIndex)
{
	FString Json;
	if (Args.IsValid())
	{
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		FJsonSerializer::Serialize(Args.ToSharedRef(), Writer);
	}
	return FString::Printf(TEXT("%d|%s|%s"), TurnIndex, *Name, *Json);
}

void FAshlarSharedTools::Prune(double Now)
{
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (!It.Value()->bPending && Now - It.Value()->FinishedAt > ShareSeconds)
		{
			It.RemoveCurrent();
		}
	}
}

void FAshlarSharedTools::Call(const FString& Name, const TSharedPtr<FJsonObject>& Args, const FAshlarToolCallContext& Context, FAshlarToolDone Done)
{
	if (Context.Caller != EAshlarToolCaller::Program)
	{
		Inner->Call(Name, Args, Context, MoveTemp(Done));
		return;
	}

	const double Now = FPlatformTime::Seconds();
	Prune(Now);
	const FString Key = KeyOf(Name, Args, Context.TurnIndex);
	if (const TSharedRef<FEntry>* Found = Entries.Find(Key))
	{
		++Shared;
		if ((*Found)->bPending)
		{
			(*Found)->Waiting.Add(MoveTemp(Done));
		}
		else
		{
			Done((*Found)->Outcome);
		}
		return;
	}

	const TSharedRef<FEntry> Entry = MakeShared<FEntry>();
	Entry->Waiting.Add(MoveTemp(Done));
	Entries.Add(Key, Entry);
	++Forwarded;
	Inner->Call(Name, Args, Context, [Entry](FAshlarToolOutcome Outcome)
	{
		Entry->bPending = false;
		Entry->FinishedAt = FPlatformTime::Seconds();
		Entry->Outcome = Outcome;
		TArray<FAshlarToolDone> Waiting = MoveTemp(Entry->Waiting);
		for (FAshlarToolDone& Callback : Waiting)
		{
			Callback(Outcome);
		}
	});
}
