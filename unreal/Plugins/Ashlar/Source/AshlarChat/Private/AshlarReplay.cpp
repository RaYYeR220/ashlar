#include "AshlarReplay.h"

#include "AshlarChat.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString PathOf(const FString& Url)
	{
		const int32 Scheme = Url.Find(TEXT("://"));
		const int32 Slash = Scheme == INDEX_NONE ? Url.Find(TEXT("/")) : Url.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Scheme + 3);
		return Slash == INDEX_NONE ? FString(TEXT("/")) : Url.Mid(Slash);
	}

	FString WithoutQuery(const FString& Path)
	{
		int32 Question = INDEX_NONE;
		return Path.FindChar(TEXT('?'), Question) ? Path.Left(Question) : Path;
	}

	FString ExchangeKey(const FString& Method, const FString& Path, const FString& Provider, const FString& Endpoint)
	{
		const FString Bare = WithoutQuery(Path);
		if (Method == TEXT("POST") && Bare == TEXT("/v1/run"))
		{
			return FString::Printf(TEXT("run %s %s"), *Provider, *Endpoint);
		}
		return Method + TEXT(" ") + Bare;
	}

	TArray<FString> Words(const FString& Text)
	{
		static const TSet<FString> Stop = { TEXT("a"), TEXT("an"), TEXT("the"), TEXT("and"), TEXT("or"), TEXT("of"), TEXT("for"),
			TEXT("to"), TEXT("in"), TEXT("on"), TEXT("with"), TEXT("my"), TEXT("me"), TEXT("i"), TEXT("it"), TEXT("is"), TEXT("this"),
			TEXT("that"), TEXT("show"), TEXT("please"), TEXT("from"), TEXT("by"), TEXT("at"), TEXT("as") };
		TArray<FString> Parts;
		FAshlarReplayLibrary::Normalize(Text).ParseIntoArray(Parts, TEXT(" "));
		Parts.RemoveAll([](const FString& Word) { return Stop.Contains(Word) || Word.Len() < 2; });
		return Parts;
	}
}

// ---------------------------------------------------------------------------------------------
// Record

FString FAshlarReplayRecord::Program() const
{
	FString Out;
	for (const FString& Chunk : Chunks)
	{
		Out += Chunk;
	}
	return Out;
}

