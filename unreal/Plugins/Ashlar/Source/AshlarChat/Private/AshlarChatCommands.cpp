// Console commands that drive the last chat panel, for scripted captures and demos:
//   Ashlar.Ask <prompt>                  sends a prompt
//   Ashlar.Capture <file> <prompt>       sends a prompt and, when the answer is done, saves it as
//                                        a replay (relative files go to the replay directory);
//                                        with -AshlarCaptureExit on the command line, quits after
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
			const TSharedRef<FJsonObject> Replay = Conversation->ExportReplay(Turn);
			Replay->SetStringField(TEXT("id"), Id);
			const bool bSaved = Finished->Status == EAshlarTurnStatus::Done
				&& FFileHelper::SaveStringToFile(AshlarJson::WritePretty(Replay), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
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
