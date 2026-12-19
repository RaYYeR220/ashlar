#include "AshlarAssistantGameMode.h"

#include "AshlarConversation.h"
#include "AshlarModelActor.h"
#include "AshlarMonidTools.h"
#include "AshlarSettings.h"
#include "AshlarUnrealLibrary.h"
#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SAshlarChatPanel.h"
#include "Theme/AshlarStyle.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "AshlarAssistant"

DEFINE_LOG_CATEGORY_STATIC(LogAshlarAssistant, Log, All);

namespace AshlarAssistant
{
	/** Where the first prop lands, and how the camera frames it (the chat covers the right half). */
	static const FVector Stage(300.0, 0.0, 0.0);

	static FString PlayerTenant()
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("Ashlar") / TEXT("player-tenant.txt");
		FString Id;
		if (!FFileHelper::LoadFileToString(Id, *Path) || Id.TrimStartAndEnd().IsEmpty())
		{
			Id = TEXT("player-") + FGuid::NewGuid().ToString(EGuidFormats::Base36Encoded).Left(12).ToLower();
			FFileHelper::SaveStringToFile(Id, *Path);
		}
		return Id.TrimStartAndEnd();
	}

	static TArray<FString> Script(const FString& Name)
	{
		if (Name == TEXT("monid"))
		{
			return { TEXT("ask:What is r/unrealengine talking about this week? Show the top posts from the free Monid Reddit API in a table with a subreddit picker and a bar chart of their scores"), TEXT("idle"), TEXT("wait:5"), TEXT("scroll"), TEXT("wait:0.5"), TEXT("shot:chat-monid") };
		}
		if (Name == TEXT("model"))
		{
			return { TEXT("ask:Generate a 3D lantern prop for my level with Monid text-to-3D: a prompt field and a Generate button then a 3D preview of the model and a Place in level button"), TEXT("idle"), TEXT("wait:1.5"), TEXT("press:Generate"),
				TEXT("wait:9"), TEXT("press:Place"), TEXT("wait:4"), TEXT("shot:model-preview") };
		}
		if (Name == TEXT("news"))
		{
			return { TEXT("ask:Use the free TinyFish web search on Monid to find recent Unreal Engine 5.8 news and show the results as a list with a link for each"), TEXT("idle"), TEXT("wait:6"), TEXT("scroll"), TEXT("wait:0.5"), TEXT("shot:chat-failover") };
		}
		return {};
	}
}

AAshlarAssistantGameMode::AAshlarAssistantGameMode()
{
	DefaultPawnClass = nullptr;
}

void AAshlarAssistantGameMode::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;
	}

	// A fixed camera on the stage, framed so the props stand left of the chat.
	CameraLocation = AshlarAssistant::Stage + FVector(-520.0, 170.0, 210.0);
	const FVector LookAt = AshlarAssistant::Stage + FVector(0.0, 170.0, 70.0);
	CameraRotation = (LookAt - CameraLocation).Rotation();
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(CameraLocation, CameraRotation);
	APlayerController* PC = World->GetFirstPlayerController();
	if (PC && Camera)
	{
		PC->SetViewTarget(Camera);
	}

	// The conversation: openui-chat + ModelPreview/@PlaceInWorld, Monid's tools, the settings' provider.
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	const TSharedRef<FAshlarReplayLibrary> Replays = MakeShared<FAshlarReplayLibrary>();
	Replays->LoadDirectory(FPaths::IsRelative(Settings->ReplayDirectory) ? FPaths::ProjectDir() / Settings->ReplayDirectory : Settings->ReplayDirectory);
	FAshlarConversationConfig Config = FAshlarConversationConfig::FromSettings(AshlarUnrealLibrary::MakeProfile(), { TEXT("unreal"), TEXT("chat") }, Replays);

	FAshlarMonidToolsConfig MonidConfig = FAshlarMonidTools::ConfigFromSettings(Config.Mode == EAshlarConversationMode::Replay, AshlarAssistant::PlayerTenant());
	MonidConfig.ReplayExchanges = Replays->AllExchanges();
	const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(MonidConfig);
	const TSharedRef<FAshlarToolHub> Tools = MakeShared<FAshlarToolHub>();
	Tools->Add(Monid);
	const TSharedRef<FAshlarConversation> Conversation = FAshlarConversation::Create(MoveTemp(Config), Tools);
	Conversation->AttachMonid(Monid);

	const TWeakObjectPtr<AAshlarAssistantGameMode> WeakThis(this);
	Root = SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		[
			SNew(SBox)
			.WidthOverride_Lambda([Viewport]()
			{
				FVector2D Size;
				Viewport->GetViewportSize(Size);
				const float Scale = Viewport->GetDPIScale() > 0.f ? Viewport->GetDPIScale() : 1.f;
				return FOptionalSize(FMath::Clamp(static_cast<float>(Size.X) / Scale * 0.54f, 560.f, 980.f));
			})
			[
				SAssignNew(Panel, SAshlarChatPanel)
				.Conversation(Conversation)
				.Monid(Monid)
				.Title(LOCTEXT("Title", "Ashlar"))
				.MaxContentWidth(0.f)
				.OnHostEvent_Lambda([WeakThis](const FAshlarHostEvent& Event)
				{
					if (AAshlarAssistantGameMode* This = WeakThis.Get())
					{
						This->HandleHostEvent(Event);
					}
				})
			]
		];
	Viewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);

	if (PC)
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(Panel);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(InputMode);
	}

	FString Directory, ScriptName;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshlarShots="), Directory) && FParse::Value(FCommandLine::Get(), TEXT("AshlarScript="), ScriptName))
	{
		ShotDirectory = FPaths::ConvertRelativePathToFull(Directory);
		IFileManager::Get().MakeDirectory(*ShotDirectory, true);
		for (const FString& Command : AshlarAssistant::Script(ScriptName))
		{
			Steps.Add({ Command });
		}
		// The same screens in the dark theme.
		Steps.Add({ TEXT("theme:dark") });
		Steps.Add({ TEXT("wait:1.5") });
		for (const FStep& Step : TArray<FStep>(Steps))
		{
			if (Step.Command.StartsWith(TEXT("shot:")))
			{
				Steps.Add(Step);
			}
		}
		Steps.Add({ TEXT("wait:1") });
		Steps.Add({ TEXT("exit") });
		FAshlarStyle::SetTheme(EAshlarTheme::Light);
		ScriptTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &AAshlarAssistantGameMode::TickScript), 0.f);
	}
}

void AAshlarAssistantGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ScriptTicker.IsValid())
	{
		FTSTicker::RemoveTicker(ScriptTicker);
	}
	if (Root.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Root.ToSharedRef());
		}
	}
	Panel.Reset();
	Root.Reset();
	Super::EndPlay(Reason);
}

FVector AAshlarAssistantGameMode::NextPlacement()
{
	// Props line up across the stage, each one on whatever is below it.
	const FVector Point = AshlarAssistant::Stage + FVector(0.0, -140.0 * Placed, 0.0);
	++Placed;
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Point + FVector(0.0, 0.0, 600.0), Point - FVector(0.0, 0.0, 2000.0), ECC_Visibility))
	{
		return Hit.ImpactPoint;
	}
	return Point;
}

void AAshlarAssistantGameMode::HandleHostEvent(const FAshlarHostEvent& Event)
{
	const FString Url = AshlarUnrealLibrary::PlaceInWorldUrl(Event);
	if (!Url.IsEmpty())
	{
		AAshlarModelActor* Actor = AAshlarModelActor::Spawn(GetWorld(), Url, NextPlacement(), FRotator(0.0, 200.0, 0.0));
		UE_LOG(LogAshlarAssistant, Display, TEXT("Placed %s: %s"), *Url, Actor ? *Actor->GetName() : TEXT("failed"));
	}
}

bool AAshlarAssistantGameMode::TickScript(float DeltaTime)
{
	if (!Panel.IsValid() || !Steps.IsValidIndex(StepIndex))
	{
		return false;
	}
	StepClock += DeltaTime;
	const FString& Command = Steps[StepIndex].Command;
	bool bDone = true;
	if (Command.StartsWith(TEXT("ask:")))
	{
		bDone = StepClock > 1.5f && Panel->Submit(Command.Mid(4));
	}
	else if (Command == TEXT("idle"))
	{
		bDone = !Panel->GetConversation()->IsBusy() || StepClock > 90.f;
	}
	else if (Command.StartsWith(TEXT("wait:")))
	{
		bDone = StepClock >= FCString::Atof(*Command.Mid(5));
	}
	else if (Command.StartsWith(TEXT("press:")))
	{
		const bool bPressed = Panel->PressButton(Command.Mid(6));
		UE_LOG(LogAshlarAssistant, Display, TEXT("Press %s: %s"), *Command.Mid(6), bPressed ? TEXT("ok") : TEXT("no such button"));
	}
	else if (Command == TEXT("scroll"))
	{
		Panel->ScrollToBottom();
	}
	else if (Command.StartsWith(TEXT("theme:")))
	{
		FAshlarStyle::SetTheme(Command.EndsWith(TEXT("dark")) ? EAshlarTheme::Dark : EAshlarTheme::Light);
	}
	else if (Command.StartsWith(TEXT("shot:")))
	{
		if (StepClock < 0.2f)
		{
			bDone = false;
		}
		else
		{
			const FString Theme = FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? TEXT("dark") : TEXT("light");
			const FString File = ShotDirectory / FString::Printf(TEXT("%s-%s.png"), *Command.Mid(5), *Theme);
			FScreenshotRequest::RequestScreenshot(File, true, false);
			UE_LOG(LogAshlarAssistant, Display, TEXT("Screenshot %s"), *File);
		}
	}
	else if (Command == TEXT("exit"))
	{
		Panel->ExportTranscript();
		FPlatformMisc::RequestExit(false, TEXT("AshlarShots"));
		return false;
	}
	if (bDone)
	{
		++StepIndex;
		StepClock = 0.f;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