TOptional<FAshlarReplayRecord> FAshlarReplayRecord::FromJson(const TSharedPtr<FJsonObject>& Json, FString* OutError)
{
	const TArray<TSharedPtr<FJsonValue>>* Chunks = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Times = nullptr;
	if (!Json.IsValid() || !Json->TryGetArrayField(TEXT("chunks"), Chunks) || !Json->TryGetArrayField(TEXT("deltaTimesMs"), Times))
	{
		if (OutError) *OutError = TEXT("not a replay (no chunks/deltaTimesMs)");
		return {};
	}
	if (Chunks->Num() != Times->Num())
	{
		if (OutError) *OutError = TEXT("chunks and deltaTimesMs differ in length");
		return {};
	}

	FAshlarReplayRecord Record;
	Json->TryGetStringField(TEXT("id"), Record.Id);
	Json->TryGetStringField(TEXT("user"), Record.User);
	Json->TryGetStringField(TEXT("library"), Record.Library);
	Json->TryGetStringField(TEXT("model"), Record.Model);
	Json->TryGetStringField(TEXT("after"), Record.After);
	Json->TryGetNumberField(TEXT("order"), Record.Order);
	Json->TryGetStringField(TEXT("monidSource"), Record.MonidSource);
	double PlaybackSpeed = 1.0;
	double MonidSpeed = 1.0;
	if (Json->TryGetNumberField(TEXT("monidPlaybackSpeed"), MonidSpeed) && MonidSpeed > 0.0)
	{
		Record.MonidPlaybackSpeed = static_cast<float>(MonidSpeed);
	}
	if (Json->TryGetNumberField(TEXT("playbackSpeed"), PlaybackSpeed) && PlaybackSpeed > 0.0)
	{
		Record.PlaybackSpeed = static_cast<float>(PlaybackSpeed);
	}
	Json->TryGetNumberField(TEXT("ttftMs"), Record.TtftMs);
	Json->TryGetNumberField(TEXT("totalMs"), Record.TotalMs);
	for (int32 Index = 0; Index < Chunks->Num(); ++Index)
	{
		Record.Chunks.Add((*Chunks)[Index].IsValid() ? (*Chunks)[Index]->AsString() : FString());
		Record.DeltaTimesMs.Add((*Times)[Index].IsValid() ? (*Times)[Index]->AsNumber() : 0.0);
	}

	const TArray<TSharedPtr<FJsonValue>>* Rounds = nullptr;
	if (Json->TryGetArrayField(TEXT("toolRounds"), Rounds))
	{
		for (const TSharedPtr<FJsonValue>& RoundValue : *Rounds)
		{
			const TSharedPtr<FJsonObject> RoundJson = RoundValue.IsValid() ? RoundValue->AsObject() : nullptr;
			if (!RoundJson.IsValid())
			{
				continue;
			}
			FAshlarReplayToolRound& Round = Record.ToolRounds.AddDefaulted_GetRef();
			RoundJson->TryGetNumberField(TEXT("atMs"), Round.AtMs);
			const TArray<TSharedPtr<FJsonValue>>* Calls = nullptr;
			if (RoundJson->TryGetArrayField(TEXT("calls"), Calls))
			{
				for (int32 Index = 0; Index < Calls->Num(); ++Index)
				{
					const TSharedPtr<FJsonObject> CallJson = (*Calls)[Index].IsValid() ? (*Calls)[Index]->AsObject() : nullptr;
					if (!CallJson.IsValid())
					{
						continue;
					}
					FAshlarToolCall& Call = Round.Calls.AddDefaulted_GetRef();
					Call.Index = Index;
					CallJson->TryGetStringField(TEXT("id"), Call.Id);
					CallJson->TryGetStringField(TEXT("name"), Call.Name);
					CallJson->TryGetStringField(TEXT("arguments"), Call.Arguments);
				}
			}
			RoundJson->TryGetStringArrayField(TEXT("results"), Round.Results);
			RoundJson->TryGetStringArrayField(TEXT("summaries"), Round.Summaries);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Exchanges = nullptr;
	if (Json->TryGetArrayField(TEXT("monid"), Exchanges))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Exchanges)
		{
			const TSharedPtr<FJsonObject> ExchangeJson = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!ExchangeJson.IsValid())
			{
				continue;
			}
			FAshlarReplayExchange& Exchange = Record.Monid.AddDefaulted_GetRef();
			ExchangeJson->TryGetStringField(TEXT("method"), Exchange.Method);
			ExchangeJson->TryGetStringField(TEXT("path"), Exchange.Path);
			ExchangeJson->TryGetStringField(TEXT("provider"), Exchange.Provider);
			ExchangeJson->TryGetStringField(TEXT("endpoint"), Exchange.Endpoint);
			ExchangeJson->TryGetNumberField(TEXT("status"), Exchange.Status);
			ExchangeJson->TryGetNumberField(TEXT("delayMs"), Exchange.DelayMs);
			const TSharedPtr<FJsonValue> Body = ExchangeJson->TryGetField(TEXT("body"));
			Exchange.Body = Body.IsValid() && Body->Type == EJson::String ? Body->AsString() : AshlarJson::Write(Body);
			if (const TSharedPtr<FJsonValue> Input = ExchangeJson->TryGetField(TEXT("input")); Input.IsValid() && !Input->IsNull())
			{
				Exchange.RequestInput = AshlarJson::Write(Input);
			}
			Exchange.Speed = Record.MonidPlaybackSpeed;
		}
	}

	static const TSet<FString> Known = { TEXT("id"), TEXT("user"), TEXT("library"), TEXT("model"), TEXT("after"), TEXT("order"),
		TEXT("monidSource"), TEXT("monidPlaybackSpeed"), TEXT("playbackSpeed"), TEXT("ttftMs"), TEXT("totalMs"), TEXT("chunks"), TEXT("deltaTimesMs"), TEXT("toolRounds"), TEXT("monid") };
	Record.Extra = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Json->Values)
	{
		if (!Known.Contains(Field.Key))
		{
			Record.Extra->SetField(Field.Key, Field.Value);
		}
	}
	return Record;
}

TOptional<FAshlarReplayRecord> FAshlarReplayRecord::Load(const FString& Path, FString* OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		if (OutError) *OutError = TEXT("cannot read file");
		return {};
	}
	TOptional<FAshlarReplayRecord> Record = FromJson(AshlarJson::ParseObject(Text), OutError);
	if (Record)
	{
		Record->File = Path;
		if (Record->Id.IsEmpty())
		{
			Record->Id = FPaths::GetBaseFilename(Path);
		}
	}
	return Record;
}

