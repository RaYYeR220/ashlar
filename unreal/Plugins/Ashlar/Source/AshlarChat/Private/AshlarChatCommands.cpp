// Console commands that drive the last chat panel, for scripted captures and demos:
//   Ashlar.Ask <prompt>                  sends a prompt
//   Ashlar.Capture <file> <prompt>       sends a prompt and, when the answer is done, saves it as
//                                        a replay (relative files go to the replay directory);
//                                        with -AshlarCaptureExit on the command line, quits after
//   Ashlar.CaptureSave [exit]            saves the last capture again once its Monid runs have
//                                        finished, with every run made since (queries that ran
//                                        after the stream, options picked, buttons pressed); with
//                                        exit, quits after saving
//   Ashlar.Pick <value|label|#index>     picks an option in the first Select of the latest answer
//   Ashlar.Transcript                    saves the transcript JSON
#include "AshlarChat.h"
#include "AshlarConversation.h"
#include "AshlarSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "SAshlarChatPanel.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"

namespace
{
	FString ReplayPath(const FString& File)
	{
		if (!FPaths::IsRelative(File))
		{
			return File;
		}
		const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
		const FString Directory = FPaths::IsRelative(Settings->ReplayDirectory) ? FPaths::ProjectDir() / Settings->ReplayDirectory : Settings->ReplayDirectory;
		return Directory / (File.EndsWith(TEXT(".json")) ? File : File + TEXT(".json"));
	}

	/** The turn Ashlar.Capture saved last, for Ashlar.CaptureSave. */
	struct FLastCapture
	{
		TWeakPtr<FAshlarConversation> Conversation;
		int32 Turn = INDEX_NONE;
		FString Path;
		FString Id;
	};

	FLastCapture& LastCapture()
	{
		static FLastCapture Instance;
		return Instance;
	}

	bool SaveCapture(const FAshlarConversation& Conversation, int32 Turn, const FString& Path, const FString& Id)
	{
		const TSharedRef<FJsonObject> Replay = Conversation.ExportReplay(Turn);
		Replay->SetStringField(TEXT("id"), Id);
		return FFileHelper::SaveStringToFile(AshlarJson::WritePretty(Replay), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
}

static FAutoConsoleCommand GAshlarAskCommand(
	TEXT("Ashlar.Ask"),
	TEXT("Sends a prompt to the chat panel: Ashlar.Ask <prompt>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel())
		{
			Panel->Submit(FString::Join(Args, TEXT(" ")));
		}
		else
		{
			UE_LOG(LogAshlarChat, Warning, TEXT("Ashlar.Ask: no chat panel is open"));
		}
	}));

static FAutoConsoleCommand GAshlarCaptureCommand(
	TEXT("Ashlar.Capture"),
	TEXT("Sends a prompt and saves the answer as a replay: Ashlar.Capture <file> <prompt>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel();
		if (!Panel.IsValid() || Args.Num() < 2)
		{
			UE_LOG(LogAshlarChat, Warning, TEXT("Usage: Ashlar.Capture <file> <prompt> (with a chat panel open)"));
			return;
		}
		const TSharedPtr<FAshlarConversation> Conversation = Panel->GetConversation();
		const FString Path = ReplayPath(Args[0]);
		const FString Id = FPaths::GetBaseFilename(Path);
		const TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
		*Handle = Conversation->OnTurnFinished.AddLambda([Conversation, Path, Id, Handle](int32 Turn)
		{
			const FAshlarTurn* Finished = Conversation->GetTurn(Turn);
			if (!Finished || Finished->bUser)
			{
				return;
			}
			const bool bSaved = Finished->Status == EAshlarTurnStatus::Done && SaveCapture(*Conversation, Turn, Path, Id);
			if (bSaved)
			{
				LastCapture() = { Conversation, Turn, Path, Id };
			}
			UE_LOG(LogAshlarChat, Display, TEXT("Ashlar.Capture: %s %s (%d chunks, %d tool rounds, %s)"), bSaved ? TEXT("saved") : TEXT("NOT saved"),
				*Path, Finished->Chunks.Num(), Finished->Rounds.Num(), *Finished->FailureMessage);
			Conversation->OnTurnFinished.Remove(*Handle);
			if (FParse::Param(FCommandLine::Get(), TEXT("AshlarCaptureExit")))
			{
				FPlatformMisc::RequestExit(false, TEXT("AshlarCapture"));
			}
		});
		TArray<FString> Prompt(Args);
		Prompt.RemoveAt(0);
		Panel->Submit(FString::Join(Prompt, TEXT(" ")));
	}));

static FAutoConsoleCommand GAshlarCaptureSaveCommand(
	TEXT("Ashlar.CaptureSave"),
	TEXT("Saves the last capture again once its Monid runs have finished: Ashlar.CaptureSave [exit]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const FLastCapture Capture = LastCapture();
		if (!Capture.Conversation.IsValid())
		{
			UE_LOG(LogAshlarChat, Warning, TEXT("Ashlar.CaptureSave: nothing captured yet (Ashlar.Capture first)"));
			return;
		}
		const bool bExit = Args.Contains(TEXT("exit"));
		const double Start = FPlatformTime::Seconds();
		// Waits for runs still in flight (an async 3D model polls for a minute or more), at most 5 minutes.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Capture, bExit, Start](float)
		{
			const TSharedPtr<FAshlarConversation> Conversation = Capture.Conversation.Pin();
			const bool bWaiting = Conversation.IsValid() && Conversation->GetMonidRunsInFlight() > 0 && FPlatformTime::Seconds() - Start < 300.0;
			if (bWaiting)
			{
				return true;
			}
			const bool bSaved = Conversation.IsValid() && SaveCapture(*Conversation, Capture.Turn, Capture.Path, Capture.Id);
			const TArray<TSharedPtr<FJsonValue>>* Exchanges = nullptr;
			const int32 Count = Conversation.IsValid() && Conversation->ExportReplay(Capture.Turn)->TryGetArrayField(TEXT("monid"), Exchanges) ? Exchanges->Num() : 0;
			UE_LOG(LogAshlarChat, Display, TEXT("Ashlar.CaptureSave: %s %s (%d Monid exchanges)"), bSaved ? TEXT("saved") : TEXT("NOT saved"), *Capture.Path, Count);
			if (bExit)
			{
				FPlatformMisc::RequestExit(false, TEXT("AshlarCaptureSave"));
			}
			return false;
		}), 0.5f);
	}));

static FAutoConsoleCommand GAshlarPickCommand(
	TEXT("Ashlar.Pick"),
	TEXT("Picks an option in the first Select of the latest answer: Ashlar.Pick <value|label|#index>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel();
		const FString Choice = FString::Join(Args, TEXT(" "));
		const bool bPicked = Panel.IsValid() && !Choice.IsEmpty() && Panel->PickOption(Choice);
		UE_LOG(LogAshlarChat, Display, TEXT("Ashlar.Pick %s: %s"), *Choice, bPicked ? TEXT("picked") : TEXT("no such option"));
	}));

static FAutoConsoleCommand GAshlarTranscriptCommand(
	TEXT("Ashlar.Transcript"),
	TEXT("Saves the chat panel's transcript as JSON under Saved/Ashlar/Transcripts"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel())
		{
			Panel->ExportTranscript();
		}
	}));
