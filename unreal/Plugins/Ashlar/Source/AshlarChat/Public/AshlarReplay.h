// Recorded model streams. A replay holds one assistant turn exactly as it streamed: the
// model's own chunks with their arrival times (from sending the request), the tool rounds it ran
// before writing UI, and the HTTP exchanges of the Monid runs its program made. Played back, the
// surface receives the same chunks at the same pace, so a replay is byte-identical to the live
// stream. Files: AshlarDemo/Replays/*.json (format in its README).
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Net/AshlarChatClient.h"
#include "Net/AshlarHttpTransport.h"

struct FAshlarReplayToolRound
{
	/** Milliseconds from the start of the turn until the round's results were ready. */
	double AtMs = 0.0;
	TArray<FAshlarToolCall> Calls;
	/** One result per call: the JSON text the model read. */
	TArray<FString> Results;
	/** One line per call, as the step list showed it. */
	TArray<FString> Summaries;
};

/** A recorded HTTP exchange with Monid (a run, a poll, a discover). */
struct FAshlarReplayExchange
{
	FString Method;
	/** Path and query, e.g. /v1/run or /v1/runs/01J.... */
	FString Path;
	/** For runs: the provider and endpoint in the request body. */
	FString Provider;
	FString Endpoint;
	int32 Status = 200;
	FString Body;
	double DelayMs = 0.0;
	/** For runs: the `input` that was sent (JSON); runs with the same input are answered by it first. */
	FString RequestInput;
	/** The record's monidPlaybackSpeed: this exchange and the poll that follows it play that much faster. */
	float Speed = 1.f;
};

struct ASHLARCHAT_API FAshlarReplayRecord
{
	FString Id;
	/** File it was read from (empty when built in memory). */
	FString File;
	/** The user message that was sent. */
	FString User;
	/** Library profile id ("chat", "playground", "unreal", "editor"). */
	FString Library;
	FString Model;
	/** The replay this one answers (a follow-up after an action in that answer); empty for a first turn. */
	FString After;
	/** Suggestion chip order (lower first); negative hides the replay from the chips. */
	int32 Order = 100;
	/** Where the Monid responses came from ("live" when recorded, "sample" when written from the API reference). */
	FString MonidSource;
	/**
	 * Playback speed of this replay, multiplied with the player's speed (1: as recorded). The
	 * recorded times stay untouched; a slower replay leaves time to interact while it streams.
	 */
	float PlaybackSpeed = 1.f;
	/** monidPlaybackSpeed: how much faster than recorded its Monid exchanges and polls play (a long async run). */
	float MonidPlaybackSpeed = 1.f;

	TArray<FString> Chunks;
	TArray<double> DeltaTimesMs;
	double TtftMs = 0.0;
	double TotalMs = 0.0;
	TArray<FAshlarReplayToolRound> ToolRounds;
	TArray<FAshlarReplayExchange> Monid;

	/** The answer text (chunks joined). */
	FString Program() const;

	static TOptional<FAshlarReplayRecord> FromJson(const TSharedPtr<FJsonObject>& Json, FString* OutError = nullptr);
	static TOptional<FAshlarReplayRecord> Load(const FString& Path, FString* OutError = nullptr);
	/** The file format (the fields above, plus whatever `Extra` holds). */
	TSharedRef<FJsonObject> ToJson() const;
	/** Unknown fields read from the file (kept on export). */
	TSharedPtr<FJsonObject> Extra;
};

class ASHLARCHAT_API FAshlarReplayLibrary
{
public:
	/** Reads every *.json in the directory (files that are not replays are skipped). */
	int32 LoadDirectory(const FString& Directory);
	void Add(FAshlarReplayRecord Record);
	const TArray<FAshlarReplayRecord>& GetRecords() const { return Records; }
	const FAshlarReplayRecord* FindById(const FString& Id) const;

	/**
	 * The replay that answers `UserText`: a follow-up of `PreviousId` with the same message first,
	 * then an exact (normalized) match, then the closest by shared words. Null below `MinScore`.
	 * `Libraries` limits the search (empty: all).
	 */
	const FAshlarReplayRecord* Match(const FString& UserText, const FString& PreviousId, const TArray<FString>& Libraries,
		float MinScore = 0.34f, float* OutScore = nullptr) const;