TSharedRef<FJsonObject> FAshlarReplayRecord::ToJson() const
{
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("id"), Id);
	Json->SetStringField(TEXT("user"), User);
	Json->SetStringField(TEXT("library"), Library);
	Json->SetStringField(TEXT("model"), Model);
	if (!After.IsEmpty()) Json->SetStringField(TEXT("after"), After);
	if (Order != 100) Json->SetNumberField(TEXT("order"), Order);
	if (!MonidSource.IsEmpty()) Json->SetStringField(TEXT("monidSource"), MonidSource);
	if (PlaybackSpeed != 1.f) Json->SetNumberField(TEXT("playbackSpeed"), PlaybackSpeed);
	if (MonidPlaybackSpeed != 1.f) Json->SetNumberField(TEXT("monidPlaybackSpeed"), MonidPlaybackSpeed);
	if (Extra.IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Extra->Values)
		{
			Json->SetField(Field.Key, Field.Value);
		}
	}
	Json->SetNumberField(TEXT("ttftMs"), TtftMs);
	Json->SetNumberField(TEXT("totalMs"), TotalMs);

	TArray<TSharedPtr<FJsonValue>> Rounds;
	for (const FAshlarReplayToolRound& Round : ToolRounds)
	{
		const TSharedRef<FJsonObject> RoundJson = MakeShared<FJsonObject>();
		RoundJson->SetNumberField(TEXT("atMs"), FMath::RoundToDouble(Round.AtMs));
		TArray<TSharedPtr<FJsonValue>> Calls;
		for (const FAshlarToolCall& Call : Round.Calls)
		{
			const TSharedRef<FJsonObject> CallJson = MakeShared<FJsonObject>();
			CallJson->SetStringField(TEXT("id"), Call.Id);
			CallJson->SetStringField(TEXT("name"), Call.Name);
			CallJson->SetStringField(TEXT("arguments"), Call.Arguments);
			Calls.Add(MakeShared<FJsonValueObject>(CallJson));
		}
		RoundJson->SetArrayField(TEXT("calls"), Calls);
		RoundJson->SetField(TEXT("results"), AshlarJson::StringArray(Round.Results));
		RoundJson->SetField(TEXT("summaries"), AshlarJson::StringArray(Round.Summaries));
		Rounds.Add(MakeShared<FJsonValueObject>(RoundJson));
	}
	if (Rounds.Num() > 0)
	{
		Json->SetArrayField(TEXT("toolRounds"), Rounds);
	}

	TArray<TSharedPtr<FJsonValue>> Exchanges;
	for (const FAshlarReplayExchange& Exchange : Monid)
	{
		const TSharedRef<FJsonObject> ExchangeJson = MakeShared<FJsonObject>();
		ExchangeJson->SetStringField(TEXT("method"), Exchange.Method);
		ExchangeJson->SetStringField(TEXT("path"), Exchange.Path);
		if (!Exchange.Provider.IsEmpty()) ExchangeJson->SetStringField(TEXT("provider"), Exchange.Provider);
		if (!Exchange.Endpoint.IsEmpty()) ExchangeJson->SetStringField(TEXT("endpoint"), Exchange.Endpoint);
		ExchangeJson->SetNumberField(TEXT("status"), Exchange.Status);
		ExchangeJson->SetNumberField(TEXT("delayMs"), FMath::RoundToDouble(Exchange.DelayMs));
		if (const TSharedPtr<FJsonValue> Input = AshlarJson::ParseValue(Exchange.RequestInput))
		{
			ExchangeJson->SetField(TEXT("input"), Input);
		}
		const TSharedPtr<FJsonValue> Body = AshlarJson::ParseValue(Exchange.Body);
		ExchangeJson->SetField(TEXT("body"), Body.IsValid() ? Body : MakeShared<FJsonValueString>(Exchange.Body));
		Exchanges.Add(MakeShared<FJsonValueObject>(ExchangeJson));
	}
	if (Exchanges.Num() > 0)
	{
		Json->SetArrayField(TEXT("monid"), Exchanges);
	}

	Json->SetField(TEXT("chunks"), AshlarJson::StringArray(Chunks));
	TArray<TSharedPtr<FJsonValue>> Times;
	for (const double Time : DeltaTimesMs)
	{
		Times.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(Time)));
	}
	Json->SetArrayField(TEXT("deltaTimesMs"), Times);
	return Json;
}

