#include "AshlarAssistantGameMode.h"

#include "AshlarConversation.h"
#include "AshlarDemoPlayerController.h"
#include "AshlarModelActor.h"
#include "AshlarMonidTools.h"
#include "AshlarPlacementSpot.h"
#include "AshlarSettings.h"
#include "AshlarSharedTools.h"
#include "AshlarShotCamera.h"
#include "AshlarStageScreen.h"
#include "AshlarUnrealLibrary.h"
#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "SAshlarChatPanel.h"
#include "SAshlarSurface.h"
#include "ShaderCompiler.h"
#include "Theme/AshlarStyle.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "AshlarAssistant"

DEFINE_LOG_CATEGORY_STATIC(LogAshlarAssistant, Log, All);

namespace AshlarAssistant
{
	/** Where props go on a level with no placement spots, and how the camera frames them. */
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

	/** The chat's product screenshots, taken in the light and the dark theme. */
	static TArray<FString> ChatScript(const FString& Name)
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

	/**
	 * Director sequences. Steps: play:<replay>[@speed], camera:<shot>[@seconds] (0 cuts),
	 * hud:show|hide, press:<label>, wait:<s>, idle (until nothing streams), reset,
	 * shot:<name> (taken with -AshlarShots), perf:<seconds> (logs frame and GPU times).
	 */
	static TArray<FString> Sequence(const FString& Name)
	{
		if (Name == TEXT("hero"))
		{
			return { TEXT("reset"), TEXT("hud:show"), TEXT("camera:hero@0"), TEXT("wait:1.5"), TEXT("play:monid-reddit-pulse"), TEXT("wait:4.4"), TEXT("shot:hero-streaming"),
				TEXT("idle"), TEXT("wait:4"), TEXT("shot:hero-reddit"), TEXT("hud:hide"), TEXT("camera:screen@3"), TEXT("wait:4.5"), TEXT("shot:screen-reddit") };
		}
		if (Name == TEXT("lantern"))
		{
			return { TEXT("reset"), TEXT("hud:show"), TEXT("camera:hero@0"), TEXT("wait:1"), TEXT("play:monid-lantern-3d"), TEXT("idle"), TEXT("wait:1.5"), TEXT("press:Generate"),
				TEXT("wait:8"), TEXT("shot:lantern-preview"), TEXT("camera:bench@2.5"), TEXT("wait:2.6"), TEXT("press:Place"), TEXT("wait:0.45"), TEXT("shot:lantern-landing"),
				TEXT("wait:3"), TEXT("shot:lantern-lit"), TEXT("hud:hide"), TEXT("camera:lantern@3"), TEXT("wait:4"), TEXT("shot:lantern-close") };
		}
		if (Name == TEXT("game"))
		{
			return { TEXT("hud:hide"), TEXT("camera:screen@2"), TEXT("play:game-settings"), TEXT("idle"), TEXT("wait:2.5"), TEXT("shot:game-settings"),
				TEXT("play:pg-game-loadout"), TEXT("idle"), TEXT("wait:2.5"), TEXT("shot:game-loadout"),
				TEXT("play:game-leaderboard"), TEXT("idle"), TEXT("wait:3"), TEXT("shot:game-leaderboard"),
				TEXT("play:game-quest-log"), TEXT("idle"), TEXT("wait:2.5"), TEXT("shot:game-quest-log") };
		}
		if (Name == TEXT("wide"))
		{
			return { TEXT("hud:hide"), TEXT("camera:wide@0"), TEXT("wait:2.5"), TEXT("shot:wide"), TEXT("perf:4") };
		}
		if (Name == TEXT("studio"))
		{
			TArray<FString> All = { TEXT("wait:4"), TEXT("hud:show"), TEXT("camera:hero@0"), TEXT("wait:2"), TEXT("shot:workshop"), TEXT("perf:4") };
			All.Append(Sequence(TEXT("hero")));
			All.Append(Sequence(TEXT("game")));
			All.Append(Sequence(TEXT("lantern")));
			All.Append(Sequence(TEXT("wide")));
			return All;
		}
		return {};
	}
}

AAshlarAssistantGameMode::AAshlarAssistantGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AAshlarDemoPlayerController::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
}

