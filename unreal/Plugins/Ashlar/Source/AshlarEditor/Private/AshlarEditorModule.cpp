// The Ashlar editor tab (Window > Ashlar, docked next to Details): a conversation whose answers
// are native panels, with the open level and the project's assets as tools, Monid for live data
// and 3D models, and @PlaceInWorld dropping a model into the level (undoable).
//
// Command line, for scripted screenshots:
//   -AshlarEditorShot=<png> [-AshlarEditorPrompt="..."] [-AshlarEditorCapture=<replay>] [-AshlarEditorShotExit]
// opens the tab once the editor is up, sends the prompt, waits for the answer and saves the
// editor window.

#include "AshlarChat.h"
#include "AshlarConversation.h"
#include "AshlarEditorTools.h"
#include "AshlarModelActor.h"
#include "AshlarMonidTools.h"
#include "AshlarSettings.h"
#include "AshlarUnrealLibrary.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/LayoutExtender.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "SAshlarChatPanel.h"
#include "ScopedTransaction.h"
#include "Styling/StyleColors.h"
#include "Theme/AshlarStyle.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "AshlarEditor"

void AshlarBuildModelMaterial();

namespace AshlarEditor
{
	static const FName TabId(TEXT("Ashlar"));

	/** A tenant id for this editor install, kept in Saved/Ashlar. */
	static FString EditorTenant()
	{
		const FString Path = FPaths::ProjectSavedDir() / TEXT("Ashlar") / TEXT("editor-tenant.txt");
		FString Id;
		if (!FFileHelper::LoadFileToString(Id, *Path) || Id.TrimStartAndEnd().IsEmpty())
		{
			Id = TEXT("editor-") + FGuid::NewGuid().ToString(EGuidFormats::Base36Encoded).Left(12).ToLower();
			FFileHelper::SaveStringToFile(Id, *Path);
		}
		return Id.TrimStartAndEnd();
	}

	/** Where a placed model goes: in front of the level viewport camera, on whatever is below. */
	static FVector PlacementPoint(UWorld* World)
	{
		FVector Eye = FVector(0.0, 0.0, 200.0);
		FVector Forward = FVector::ForwardVector;
		if (GCurrentLevelEditingViewportClient)
		{
			Eye = GCurrentLevelEditingViewportClient->GetViewLocation();
			Forward = GCurrentLevelEditingViewportClient->GetViewRotation().Vector();
		}
		FVector Point = Eye + Forward.GetSafeNormal2D() * 400.0;
		FHitResult Hit;
		if (World && World->LineTraceSingleByChannel(Hit, Point + FVector(0.0, 0.0, 500.0), Point - FVector(0.0, 0.0, 5000.0), ECC_Visibility))
		{
			Point = Hit.ImpactPoint;
		}
		return Point;
	}

	static void PlaceInWorld(const FAshlarHostEvent& Event)
	{
		const FString Url = AshlarUnrealLibrary::PlaceInWorldUrl(Event);
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (Url.IsEmpty() || !World)
		{
			return;
		}
		const FScopedTransaction Transaction(LOCTEXT("PlaceModel", "Place Ashlar Model"));
		World->Modify();
		if (AAshlarModelActor* Actor = AAshlarModelActor::Spawn(World, Url, PlacementPoint(World)))
		{
			FString Label;
			if (const TSharedPtr<FJsonObject> Params = AshlarJson::ParseObject(Event.ParamsJson))
			{
				Params->TryGetStringField(TEXT("label"), Label);
			}
			Actor->SetActorLabel(Label.IsEmpty() ? FString(TEXT("AshlarModel")) : Label);
			GEditor->SelectNone(false, true, false);
			GEditor->SelectActor(Actor, true, true, true);
		}
	}

