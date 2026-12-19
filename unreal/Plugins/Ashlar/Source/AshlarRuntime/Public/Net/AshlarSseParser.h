// Incremental Server-Sent Events parser (WHATWG HTML, "Interpreting an event stream").
//
// Bytes arrive in arbitrary chunks: a line, a CRLF pair or a multi-byte UTF-8 sequence may
// be split across two network reads. The parser buffers raw bytes and only decodes complete
// lines, and since a line terminator byte never occurs inside a UTF-8 sequence, every decoded
// line is whole. It performs no IO and is safe to drive from any single thread.
#pragma once

#include "CoreMinimal.h"

struct FAshlarSseEvent
{
	/** "event:" field, or "message" when absent. */
	FString Event;
	/** All "data:" lines of the event joined with '\n'. */
	FString Data;
	/** Last "id:" seen so far in the stream (it persists across events, per spec). */
	FString Id;
	/** "retry:" in milliseconds, when the event carried one. */
	TOptional<int32> RetryMs;
};

class ASHLARRUNTIME_API FAshlarSseParser
{
public:
	/** Consumes a chunk and appends every event it completes. */
	void Feed(TConstArrayView<uint8> Bytes, TArray<FAshlarSseEvent>& OutEvents);

	/**
	 * End of stream. A final line without terminator is processed and a pending event is
	 * dispatched even without its blank line, because real servers often omit it on close.
	 */
	void Finish(TArray<FAshlarSseEvent>& OutEvents);

	void Reset();

	int64 GetBytesConsumed() const { return BytesConsumed; }
	const FString& GetLastEventId() const { return LastEventId; }

private:
	void ProcessLine(const uint8* Line, int32 Length, TArray<FAshlarSseEvent>& OutEvents);
	void Dispatch(TArray<FAshlarSseEvent>& OutEvents);

	TArray<uint8> LineBuffer;
	FString DataBuffer;
	FString EventType;
	FString LastEventId;
	TOptional<int32> PendingRetry;
	int64 BytesConsumed = 0;
	bool bHasData = false;
	bool bSkipLeadingLineFeed = false;
	bool bAtStreamStart = true;
};
