// Console commands for driving the gallery by hand or from -ExecCmds.
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/AshlarChatClient.h"
#include "SAshlarGallery.h"
#include "Theme/AshlarStyle.h"

static FAutoConsoleCommand GAshlarPageCommand(
	TEXT("Ashlar.Page"),
	TEXT("Shows a gallery page by index or name: Ashlar.Page charts"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (const TSharedPtr<SAshlarGallery> Gallery = SAshlarGallery::Get(); Gallery.IsValid() && Args.Num() > 0)
		{
			Gallery->SetPage(FString::Join(Args, TEXT(" ")));
		}
	}));

static FAutoConsoleCommand GAshlarThemeCommand(
	TEXT("Ashlar.Theme"),
	TEXT("Switches the theme: Ashlar.Theme light|dark|toggle"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const FString Mode = Args.Num() > 0 ? Args[0].ToLower() : TEXT("toggle");
		if (Mode == TEXT("dark")) FAshlarStyle::SetTheme(EAshlarTheme::Dark);
		else if (Mode == TEXT("light")) FAshlarStyle::SetTheme(EAshlarTheme::Light);
		else FAshlarStyle::ToggleTheme();
	}));

static FAutoConsoleCommand GAshlarShowcaseCommand(
	TEXT("Ashlar.Showcase"),
	TEXT("Shows interactive states on the current gallery page: Ashlar.Showcase 1|0"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (const TSharedPtr<SAshlarGallery> Gallery = SAshlarGallery::Get())
		{
			Gallery->SetShowcase(Args.Num() == 0 || Args[0] != TEXT("0"));
		}
	}));

static FAutoConsoleCommand GAshlarReplayCommand(
	TEXT("Ashlar.Replay"),
	TEXT("Replays the chart build-in animations on the gallery."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (const TSharedPtr<SAshlarGallery> Gallery = SAshlarGallery::Get())
		{
			Gallery->ReplayAnimations();
		}
	}));

// Live streaming check against any OpenAI-compatible endpoint:
//   Ashlar.ChatSmoke <base-url> <api-key-env-var> <model> [max-tokens]
// Logs time to first token, delta count, finish reason and usage. With -AshlarSmokeExit on the
// command line the process quits when the stream ends.
static TSharedPtr<FAshlarChatStream, ESPMode::ThreadSafe> GAshlarSmokeStream;

static FAutoConsoleCommand GAshlarChatSmokeCommand(
	TEXT("Ashlar.ChatSmoke"),
	TEXT("Streams one short completion: Ashlar.ChatSmoke <base-url> <api-key-env-var> <model> [max-tokens]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogTemp, Warning, TEXT("Usage: Ashlar.ChatSmoke <base-url> <api-key-env-var> <model> [max-tokens]"));
			return;
		}
		FAshlarChatClient::FConfig Config;
		Config.BaseUrl = Args[0];
		Config.ApiKey = FPlatformMisc::GetEnvironmentVariable(*Args[1]);
		Config.DefaultModel = Args[2];
		Config.ActivityTimeoutSeconds = 30.f;
		Config.TotalTimeoutSeconds = 90.f;
		if (Config.ApiKey.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("ChatSmoke: environment variable %s is empty."), *Args[1]);
		}

		FAshlarChatRequest Request;
		Request.MaxTokens = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : 120;
		Request.Temperature = 0.2f;
		Request.Messages = {
			FAshlarChatMessage::System(TEXT("Reply in plain markdown.")),
			FAshlarChatMessage::User(TEXT("List three facts about Unreal Engine Slate as short bullet points, include one word in **bold** and one non-ASCII character such as \u00e9.")),
		};

		const TSharedRef<int32> Deltas = MakeShared<int32>(0);
		FAshlarChatCallbacks Callbacks;
		Callbacks.OnDelta.BindLambda([Deltas](const FString&) { ++(*Deltas); });
		Callbacks.OnCompleted.BindLambda([Deltas](const FAshlarChatResult& Result)
		{
			UE_LOG(LogTemp, Display, TEXT("ChatSmoke: outcome=%s http=%d deltas=%d ttft=%.2fs total=%.2fs finish=%s chars=%d usage=%d/%d"),
				LexToString(Result.Outcome), Result.HttpStatus, *Deltas, Result.TimeToFirstTokenSeconds, Result.ElapsedSeconds,
				*Result.FinishReason, Result.Content.Len(),
				Result.Usage.IsSet() ? Result.Usage->PromptTokens : -1, Result.Usage.IsSet() ? Result.Usage->CompletionTokens : -1);
			if (!Result.ErrorMessage.IsEmpty())
			{
				UE_LOG(LogTemp, Display, TEXT("ChatSmoke: error=%s"), *Result.ErrorMessage);
			}
			UE_LOG(LogTemp, Display, TEXT("ChatSmoke: content=%s"), *Result.Content.Replace(TEXT("\n"), TEXT(" | ")));
			GAshlarSmokeStream.Reset();
			if (FParse::Param(FCommandLine::Get(), TEXT("AshlarSmokeExit")))
			{
				FPlatformMisc::RequestExit(false, TEXT("AshlarChatSmoke"));
			}
		});
		GAshlarSmokeStream = FAshlarChatClient(Config).Stream(Request, MoveTemp(Callbacks));
	}));