void AAshlarAssistantGameMode::StartPlay()
{
	// BeginPlay order between actors is not fixed (a cooked level differs from the editor's):
	// after Super::StartPlay every actor of the level, the shots and the stage included, has begun.
	Super::StartPlay();
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;
	}

	// The workshop: its shots, its stage screen and its marked spots.
	for (TActorIterator<AAshlarShotCamera> It(World); It; ++It)
	{
		Shots.Add(*It);
	}
	Shots.Sort([](const TWeakObjectPtr<AAshlarShotCamera>& A, const TWeakObjectPtr<AAshlarShotCamera>& B) { return A->Order < B->Order; });
	for (TActorIterator<AAshlarPlacementSpot> It(World); It; ++It)
	{
		Spots.Add(*It);
	}
	Spots.Sort([](const TWeakObjectPtr<AAshlarPlacementSpot>& A, const TWeakObjectPtr<AAshlarPlacementSpot>& B) { return A->Order < B->Order; });
	for (TActorIterator<AAshlarStageScreen> It(World); It; ++It)
	{
		Stage = *It;
		break;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	if (Shots.Num() > 0)
	{
		Camera(GetShotNames()[0], 0.f);
	}
	else if (PC)
	{
		// A level without shots (the engine's template map): a fixed camera on the stage.
		const FVector Location = AshlarAssistant::Stage + FVector(-520.0, 170.0, 210.0);
		const FVector LookAt = AshlarAssistant::Stage + FVector(0.0, 170.0, 70.0);
		if (ACameraActor* Fixed = World->SpawnActor<ACameraActor>(Location, (LookAt - Location).Rotation()))
		{
			PC->SetViewTarget(Fixed);
		}
	}

	FString Theme;
	FParse::Value(FCommandLine::Get(), TEXT("AshlarTheme="), Theme);
	FAshlarStyle::SetTheme(Theme == TEXT("light") ? EAshlarTheme::Light : EAshlarTheme::Dark);
	// The stage's glow takes the screen's pixels every frame.
	if (IConsoleVariable* RectAtlas = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RectLightAtlas.ForceUpdate")))
	{
		RectAtlas->Set(1, ECVF_SetByGameSetting);
	}

	Replays = MakeShared<FAshlarReplayLibrary>();
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	Replays->LoadDirectory(FPaths::IsRelative(Settings->ReplayDirectory) ? FPaths::ProjectDir() / Settings->ReplayDirectory : Settings->ReplayDirectory);

	Root = SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		[
			SAssignNew(PanelBox, SBox)
			.WidthOverride_Lambda([this]() { return FOptionalSize(GetHudWidth()); })
			.RenderTransform_Lambda([this]()
			{
				const float Eased = FMath::InterpEaseInOut(0.f, 1.f, HudAlpha, 2.f);
				return FSlateRenderTransform(FVector2f((1.f - Eased) * (GetHudWidth() + 24.f), 0.f));
			})
		];
	Viewport->AddViewportWidgetContent(Root.ToSharedRef(), 10);
	BuildConversation(Settings->ReplaySpeed);

	if (PC)
	{
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(Panel);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(true);
		PC->SetInputMode(InputMode);
	}

	FString Directory, ScriptName, StepList;
	const bool bShots = FParse::Value(FCommandLine::Get(), TEXT("AshlarShots="), Directory);
	if (bShots && FParse::Value(FCommandLine::Get(), TEXT("AshlarSteps="), StepList, false))
	{
		// Steps given on the command line, separated by semicolons.
		ShotDirectory = FPaths::ConvertRelativePathToFull(Directory);
		IFileManager::Get().MakeDirectory(*ShotDirectory, true);
		TArray<FString> Commands;
		StepList.TrimQuotes().ParseIntoArray(Commands, TEXT(";"));
		Commands.Insert(TEXT("ready"), 0);
		Commands.Add(TEXT("wait:1"));
		Commands.Add(TEXT("exit"));
		StartSteps(Commands);
	}
	else if (bShots && FParse::Value(FCommandLine::Get(), TEXT("AshlarScript="), ScriptName))
	{
		ShotDirectory = FPaths::ConvertRelativePathToFull(Directory);
		IFileManager::Get().MakeDirectory(*ShotDirectory, true);
		TArray<FString> Commands;
		const TArray<FString> Chat = AshlarAssistant::ChatScript(ScriptName);
		if (Chat.Num() > 0)
		{
			// The chat screenshots, light then dark.
			FAshlarStyle::SetTheme(EAshlarTheme::Light);
			Commands = Chat;
			Commands.Add(TEXT("theme:dark"));
			Commands.Add(TEXT("wait:1.5"));
			for (const FString& Command : Chat)
			{
				if (Command.StartsWith(TEXT("shot:")))
				{
					Commands.Add(Command);
				}
			}
			for (FString& Command : Commands)
			{
				if (Command.StartsWith(TEXT("shot:")))
				{
					Command += TEXT("@theme");
				}
			}
		}
		else if (ScriptName == TEXT("tour"))
		{
			// Every shot of the level, idle: a check of the lighting and the framing.
			Commands = { TEXT("hud:show"), TEXT("wait:4") };
			for (const FString& Shot : GetShotNames())
			{
				Commands.Append({ FString::Printf(TEXT("camera:%s@0"), *Shot), TEXT("wait:2.5"), FString::Printf(TEXT("shot:tour-%s"), *Shot) });
			}
			Commands.Add(TEXT("perf:3"));
		}
		else
		{
			Commands = AshlarAssistant::Sequence(ScriptName);
		}
		Commands.Insert(TEXT("ready"), 0);
		Commands.Add(TEXT("wait:1"));
		Commands.Add(TEXT("exit"));
		StartSteps(Commands);
	}
}

void AAshlarAssistantGameMode::BuildConversation(float InReplaySpeed)
{
	ReplaySpeed = InReplaySpeed;
	// The conversation: openui-chat + ModelPreview/@PlaceInWorld, Monid's tools, the settings' provider.
	FAshlarConversationConfig Config = FAshlarConversationConfig::FromSettings(AshlarUnrealLibrary::MakeProfile(), { TEXT("unreal"), TEXT("chat") }, Replays);
	Config.ReplaySpeed = InReplaySpeed;

	FAshlarMonidToolsConfig MonidConfig = FAshlarMonidTools::ConfigFromSettings(Config.Mode == EAshlarConversationMode::Replay, AshlarAssistant::PlayerTenant());
	MonidConfig.ReplayExchanges = Replays->AllExchanges();
	const TSharedRef<FAshlarMonidTools> NewMonid = FAshlarMonidTools::Create(MonidConfig);
	const TSharedRef<FAshlarToolHub> NewTools = MakeShared<FAshlarToolHub>();
	// The chat and the stage both run each answer's queries; they share one run per call.
	NewTools->Add(MakeShared<FAshlarSharedTools>(NewMonid));
	const TSharedRef<FAshlarConversation> NewConversation = FAshlarConversation::Create(MoveTemp(Config), NewTools);
	NewConversation->AttachMonid(NewMonid);

	if (Conversation.IsValid())
	{
		Conversation->Cancel();
	}
	Conversation = NewConversation;
	Monid = NewMonid;
	Tools = NewTools;

	const TWeakObjectPtr<AAshlarAssistantGameMode> WeakThis(this);
	SAssignNew(Panel, SAshlarChatPanel)
		.Conversation(NewConversation)
		.Monid(NewMonid)
		.Title(LOCTEXT("Title", "Ashlar"))
		.MaxContentWidth(0.f)
		.OnHostEvent_Lambda([WeakThis](const FAshlarHostEvent& Event)
		{
			if (AAshlarAssistantGameMode* This = WeakThis.Get())
			{
				This->HandleHostEvent(Event, false);
			}
		});
	PanelBox->SetContent(Panel.ToSharedRef());

	if (AAshlarStageScreen* Screen = Stage.Get())
	{
		Screen->Attach(NewConversation, NewTools);
		Screen->SetOnHostEvent(FOnAshlarStageEvent::CreateWeakLambda(this, [this](const FAshlarHostEvent& Event)
		{
			HandleHostEvent(Event, true);
		}));
	}
}

void AAshlarAssistantGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ScriptTicker.IsValid())
	{
		FTSTicker::RemoveTicker(ScriptTicker);
		ScriptTicker.Reset();
	}
	if (Root.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Root.ToSharedRef());
		}
	}
	if (Conversation.IsValid())
	{
		Conversation->Cancel();
	}
	Panel.Reset();
	PanelBox.Reset();
	Root.Reset();
	Super::EndPlay(Reason);
}