// ---------------------------------------------------------------------------------------------
// Library

int32 FAshlarReplayLibrary::LoadDirectory(const FString& Directory)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Directory / TEXT("*.json")), true, false);
	Files.Sort();
	int32 Loaded = 0;
	for (const FString& File : Files)
	{
		FString Error;
		if (TOptional<FAshlarReplayRecord> Record = FAshlarReplayRecord::Load(Directory / File, &Error))
		{
			Add(MoveTemp(*Record));
			++Loaded;
		}
		else
		{
			UE_LOG(LogAshlarChat, Verbose, TEXT("Skipping %s: %s"), *File, *Error);
		}
	}
	return Loaded;
}

void FAshlarReplayLibrary::Add(FAshlarReplayRecord Record)
{
	Records.Add(MoveTemp(Record));
}

const FAshlarReplayRecord* FAshlarReplayLibrary::FindById(const FString& Id) const
{
	return Records.FindByPredicate([&Id](const FAshlarReplayRecord& R) { return R.Id == Id; });
}

FString FAshlarReplayLibrary::Normalize(const FString& Text)
{
	FString Out;
	Out.Reserve(Text.Len());
	bool bSpace = true;
	for (const TCHAR Char : Text)
	{
		if (FChar::IsAlnum(Char))
		{
			Out.AppendChar(FChar::ToLower(Char));
			bSpace = false;
		}
		else if (!bSpace)
		{
			Out.AppendChar(TEXT(' '));
			bSpace = true;
		}
	}
	return Out.TrimEnd();
}

float FAshlarReplayLibrary::Similarity(const FString& A, const FString& B)
{
	const TArray<FString> WordsA = Words(A);
	const TArray<FString> WordsB = Words(B);
	if (WordsA.Num() == 0 || WordsB.Num() == 0)
	{
		return 0.f;
	}
	const TSet<FString> SetA(WordsA);
	const TSet<FString> SetB(WordsB);
	int32 Shared = 0;
	for (const FString& Word : SetA)
	{
		// Plural and verb forms count as the same word ("posts" ~ "post").
		if (SetB.Contains(Word) || SetB.Contains(Word + TEXT("s")) || (Word.EndsWith(TEXT("s")) && SetB.Contains(Word.LeftChop(1))))
		{
			++Shared;
		}
	}
	return 2.f * Shared / static_cast<float>(SetA.Num() + SetB.Num());
}

const FAshlarReplayRecord* FAshlarReplayLibrary::Match(const FString& UserText, const FString& PreviousId, const TArray<FString>& Libraries,
	float MinScore, float* OutScore) const
{
	const FString Wanted = Normalize(UserText);
	auto InLibrary = [&Libraries](const FAshlarReplayRecord& R) { return Libraries.Num() == 0 || Libraries.Contains(R.Library); };

	// A follow-up of the answer on screen, then an exact match anywhere.
	for (const bool bFollowUp : { true, false })
	{
		for (const FAshlarReplayRecord& Record : Records)
		{
			// A follow-up only answers right after the answer it follows.
			const bool bRightTurn = bFollowUp ? (!PreviousId.IsEmpty() && Record.After == PreviousId) : Record.After.IsEmpty();
			if (bRightTurn && InLibrary(Record) && Normalize(Record.User) == Wanted)
			{
				if (OutScore) *OutScore = 1.f;
				return &Record;
			}
		}
	}

	const FAshlarReplayRecord* Best = nullptr;
	float BestScore = 0.f;
	for (const FAshlarReplayRecord& Record : Records)
	{
		if (!InLibrary(Record) || (!Record.After.IsEmpty() && Record.After != PreviousId))
		{
			continue;
		}
		const float Score = Similarity(UserText, Record.User);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = &Record;
		}
	}
	if (OutScore) *OutScore = BestScore;
	return BestScore >= MinScore ? Best : nullptr;
}

