// Console commands of the workshop's demo director (also usable from -ExecCmds).
#include "AshlarAssistantGameMode.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshlarDirector, Log, All);

namespace AshlarDirector
{
	static AAshlarAssistantGameMode* Mode(UWorld* World)
	{
		AAshlarAssistantGameMode* Found = World ? World->GetAuthGameMode<AAshlarAssistantGameMode>() : nullptr;
		if (!Found)
		{
			UE_LOG(LogAshlarDirector, Warning, TEXT("The director needs the workshop game mode (AshlarAssistantGameMode)."));
		}
		return Found;
	}

	static float Number(const TArray<FString>& Args, int32 Index, float Default)
	{
		return Args.IsValidIndex(Index) ? FCString::Atof(*Args[Index]) : Default;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoPlay(
	TEXT("Ashlar.Demo.Play"),
	TEXT("Plays a recorded answer in the chat and on the stage screen: Ashlar.Demo.Play <replay-id> [speed]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World); Mode && Args.Num() > 0)
		{
			Mode->PlayReplay(Args[0], AshlarDirector::Number(Args, 1, 1.f));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoCamera(
	TEXT("Ashlar.Demo.Camera"),
	TEXT("Moves the camera to a named shot: Ashlar.Demo.Camera <shot> [seconds] (0 cuts)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World); Mode && Args.Num() > 0)
		{
			Mode->Camera(Args[0], AshlarDirector::Number(Args, 1, 2.f));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoPress(
	TEXT("Ashlar.Demo.Press"),
	TEXT("Presses a button of the latest answer (chat and stage): Ashlar.Demo.Press <label>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World); Mode && Args.Num() > 0)
		{
			Mode->Press(FString::Join(Args, TEXT(" ")));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoHud(
	TEXT("Ashlar.Demo.Hud"),
	TEXT("Slides the chat panel in or out: Ashlar.Demo.Hud show|hide|toggle [seconds]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World))
		{
			const FString What = Args.Num() > 0 ? Args[0].ToLower() : TEXT("toggle");
			const bool bShow = What == TEXT("show") || (What == TEXT("toggle") && !Mode->IsHudShown());
			Mode->SetHudShown(bShow, AshlarDirector::Number(Args, 1, 0.6f));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoRun(
	TEXT("Ashlar.Demo.Run"),
	TEXT("Runs a director sequence: Ashlar.Demo.Run hero|lantern|game|wide|studio"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World); Mode && Args.Num() > 0)
		{
			Mode->RunSequence(Args[0]);
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoReset(
	TEXT("Ashlar.Demo.Reset"),
	TEXT("A fresh conversation, an idle stage screen and empty placement spots."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World))
		{
			Mode->ResetStage();
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshlarDemoShots(
	TEXT("Ashlar.Demo.Shots"),
	TEXT("Lists the level's camera shots and the director's sequences."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		if (AAshlarAssistantGameMode* Mode = AshlarDirector::Mode(World))
		{
			UE_LOG(LogAshlarDirector, Display, TEXT("Shots: %s"), *FString::Join(Mode->GetShotNames(), TEXT(", ")));
			UE_LOG(LogAshlarDirector, Display, TEXT("Sequences: %s"), *FString::Join(AAshlarAssistantGameMode::GetSequenceNames(), TEXT(", ")));
		}
	}));