float AAshlarAssistantGameMode::GetHudWidth() const
{
	const UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return 640.f;
	}
	FVector2D Size;
	Viewport->GetViewportSize(Size);
	// Slate units: the project's UI scale rule (1 unit = 1 px at 900 px tall).
	const float Scale = FMath::Max(GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(Size.X, Size.Y)), 0.01f);
	return FMath::Clamp(static_cast<float>(Size.X) / Scale * 0.44f, 560.f, 740.f);
}

void AAshlarAssistantGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Step = HudSeconds > 0.f ? DeltaSeconds / HudSeconds : 1.f;
	HudAlpha = HudTarget > HudAlpha ? FMath::Min(HudTarget, HudAlpha + Step) : FMath::Max(HudTarget, HudAlpha - Step);
}

TArray<FString> AAshlarAssistantGameMode::GetShotNames() const
{
	TArray<FString> Names;
	for (const TWeakObjectPtr<AAshlarShotCamera>& Shot : Shots)
	{
		if (Shot.IsValid())
		{
			Names.Add(Shot->ShotName);
		}
	}
	return Names;
}

TArray<FString> AAshlarAssistantGameMode::GetSequenceNames()
{
	return { TEXT("hero"), TEXT("lantern"), TEXT("game"), TEXT("wide"), TEXT("studio") };
}

