#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "Containers/Ticker.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarSurface;
class STextBlock;

/**
 * A gallery page that streams one OpenUI Lang program into an SAshlarSurface at a model-like
 * rate (about 70 tokens a second), with a replay button and live reconcile counters.
 */
class SAshlarStreamPage : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarStreamPage) : _Library(EAshlarLibrary::Chat) {}
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, ProgramFile)
		SLATE_ARGUMENT(EAshlarLibrary, Library)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SAshlarStreamPage() override;

	/** Streams the program from the start. */
	void Replay();
	/** Shows the program streamed up to `Fraction` (0-1) and holds there; 1 ends the stream. */
	void ShowAt(float Fraction);
	void SetScrollOffset(float Offset);

private:
	bool TickStream(float DeltaTime);
	void UpdateStatus();

	FString Program;
	TArray<FString> Chunks;
	int32 NextChunk = 0;
	double Budget = 0.0;
	TSharedPtr<SAshlarSurface> Surface;
	TSharedPtr<STextBlock> Status;
	FTSTicker::FDelegateHandle Ticker;
	bool bRunning = false;
};
