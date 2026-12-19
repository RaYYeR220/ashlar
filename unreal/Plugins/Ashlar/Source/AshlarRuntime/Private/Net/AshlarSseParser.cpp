#include "Net/AshlarSseParser.h"

#include "Containers/StringConv.h"

namespace AshlarSse
{
	static constexpr uint8 Cr = '\r';
	static constexpr uint8 Lf = '\n';

	static FString DecodeUtf8(const uint8* Bytes, int32 Length)
	{
		if (Length <= 0)
		{
			return FString();
		}
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes), Length);
		return FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	}
}

void FAshlarSseParser::Feed(TConstArrayView<uint8> Bytes, TArray<FAshlarSseEvent>& OutEvents)
{
	using namespace AshlarSse;

	const uint8* Cursor = Bytes.GetData();
	const uint8* const End = Cursor + Bytes.Num();
	BytesConsumed += Bytes.Num();

	// The stream may start with a UTF-8 byte order mark, which is not part of the first line.
	if (bAtStreamStart && Cursor != End)
	{
		static constexpr uint8 Bom[] = { 0xEF, 0xBB, 0xBF };
		while (Cursor != End && LineBuffer.Num() < 3 && *Cursor == Bom[LineBuffer.Num()])
		{
			LineBuffer.Add(*Cursor++);
		}
		if (LineBuffer.Num() == 3)
		{
			LineBuffer.Reset();
			bAtStreamStart = false;
		}
		else if (Cursor != End)
		{
			// Not a BOM after all: the bytes we held are ordinary line content.
			bAtStreamStart = false;
		}
	}

	while (Cursor != End)
	{
		// A CR at the end of the previous chunk may be the first half of a CRLF pair.
		if (bSkipLeadingLineFeed)
		{
			bSkipLeadingLineFeed = false;
			if (*Cursor == Lf)
			{
				++Cursor;
				continue;
			}
		}

		const uint8* LineEnd = Cursor;
		while (LineEnd != End && *LineEnd != Cr && *LineEnd != Lf)
		{
			++LineEnd;
		}

		if (LineEnd == End)
		{
			LineBuffer.Append(Cursor, static_cast<int32>(LineEnd - Cursor));
			break;
		}

		if (LineBuffer.Num() > 0)
		{
			LineBuffer.Append(Cursor, static_cast<int32>(LineEnd - Cursor));
			ProcessLine(LineBuffer.GetData(), LineBuffer.Num(), OutEvents);
			LineBuffer.Reset();
		}
		else
		{
			ProcessLine(Cursor, static_cast<int32>(LineEnd - Cursor), OutEvents);
		}

		if (*LineEnd == Cr)
		{
			if (LineEnd + 1 == End)
			{
				bSkipLeadingLineFeed = true;
				Cursor = End;
				break;
			}
			if (LineEnd[1] == Lf)
			{
				++LineEnd;
			}
		}
		Cursor = LineEnd + 1;
	}
}

void FAshlarSseParser::Finish(TArray<FAshlarSseEvent>& OutEvents)
{
	if (LineBuffer.Num() > 0)
	{
		ProcessLine(LineBuffer.GetData(), LineBuffer.Num(), OutEvents);
		LineBuffer.Reset();
	}
	Dispatch(OutEvents);
	bSkipLeadingLineFeed = false;
}

void FAshlarSseParser::Reset()
{
	*this = FAshlarSseParser();
}

void FAshlarSseParser::ProcessLine(const uint8* Line, int32 Length, TArray<FAshlarSseEvent>& OutEvents)
{
	if (Length == 0)
	{
		Dispatch(OutEvents);
		return;
	}

	// Comment line, used by servers as a keep-alive (": ping").
	if (Line[0] == ':')
	{
		return;
	}

	int32 Colon = 0;
	while (Colon < Length && Line[Colon] != ':')
	{
		++Colon;
	}

	const FString Field = AshlarSse::DecodeUtf8(Line, Colon);
	FString Value;
	if (Colon < Length)
	{
		int32 ValueStart = Colon + 1;
		if (ValueStart < Length && Line[ValueStart] == ' ')
		{
			++ValueStart;
		}
		Value = AshlarSse::DecodeUtf8(Line + ValueStart, Length - ValueStart);
	}

	if (Field == TEXT("data"))
	{
		if (bHasData)
		{
			DataBuffer.AppendChar(TEXT('\n'));
		}
		DataBuffer.Append(Value);
		bHasData = true;
	}
	else if (Field == TEXT("event"))
	{
		EventType = MoveTemp(Value);
	}
	else if (Field == TEXT("id"))
	{
		LastEventId = MoveTemp(Value);
	}
	else if (Field == TEXT("retry"))
	{
		if (!Value.IsEmpty() && Value.IsNumeric() && !Value.Contains(TEXT(".")) && !Value.StartsWith(TEXT("-")))
		{
			PendingRetry = FCString::Atoi(*Value);
		}
	}
	// Unknown fields are ignored, per spec.
}

void FAshlarSseParser::Dispatch(TArray<FAshlarSseEvent>& OutEvents)
{
	if (bHasData)
	{
		FAshlarSseEvent& Event = OutEvents.AddDefaulted_GetRef();
		Event.Event = EventType.IsEmpty() ? FString(TEXT("message")) : EventType;
		Event.Data = MoveTemp(DataBuffer);
		Event.Id = LastEventId;
		Event.RetryMs = PendingRetry;
	}
	DataBuffer.Reset();
	EventType.Reset();
	PendingRetry.Reset();
	bHasData = false;
}