bool AAshlarAssistantGameMode::Camera(const FString& Shot, float BlendSeconds)
{
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	AAshlarShotCamera* Found = nullptr;
	for (const TWeakObjectPtr<AAshlarShotCamera>& Candidate : Shots)
	{
		if (Candidate.IsValid() && Candidate->ShotName.Equals(Shot, ESearchCase::IgnoreCase))
		{
			Found = Candidate.Get();
			break;
		}
	}
	if (!PC || !Found)
	{
		UE_LOG(LogAshlarAssistant, Warning, TEXT("No shot named '%s' (shots: %s)"), *Shot, *FString::Join(GetShotNames(), TEXT(", ")));
		return false;
	}
	if (AAshlarDemoPlayerController* DemoPC = Cast<AAshlarDemoPlayerController>(PC))
	{
		DemoPC->EndFreeLook();
	}
	if (AAshlarShotCamera* Previous = ActiveShot.Get(); Previous && Previous != Found)
	{
		Previous->StopShot();
	}
	Found->StartShot();
	ActiveShot = Found;
	if (BlendSeconds <= 0.f)
	{
		PC->SetViewTarget(Found);
	}
	else
	{
		PC->SetViewTargetWithBlend(Found, BlendSeconds, VTBlend_EaseInOut, 2.5f);
	}
	return true;
}

void AAshlarAssistantGameMode::OnFreeLook()
{
	if (AAshlarShotCamera* Previous = ActiveShot.Get())
	{
		Previous->StopShot();
	}
	ActiveShot.Reset();
}

void AAshlarAssistantGameMode::SetHudShown(bool bShown, float Seconds)
{
	HudTarget = bShown ? 1.f : 0.f;
	HudSeconds = Seconds;
	if (Seconds <= 0.f)
	{
		HudAlpha = HudTarget;
	}
}

bool AAshlarAssistantGameMode::PlayReplay(const FString& Id, float Speed)
{
	if (!Replays.IsValid())
	{
		return false;
	}
	const FAshlarReplayRecord* Record = Replays->FindById(Id);
	for (const FAshlarReplayRecord& Candidate : Replays->GetRecords())
	{
		if (Record)
		{
			break;
		}
		if (Candidate.Id.StartsWith(Id + TEXT("__")) || FPaths::GetBaseFilename(Candidate.File) == Id)
		{
			Record = &Candidate;
		}
	}
	if (!Record)
	{
		UE_LOG(LogAshlarAssistant, Warning, TEXT("No replay '%s'"), *Id);
		return false;
	}
	if (Record->Library == TEXT("unreal") || Record->Library == TEXT("chat"))
	{
		if (!FMath::IsNearlyEqual(Speed, ReplaySpeed))
		{
			BuildConversation(Speed);
		}
		if (Conversation->IsBusy())
		{
			Conversation->Cancel();
		}
		return Panel->Submit(Record->User);
	}
	if (AAshlarStageScreen* Screen = Stage.Get())
	{
		Screen->PlayRecord(*Record, Speed);
		return true;
	}
	return false;
}