TArray<const FAshlarReplayRecord*> FAshlarReplayLibrary::Suggestions(const TArray<FString>& Libraries, const FString& PreviousId, int32 Max) const
{
	TArray<const FAshlarReplayRecord*> FollowUps;
	TArray<const FAshlarReplayRecord*> First;
	for (const FAshlarReplayRecord& Record : Records)
	{
		if ((Libraries.Num() > 0 && !Libraries.Contains(Record.Library)) || Record.Order < 0 || Record.User.IsEmpty())
		{
			continue;
		}
		if (!PreviousId.IsEmpty() && Record.After == PreviousId)
		{
			FollowUps.Add(&Record);
		}
		else if (Record.After.IsEmpty())
		{
			First.Add(&Record);
		}
	}
	auto ByOrder = [](const FAshlarReplayRecord& A, const FAshlarReplayRecord& B) { return A.Order != B.Order ? A.Order < B.Order : A.Id < B.Id; };
	FollowUps.Sort(ByOrder);
	First.Sort(ByOrder);
	FollowUps.Append(First);
	if (Max > 0 && FollowUps.Num() > Max)
	{
		FollowUps.SetNum(Max);
	}
	return FollowUps;
}

TArray<FAshlarReplayExchange> FAshlarReplayLibrary::AllExchanges() const
{
	TArray<FAshlarReplayExchange> Out;
	for (const FAshlarReplayRecord& Record : Records)
	{
		Out.Append(Record.Monid);
	}
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Player

FAshlarReplayPlayer::~FAshlarReplayPlayer()
{
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
	}
}

void FAshlarReplayPlayer::Start(const FAshlarReplayRecord& InRecord, float InSpeed, bool bManualClock)
{
	Cancel();
	Record = InRecord;
	Speed = FMath::Max(0.05f, InSpeed * Record.PlaybackSpeed);
	ElapsedMs = 0.0;
	NextChunk = 0;
	NextRound = 0;
	bPlaying = true;
	if (!bManualClock)
	{
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FAshlarReplayPlayer::Tick));
	}
	Advance(0.0);
}

void FAshlarReplayPlayer::Cancel()
{
	bPlaying = false;
	if (Ticker.IsValid())
	{
		FTSTicker::RemoveTicker(Ticker);
		Ticker.Reset();
	}
}

bool FAshlarReplayPlayer::Tick(float DeltaTime)
{
	Advance(DeltaTime);
	return bPlaying;
}

void FAshlarReplayPlayer::Advance(double Seconds)
{
	if (!bPlaying)
	{
		return;
	}
	const TSharedRef<FAshlarReplayPlayer> KeepAlive = AsShared();
	ElapsedMs += Seconds * 1000.0 * Speed;

	while (bPlaying)
	{
		const double RoundAt = Record.ToolRounds.IsValidIndex(NextRound) ? Record.ToolRounds[NextRound].AtMs : TNumericLimits<double>::Max();
		const double ChunkAt = Record.DeltaTimesMs.IsValidIndex(NextChunk) ? Record.DeltaTimesMs[NextChunk] : TNumericLimits<double>::Max();
		const double Due = FMath::Min(RoundAt, ChunkAt);
		if (Due == TNumericLimits<double>::Max())
		{
			Finish();
			return;
		}
		if (Due > ElapsedMs)
		{
			return;
		}
		if (RoundAt <= ChunkAt)
		{
			OnToolRound.ExecuteIfBound(Record.ToolRounds[NextRound++]);
		}
		else
		{
			OnDelta.ExecuteIfBound(Record.Chunks[NextChunk++]);
		}
	}
}

void FAshlarReplayPlayer::Finish()
{
	Cancel();
	OnFinished.ExecuteIfBound();
}

// ---------------------------------------------------------------------------------------------
// Replay transport

FAshlarReplayHttpTransport::FAshlarReplayHttpTransport(TArray<FAshlarReplayExchange> InExchanges, float InSpeed, bool bInImmediate)
	: Exchanges(MoveTemp(InExchanges))
	, Speed(FMath::Max(0.05f, InSpeed))
	, bImmediate(bInImmediate)
{
}