	static TSharedRef<SWidget> MakePanel()
	{
		const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
		const TSharedRef<FAshlarReplayLibrary> Replays = MakeShared<FAshlarReplayLibrary>();
		Replays->LoadDirectory(FPaths::IsRelative(Settings->ReplayDirectory) ? FPaths::ProjectDir() / Settings->ReplayDirectory : Settings->ReplayDirectory);

		FAshlarLibraryProfile Profile = AshlarUnrealLibrary::MakeProfile();
		FAshlarConversationConfig Config = FAshlarConversationConfig::FromSettings(MoveTemp(Profile), { TEXT("editor"), TEXT("unreal") }, Replays);

		const TSharedRef<FAshlarToolHub> Tools = MakeShared<FAshlarToolHub>();
		Tools->Add(MakeShared<FAshlarEditorTools>());
		FAshlarMonidToolsConfig MonidConfig = FAshlarMonidTools::ConfigFromSettings(Config.Mode == EAshlarConversationMode::Replay, EditorTenant());
		MonidConfig.ReplayExchanges = Replays->AllExchanges();
		const TSharedRef<FAshlarMonidTools> Monid = FAshlarMonidTools::Create(MonidConfig);
		Tools->Add(Monid);

		const TSharedRef<FAshlarConversation> Conversation = FAshlarConversation::Create(MoveTemp(Config), Tools);
		Conversation->AttachMonid(Monid);

		return SNew(SAshlarChatPanel)
			.Conversation(Conversation)
			.Monid(Monid)
			.Title(LOCTEXT("Title", "Ashlar"))
			.Placeholder(LOCTEXT("Placeholder", "Ask about this level, or for live data and 3D props..."))
			.Compact(true)
			.MaxContentWidth(0.f)
			.OnHostEvent_Static(&PlaceInWorld);
	}

	/**
	 * The tab follows the editor by default: OpenUI's dark theme on the editor's own panel
	 * greys (the canvas is the panel color the Details tab uses, cards one step lighter, menus
	 * the dropdown color), so it reads as part of the editor. The settings can pick OpenUI's
	 * light or dark theme instead.
	 */
	static void ApplyEditorTheme()
	{
		switch (GetDefault<UAshlarSettings>()->EditorTheme)
		{
		case EAshlarEditorThemeSetting::Light:
			FAshlarStyle::SetTheme(EAshlarTheme::Light);
			break;
		case EAshlarEditorThemeSetting::Dark:
			FAshlarStyle::SetSurfaces(EAshlarTheme::Dark, {});
			FAshlarStyle::SetTheme(EAshlarTheme::Dark);
			break;
		default:
		{
			auto Editor = [](const FSlateColor& Color) { return Color.GetSpecifiedColor().ToFColorSRGB(); };
			FAshlarStyle::SetSurfaces(EAshlarTheme::Dark, FAshlarSurfaces { Editor(FStyleColors::Panel), Editor(FStyleColors::Header), Editor(FStyleColors::Dropdown) });
			FAshlarStyle::SetTheme(EAshlarTheme::Dark);
			break;
		}
		}
	}

	/** Opens the tab where the level editor's layout puts it (next to Details). */
	static void OpenTab()
	{
		FLevelEditorModule& LevelEditor = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
		const TSharedPtr<FTabManager> Tabs = LevelEditor.GetLevelEditorTabManager();
		if (!Tabs.IsValid() || !Tabs->TryInvokeTab(TabId).IsValid())
		{
			FGlobalTabmanager::Get()->TryInvokeTab(TabId);
		}
	}

	static TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
	{
		ApplyEditorTheme();
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				MakePanel()
			];
	}

	/** Saves the editor's main window as a PNG. */
	static bool SaveEditorWindow(const FString& File)
	{
		const TSharedPtr<SWindow> Window = FGlobalTabmanager::Get()->GetRootWindow();
		TArray<FColor> Pixels;
		FIntVector Size(0, 0, 0);
		if (!Window.IsValid() || !FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size))
		{
			return false;
		}
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		IImageWrapperModule& Images = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Png = Images.CreateImageWrapper(EImageFormat::PNG);
		if (!Png->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8))
		{
			return false;
		}
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
		return FFileHelper::SaveArrayToFile(Png->GetCompressed(), *File);
	}
}

class FAshlarEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		AshlarEditor::ApplyEditorTheme();
		SettingsHandle = GetMutableDefault<UAshlarSettings>()->OnSettingChanged().AddLambda([](UObject*, FPropertyChangedEvent& Event)
		{
			if (Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAshlarSettings, EditorTheme))
			{
				AshlarEditor::ApplyEditorTheme();
			}
		});

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(AshlarEditor::TabId, FOnSpawnTab::CreateStatic(&AshlarEditor::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Ashlar"))
			.SetTooltipText(LOCTEXT("TabTooltip", "Ask for native panels: level data, live data through Monid, 3D props"))
			.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());

		// Docked next to Details when it opens.
		FLevelEditorModule& LevelEditor = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
		LayoutHandle = LevelEditor.OnRegisterLayoutExtensions().AddLambda([](FLayoutExtender& Extender)
		{
			Extender.ExtendLayout(FTabId(LevelEditorTabIds::LevelEditorSelectionDetails), ELayoutExtensionPosition::After,
				FTabManager::FTab(AshlarEditor::TabId, ETabState::ClosedTab));
		});

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
		{
			UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"));
			FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("Ashlar"), LOCTEXT("Section", "Ashlar"));
			Section.AddMenuEntry(TEXT("OpenAshlar"), LOCTEXT("Open", "Ashlar"), LOCTEXT("OpenTip", "Open the Ashlar tab"), FSlateIcon(),
				FUIAction(FExecuteAction::CreateStatic(&AshlarEditor::OpenTab)));
		}));

		FString Shot;
		if (FParse::Value(FCommandLine::Get(), TEXT("AshlarEditorShot="), Shot))
		{
			ShotFile = FPaths::ConvertRelativePathToFull(Shot);
			FParse::Value(FCommandLine::Get(), TEXT("AshlarEditorPrompt="), ShotPrompt);
			ShotTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FAshlarEditorModule::TickShot), 0.5f);
		}
	}

	virtual void ShutdownModule() override
	{
		if (UObjectInitialized())
		{
			GetMutableDefault<UAshlarSettings>()->OnSettingChanged().Remove(SettingsHandle);
		}
		if (ShotTicker.IsValid())
		{
			FTSTicker::RemoveTicker(ShotTicker);
		}
		if (FLevelEditorModule* LevelEditor = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor")))
		{
			LevelEditor->OnRegisterLayoutExtensions().Remove(LayoutHandle);
		}
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(AshlarEditor::TabId);
		}
	}

private:
	bool TickShot(float DeltaTime)
	{
		ShotClock += DeltaTime;
		switch (ShotStage)
		{
		case 0:
			if (ShotClock > 12.f && GEditor && FGlobalTabmanager::Get()->GetRootWindow().IsValid())
			{
				FGlobalTabmanager::Get()->GetRootWindow()->Maximize();
				AshlarEditor::OpenTab();
				ShotStage = 1;
				ShotClock = 0.f;
			}
			break;
		case 1:
			if (ShotClock > 2.f)
			{
				FString CaptureFile;
				if (!ShotPrompt.IsEmpty() && FParse::Value(FCommandLine::Get(), TEXT("AshlarEditorCapture="), CaptureFile))
				{
					// Record the answer as a replay too (Ashlar.Capture saves it when it is done).
					GEngine->Exec(nullptr, *FString::Printf(TEXT("Ashlar.Capture %s %s"), *CaptureFile, *ShotPrompt));
				}
				else if (!ShotPrompt.IsEmpty())
				{
					if (const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel())
					{
						Panel->Submit(ShotPrompt);
					}
				}
				ShotStage = 2;
				ShotClock = 0.f;
			}
			break;
		case 2:
		{
			const TSharedPtr<SAshlarChatPanel> Panel = SAshlarChatPanel::GetLastPanel();
			const bool bBusy = Panel.IsValid() && Panel->GetConversation()->IsBusy();
			if ((!bBusy && ShotClock > 6.f) || ShotClock > 120.f)
			{
				const bool bSaved = AshlarEditor::SaveEditorWindow(ShotFile);
				UE_LOG(LogAshlarChat, Display, TEXT("Editor screenshot %s: %s"), bSaved ? TEXT("saved") : TEXT("FAILED"), *ShotFile);
				ShotStage = 3;
				if (FParse::Param(FCommandLine::Get(), TEXT("AshlarEditorShotExit")))
				{
					FPlatformMisc::RequestExit(false, TEXT("AshlarEditorShot"));
				}
				return false;
			}
			break;
		}
		default:
			return false;
		}
		return true;
	}

	FDelegateHandle LayoutHandle;
	FDelegateHandle SettingsHandle;
	FTSTicker::FDelegateHandle ShotTicker;
	FString ShotFile;
	FString ShotPrompt;
	float ShotClock = 0.f;
	int32 ShotStage = 0;
};

IMPLEMENT_MODULE(FAshlarEditorModule, AshlarEditor)

static FAutoConsoleCommand GAshlarBuildModelMaterial(
	TEXT("Ashlar.BuildModelMaterial"),
	TEXT("Writes the plugin's model material (Plugins/Ashlar/Content/Materials/M_AshlarModel)"),
	FConsoleCommandDelegate::CreateStatic(&AshlarBuildModelMaterial));

#undef LOCTEXT_NAMESPACE