bool AAshlarAssistantGameMode::Press(const FString& Label)
{
	const bool bChat = Panel.IsValid() && Panel->PressButton(Label);
	const bool bStage = Stage.IsValid() && Stage->PressButton(Label);
	UE_LOG(LogAshlarAssistant, Display, TEXT("Press %s: chat %s, stage %s"), *Label, bChat ? TEXT("ok") : TEXT("-"), bStage ? TEXT("ok") : TEXT("-"));
	return bChat || bStage;
}

void AAshlarAssistantGameMode::ResetStage()
{
	for (const TWeakObjectPtr<AAshlarPlacementSpot>& Spot : Spots)
	{
		if (Spot.IsValid())
		{
			Spot->Clear();
		}
	}
	Placed = 0;
	BuildConversation(ReplaySpeed);
	if (AAshlarStageScreen* Screen = Stage.Get())
	{
		Screen->ShowIdle();
	}
}

bool AAshlarAssistantGameMode::RunSequence(const FString& Name)
{
	TArray<FString> Commands = AshlarAssistant::Sequence(Name);
	if (Commands.Num() == 0)
	{
		UE_LOG(LogAshlarAssistant, Warning, TEXT("No sequence '%s' (sequences: %s)"), *Name, *FString::Join(GetSequenceNames(), TEXT(", ")));
		return false;
	}
	// A take starts once shaders are ready (and from -ExecCmds, once the level is up).
	Commands.Insert(TEXT("ready"), 0);
	StartSteps(Commands);
	return true;
}

void AAshlarAssistantGameMode::StartSteps(const TArray<FString>& Commands)
{
	Steps.Reset();
	for (const FString& Command : Commands)
	{
		Steps.Add({ Command });
	}
	StepIndex = 0;
	StepClock = 0.f;
	if (!ScriptTicker.IsValid())
	{
		ScriptTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &AAshlarAssistantGameMode::TickScript), 0.f);
	}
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

void AAshlarAssistantGameMode::HandleHostEvent(const FAshlarHostEvent& Event, bool bFromStage)
{
	if (bFromStage && Event.Type == TEXT("continue_conversation"))
	{
		// A follow-up clicked on the stage continues the conversation like one in the chat.
		Conversation->SendAction(Event);
		return;
	}
	const FString Url = AshlarUnrealLibrary::PlaceInWorldUrl(Event);
	if (Url.IsEmpty())
	{
		return;
	}
	// One press reaches both the chat and the stage: place once.
	const double Now = FPlatformTime::Seconds();
	if (Url == LastPlacedUrl && Now - LastPlacedSeconds < 1.0)
	{
		return;
	}
	LastPlacedUrl = Url;
	LastPlacedSeconds = Now;

	AAshlarPlacementSpot* Target = nullptr;
	for (const TWeakObjectPtr<AAshlarPlacementSpot>& Spot : Spots)
	{
		if (Spot.IsValid() && !Spot->IsOccupied())
		{
			Target = Spot.Get();
			break;
		}
	}
	if (!Target && Spots.Num() > 0)
	{
		Target = Spots[Placed++ % Spots.Num()].Get();
	}
	const AAshlarModelActor* Actor = Target
		? Target->Place(Url, Event.HumanFriendlyMessage)
		: AAshlarModelActor::Spawn(GetWorld(), Url, NextPlacement(), FRotator(0.0, 200.0, 0.0));
	UE_LOG(LogAshlarAssistant, Display, TEXT("Placed %s: %s"), *Url, Actor ? *Actor->GetName() : TEXT("failed"));
}