	/** First-turn prompts to offer as chips (and follow-ups of `PreviousId` first). */
	TArray<const FAshlarReplayRecord*> Suggestions(const TArray<FString>& Libraries, const FString& PreviousId, int32 Max) const;

	/** Every recorded Monid exchange, for the replay transport. */
	TArray<FAshlarReplayExchange> AllExchanges() const;

	static FString Normalize(const FString& Text);
	/** Shared-word similarity in [0, 1] (Dice coefficient over normalized words). */
	static float Similarity(const FString& A, const FString& B);

private:
	TArray<FAshlarReplayRecord> Records;
};

DECLARE_DELEGATE_OneParam(FOnAshlarReplayToolRound, const FAshlarReplayToolRound& /*Round*/);
DECLARE_DELEGATE_OneParam(FOnAshlarReplayDelta, const FString& /*Chunk*/);

/**
 * Plays one record on the recorded clock: each tool round at its AtMs, each chunk at its
 * DeltaTimesMs (divided by the speed times the record's PlaybackSpeed), then OnFinished. Drives itself from the core ticker,
 * or from Advance() when bManualClock is set (tests).
 */
class ASHLARCHAT_API FAshlarReplayPlayer : public TSharedFromThis<FAshlarReplayPlayer>
{
public:
	FOnAshlarReplayToolRound OnToolRound;
	FOnAshlarReplayDelta OnDelta;
	FSimpleDelegate OnFinished;

	~FAshlarReplayPlayer();

	void Start(const FAshlarReplayRecord& InRecord, float InSpeed, bool bManualClock = false);
	void Cancel();
	bool IsPlaying() const { return bPlaying; }
	/** Moves the clock forward and emits everything now due. */
	void Advance(double Seconds);
	double GetElapsedMs() const { return ElapsedMs; }

private:
	bool Tick(float DeltaTime);
	void Finish();

	FAshlarReplayRecord Record;
	float Speed = 1.f;
	double ElapsedMs = 0.0;
	int32 NextChunk = 0;
	int32 NextRound = 0;
	bool bPlaying = false;
	FTSTicker::FDelegateHandle Ticker;
};

/**
 * A transport that answers Monid requests from recorded exchanges, after the recorded delay:
 * runs by provider and endpoint, polls by run id, discover by path, in recording order.
 * A request with no recording gets a 404 that says so.
 */
class ASHLARCHAT_API FAshlarReplayHttpTransport final : public IAshlarHttpTransport, public TSharedFromThis<FAshlarReplayHttpTransport>
{
public:
	explicit FAshlarReplayHttpTransport(TArray<FAshlarReplayExchange> InExchanges, float InSpeed = 1.f, bool bInImmediate = false);

	virtual void Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback) override;
	virtual void Schedule(float DelaySeconds, TFunction<void()> Function) override;

	const TArray<FAshlarHttpRequest>& GetSent() const { return Sent; }

private:
	const FAshlarReplayExchange* Next(const FAshlarHttpRequest& Request);

	TArray<FAshlarReplayExchange> Exchanges;
	TMap<FString, int32> Cursors;
	TArray<FAshlarHttpRequest> Sent;
	float Speed = 1.f;
	/** Speed of the exchange answered last: the client's next poll waits that much less. */
	float PollSpeed = 1.f;
	bool bImmediate = false;
};

/** Wraps a transport and keeps every exchange, so a live session can be saved as a replay. */
class ASHLARCHAT_API FAshlarRecordingHttpTransport final : public IAshlarHttpTransport
{
public:
	explicit FAshlarRecordingHttpTransport(TSharedRef<IAshlarHttpTransport> InInner) : Inner(MoveTemp(InInner)) {}

	virtual void Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback) override;
	virtual void Schedule(float DelaySeconds, TFunction<void()> Function) override { Inner->Schedule(DelaySeconds, MoveTemp(Function)); }

	const TArray<FAshlarReplayExchange>& GetExchanges() const { return *Exchanges; }

private:
	TSharedRef<IAshlarHttpTransport> Inner;
	TSharedRef<TArray<FAshlarReplayExchange>> Exchanges = MakeShared<TArray<FAshlarReplayExchange>>();
};
