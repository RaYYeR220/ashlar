#include "AshlarGalleryGameMode.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SAshlarGallery.h"
#include "Theme/AshlarStyle.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshlarDemo, Log, All);

namespace AshlarDemo
{
	/** Seconds to let a page settle (chart build-in is 0.4 s) before capturing it. */
	static constexpr float SettleSeconds = 2.5f;
	static constexpr float AfterShotSeconds = 0.6f;
}

AAshlarGalleryGameMode::AAshlarGalleryGameMode()
{
	DefaultPawnClass = nullptr;
}

void AAshlarGalleryGameMode::BeginPlay()
{
	Super::BeginPlay();

	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;
	}

	Viewport->bDisableWorldRendering = true;
	Gallery = SNew(SAshlarGallery);
	Viewport->AddViewportWidgetContent(Gallery.ToSharedRef(), 10);

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(Gallery);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(InputMode);
	}

	FString Directory;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshlarShots="), Directory))
	{
		StartShotSequence(Directory);
	}
}

void AAshlarGalleryGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ShotTicker.IsValid())
	{
		FTSTicker::RemoveTicker(ShotTicker);
	}
	if (Gallery.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Gallery.ToSharedRef());
		}
		Gallery.Reset();
	}
	Super::EndPlay(Reason);
}

void AAshlarGalleryGameMode::StartShotSequence(const FString& Directory)
{
	ShotDirectory = FPaths::ConvertRelativePathToFull(Directory);
	IFileManager::Get().MakeDirectory(*ShotDirectory, true);

	FString PageList, ThemeList;
	TArray<FString> PageNames, ThemeNames;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshlarPages="), PageList, false))
	{
		PageList.ParseIntoArray(PageNames, TEXT(","));
	}
	else
	{
		for (int32 Index = 0; Index < Gallery->GetPageCount(); ++Index)
		{
			PageNames.Add(Gallery->GetPageName(Index).Replace(TEXT(" "), TEXT("")));
		}
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("AshlarThemes="), ThemeList, false))
	{
		ThemeList.ParseIntoArray(ThemeNames, TEXT(","));
	}
	else
	{
		ThemeNames = { TEXT("light"), TEXT("dark") };
	}

	for (const FString& Theme : ThemeNames)
	{
		for (const FString& PageName : PageNames)
		{
			Shots.Add({ PageName, Theme });
		}
	}

	bShowcase = !FParse::Param(FCommandLine::Get(), TEXT("AshlarResting"));
	// Screenshots show the pinned showcase states only, not whatever the real cursor happens to hover.
	Gallery->SetVisibility(EVisibility::HitTestInvisible);
	UE_LOG(LogAshlarDemo, Display, TEXT("Capturing %d screenshots to %s"), Shots.Num(), *ShotDirectory);
	ShotTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &AAshlarGalleryGameMode::TickShots));
}

bool AAshlarGalleryGameMode::TickShots(float DeltaTime)
{
	if (!Gallery.IsValid())
	{
		return false;
	}

	if (ShotIndex >= Shots.Num())
	{
		ShotClock += DeltaTime;
		if (ShotClock > AshlarDemo::AfterShotSeconds)
		{
			UE_LOG(LogAshlarDemo, Display, TEXT("Screenshots done."));
			FPlatformMisc::RequestExit(false, TEXT("AshlarShots"));
			return false;
		}
		return true;
	}

	const FShot& Shot = Shots[ShotIndex];
	if (ShotClock == 0.f && !bShotRequested)
	{
		FAshlarStyle::SetTheme(Shot.Theme.Equals(TEXT("dark"), ESearchCase::IgnoreCase) ? EAshlarTheme::Dark : EAshlarTheme::Light);
		Gallery->SetShowcase(false);
		if (!Gallery->SetPage(Shot.Page))
		{
			UE_LOG(LogAshlarDemo, Warning, TEXT("Unknown gallery page '%s'"), *Shot.Page);
		}
		bShowcaseApplied = false;
	}

	ShotClock += DeltaTime;
	if (!bShowcaseApplied && ShotClock >= 0.5f)
	{
		// Interactive states (tooltip, open menu, focus) once the layout has settled.
		Gallery->SetShowcase(bShowcase);
		bShowcaseApplied = true;
	}
	if (!bShotRequested && ShotClock >= AshlarDemo::SettleSeconds)
	{
		const FString File = ShotDirectory / FString::Printf(TEXT("%s-%s.png"), *Shot.Page.ToLower().Replace(TEXT("@"), TEXT("-stream")), *Shot.Theme.ToLower());
		FScreenshotRequest::RequestScreenshot(File, true, false);
		UE_LOG(LogAshlarDemo, Display, TEXT("Screenshot %s"), *File);
		bShotRequested = true;
	}
	else if (bShotRequested && ShotClock >= AshlarDemo::SettleSeconds + AshlarDemo::AfterShotSeconds)
	{
		bShotRequested = false;
		ShotClock = 0.f;
		++ShotIndex;
	}
	return true;
}