bool AAshlarAssistantGameMode::TypeIntoAnswer(const FString& Text, float DeltaTime)
{
	if (StepClock <= DeltaTime)
	{
		TypedChars = INDEX_NONE;
	}
	FSlateApplication& App = FSlateApplication::Get();
	if (TypedChars == INDEX_NONE)
	{
		// The first text field of the latest answer, once it has streamed in and been laid out.
		TSharedPtr<SWidget> Field;
		const TArray<FAshlarTurn>& Turns = Conversation->GetTurns();
		for (int32 Turn = Turns.Num() - 1; Turn >= 0 && !Field.IsValid(); --Turn)
		{
			if (Turns[Turn].bUser)
			{
				continue;
			}
			if (const TSharedPtr<SAshlarSurface> Surface = Panel->GetSurface(Turn))
			{
				TFunction<TSharedPtr<SWidget>(const TSharedRef<SWidget>&)> Find = [&Find](const TSharedRef<SWidget>& Widget) -> TSharedPtr<SWidget>
				{
					if (Widget->GetType() == FName("SAshlarTextInput"))
					{
						return Widget;
					}
					FChildren* Children = Widget->GetChildren();
					for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
					{
						if (TSharedPtr<SWidget> Found = Find(Children->GetChildAt(Index)))
						{
							return Found;
						}
					}
					return nullptr;
				};
				Field = Find(Surface.ToSharedRef());
			}
			break;
		}
		if (!Field.IsValid() || Field->GetTickSpaceGeometry().GetLocalSize().X < 1.f)
		{
			return StepClock > 60.f;
		}
		// Click it where it is on screen, through Slate's own input routing (hit test, focus, caret).
		const FVector2D Center = Field->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2D(0.5, 0.5));
		const TSharedPtr<SWindow> Window = App.FindWidgetWindow(Field.ToSharedRef());
		const uint32 User = App.GetUserIndexForMouse();
		App.ProcessMouseButtonDownEvent(Window.IsValid() ? Window->GetNativeWindow() : nullptr, FPointerEvent(User, FSlateApplication::CursorPointerIndex,
			Center, Center, TSet<FKey>({ EKeys::LeftMouseButton }), EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
		App.ProcessMouseButtonUpEvent(FPointerEvent(User, FSlateApplication::CursorPointerIndex,
			Center, Center, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState()));
		UE_LOG(LogAshlarAssistant, Display, TEXT("Type: clicked the field at %.0f,%.0f"), Center.X, Center.Y);
		TypedChars = 0;
		TypeStartClock = StepClock;
		return false;
	}
	// A character every 0.12 s, as a person types.
	const int32 Due = FMath::Min(Text.Len(), FMath::FloorToInt((StepClock - TypeStartClock) / 0.12f));
	while (TypedChars < Due)
	{
		App.ProcessKeyCharEvent(FCharacterEvent(Text[TypedChars++], FModifierKeysState(), App.GetUserIndexForKeyboard(), false));
	}
	return TypedChars >= Text.Len();
}

bool AAshlarAssistantGameMode::IsAnswering() const
{
	return (Conversation.IsValid() && Conversation->IsBusy()) || (Stage.IsValid() && Stage->IsStreaming());
}

bool AAshlarAssistantGameMode::TickScript(float DeltaTime)
{
	if (!Panel.IsValid() || !Steps.IsValidIndex(StepIndex))
	{
		ScriptTicker.Reset();
		return false;
	}
	StepClock += DeltaTime;
	const FString Command = Steps[StepIndex].Command;
	FString Verb, Argument;
	if (!Command.Split(TEXT(":"), &Verb, &Argument))
	{
		Verb = Command;
	}
	// "name@value": a shot and its blend time, a replay and its speed.
	FString Name = Argument, Value;
	Argument.Split(TEXT("@"), &Name, &Value);

	bool bDone = true;
	if (Verb == TEXT("ask"))
	{
		bDone = StepClock > 1.5f && Panel->Submit(Argument);
	}
	else if (Verb == TEXT("play"))
	{
		PlayReplay(Name, Value.IsEmpty() ? ReplaySpeed : FCString::Atof(*Value));
	}
	else if (Verb == TEXT("idle"))
	{
		bDone = (StepClock > 0.5f && !IsAnswering()) || StepClock > 90.f;
	}
	else if (Verb == TEXT("wait"))
	{
		bDone = StepClock >= FCString::Atof(*Argument);
	}
	else if (Verb == TEXT("press"))
	{
		Press(Argument);
	}
	else if (Verb == TEXT("type"))
	{
		bDone = TypeIntoAnswer(Argument, DeltaTime);
	}
	else if (Verb == TEXT("camera"))
	{
		Camera(Name, Value.IsEmpty() ? 2.f : FCString::Atof(*Value));
	}
	else if (Verb == TEXT("hud"))
	{
		SetHudShown(Argument != TEXT("hide"), 0.6f);
	}
	else if (Verb == TEXT("reset"))
	{
		ResetStage();
	}
	else if (Verb == TEXT("ready"))
	{
		// Captures start once shaders have compiled and the screen messages are off.
		if (StepClock <= DeltaTime)
		{
			GEngine->Exec(GetWorld(), TEXT("DisableAllScreenMessages"));
		}
		const bool bCompiling = GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0;
		bDone = (StepClock > 3.f && !bCompiling) || StepClock > 600.f;
	}
	else if (Verb == TEXT("exec"))
	{
		GEngine->Exec(GetWorld(), *Argument);
	}
	else if (Verb == TEXT("scroll"))
	{
		Panel->ScrollToBottom();
	}
	else if (Verb == TEXT("theme"))
	{
		FAshlarStyle::SetTheme(Argument == TEXT("dark") ? EAshlarTheme::Dark : EAshlarTheme::Light);
	}
	else if (Verb == TEXT("perf"))
	{
		if (StepClock <= DeltaTime)
		{
			PerfFrames = 0;
			PerfFrameMs = PerfGpuMs = PerfGameMs = PerfRenderMs = PerfWorstMs = 0.0;
		}
		const double FrameMs = FApp::GetDeltaTime() * 1000.0;
		PerfFrameMs += FrameMs;
		PerfWorstMs = FMath::Max(PerfWorstMs, FrameMs);
		PerfGpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		PerfGameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
		PerfRenderMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		++PerfFrames;
		bDone = StepClock >= FCString::Atof(*Argument);
		if (bDone && PerfFrames > 0 && PerfFrameMs > 0.0)
		{
			FVector2D Size(0.0, 0.0);
			if (const UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
			{
				Viewport->GetViewportSize(Size);
			}
			const FString Line = FString::Printf(TEXT("%dx%d  frame %.2f ms (%.0f fps, worst %.1f ms)  game %.2f ms  render %.2f ms  GPU %.2f ms  over %d frames"),
				static_cast<int32>(Size.X), static_cast<int32>(Size.Y), PerfFrameMs / PerfFrames, 1000.0 * PerfFrames / PerfFrameMs, PerfWorstMs,
				PerfGameMs / PerfFrames, PerfRenderMs / PerfFrames, PerfGpuMs / PerfFrames, PerfFrames);
			UE_LOG(LogAshlarAssistant, Display, TEXT("Perf: %s"), *Line);
			if (!ShotDirectory.IsEmpty())
			{
				FFileHelper::SaveStringToFile(Line + LINE_TERMINATOR, *(ShotDirectory / TEXT("perf.txt")), FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
			}
		}
	}
	else if (Verb == TEXT("shot"))
	{
		if (StepClock < 0.2f)
		{
			bDone = false;
		}
		else if (!ShotDirectory.IsEmpty())
		{
			FString ShotName = Name;
			if (Value == TEXT("theme"))
			{
				ShotName += FAshlarStyle::GetTheme() == EAshlarTheme::Dark ? TEXT("-dark") : TEXT("-light");
			}
			const FString File = ShotDirectory / ShotName + TEXT(".png");
			FScreenshotRequest::RequestScreenshot(File, true, false);
			UE_LOG(LogAshlarAssistant, Display, TEXT("Screenshot %s"), *File);
		}
	}
	else if (Verb == TEXT("exit"))
	{
		Panel->ExportTranscript();
		FPlatformMisc::RequestExit(false, TEXT("AshlarShots"));
		ScriptTicker.Reset();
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
