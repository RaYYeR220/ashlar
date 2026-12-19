// Console commands for driving the gallery by hand or from -ExecCmds.
#include "HAL/IConsoleManager.h"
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