const FAshlarReplayExchange* FAshlarReplayHttpTransport::Next(const FAshlarHttpRequest& Request)
{
	FString Provider, Endpoint;
	TSharedPtr<FJsonValue> Input;
	if (const TSharedPtr<FJsonObject> Body = AshlarJson::ParseObject(Request.Body))
	{
		Body->TryGetStringField(TEXT("provider"), Provider);
		Body->TryGetStringField(TEXT("endpoint"), Endpoint);
		Input = Body->TryGetField(TEXT("input"));
	}
	const FString Path = PathOf(Request.Url);
	FString Key = ExchangeKey(Request.Verb, Path, Provider, Endpoint);

	TArray<const FAshlarReplayExchange*> Candidates;
	for (const FAshlarReplayExchange& Exchange : Exchanges)
	{
		if (ExchangeKey(Exchange.Method, Exchange.Path, Exchange.Provider, Exchange.Endpoint) == Key)
		{
			Candidates.Add(&Exchange);
		}
	}
	if (Candidates.Num() == 0)
	{
		return nullptr;
	}
	// Runs recorded with this very input answer it first (a subreddit picker, a search box).
	if (Input.IsValid())
	{
		TArray<const FAshlarReplayExchange*> SameInput = Candidates.FilterByPredicate([&Input](const FAshlarReplayExchange* Exchange)
		{
			const TSharedPtr<FJsonValue> Recorded = Exchange->RequestInput.IsEmpty() ? nullptr : AshlarJson::ParseValue(Exchange->RequestInput);
			return Recorded.IsValid() && FJsonValue::CompareEqual(*Recorded, *Input);
		});
		if (SameInput.Num() > 0)
		{
			Key += TEXT(" ") + AshlarJson::Write(Input);
			Candidates = MoveTemp(SameInput);
		}
	}
	int32& Cursor = Cursors.FindOrAdd(Key);
	const FAshlarReplayExchange* Found = Candidates[FMath::Min(Cursor, Candidates.Num() - 1)];
	++Cursor;
	return Found;
}

void FAshlarReplayHttpTransport::Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback)
{
	Sent.Add(Request);
	FAshlarHttpResponse Response;
	double DelayMs = 0.0;
	float ExchangeSpeed = 1.f;
	if (const FAshlarReplayExchange* Exchange = Next(Request))
	{
		Response.Status = Exchange->Status;
		Response.Body = Exchange->Body;
		ExchangeSpeed = FMath::Max(0.05f, Exchange->Speed);
		DelayMs = Exchange->DelayMs;
	}
	else
	{
		Response.Status = 404;
		Response.Body = FString::Printf(TEXT("{\"code\":404,\"errorCode\":\"NOT_FOUND\",\"message\":\"Replay has no recording for %s %s\"}"),
			*Request.Verb, *PathOf(Request.Url).ReplaceCharWithEscapedChar());
	}
	// Schedule divides by it: this answer's delay and the client's next poll interval.
	PollSpeed = ExchangeSpeed;
	Schedule(static_cast<float>(DelayMs / 1000.0), [Callback = MoveTemp(Callback), Response]() { Callback(Response); });
}

void FAshlarReplayHttpTransport::Schedule(float DelaySeconds, TFunction<void()> Function)
{
	const float Delay = DelaySeconds / (Speed * PollSpeed);
	if (bImmediate || Delay <= 0.f)
	{
		Function();
		return;
	}
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Function = MoveTemp(Function)](float) mutable
	{
		Function();
		return false;
	}), Delay);
}

// ---------------------------------------------------------------------------------------------
// Recording transport

void FAshlarRecordingHttpTransport::Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback)
{
	FAshlarReplayExchange Exchange;
	Exchange.Method = Request.Verb;
	Exchange.Path = PathOf(Request.Url);
	if (const TSharedPtr<FJsonObject> Body = AshlarJson::ParseObject(Request.Body))
	{
		Body->TryGetStringField(TEXT("provider"), Exchange.Provider);
		Body->TryGetStringField(TEXT("endpoint"), Exchange.Endpoint);
		if (const TSharedPtr<FJsonValue> Input = Body->TryGetField(TEXT("input")))
		{
			Exchange.RequestInput = AshlarJson::Write(Input);
		}
	}
	const double Start = FPlatformTime::Seconds();
	TWeakPtr<TArray<FAshlarReplayExchange>> WeakLog = Exchanges;
	Inner->Send(Request, [WeakLog, Exchange, Start, Callback = MoveTemp(Callback)](const FAshlarHttpResponse& Response) mutable
	{
		if (const TSharedPtr<TArray<FAshlarReplayExchange>> Log = WeakLog.Pin())
		{
			Exchange.Status = Response.Status;
			Exchange.Body = Response.Body;
			Exchange.DelayMs = (FPlatformTime::Seconds() - Start) * 1000.0;
			Log->Add(MoveTemp(Exchange));
		}
		Callback(Response);
	});
}
