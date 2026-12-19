#include "Framework/Docking/TabManager.h"
#include "Modules/ModuleManager.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "AshlarEditor"

namespace AshlarEditor
{
	static const FName TabId(TEXT("Ashlar"));
}

/** Editor integration. For now it only owns the "Ashlar" tab, which will host the live renderer. */
class FAshlarEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(AshlarEditor::TabId,
			FOnSpawnTab::CreateStatic(&FAshlarEditorModule::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Ashlar"))
			.SetTooltipText(LOCTEXT("TabTooltip", "Native OpenUI renderer"))
			.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());
	}

	virtual void ShutdownModule() override
	{
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(AshlarEditor::TabId);
		}
	}

private:
	static TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& Args)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SBorder)
				.BorderImage(FAshlarStyle::BrushAttr("Ashlar.Surface.Background"))
				.Padding(AshlarTokens::SpaceXl)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(FAshlarStyle::Font(EAshlarText::BodySm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					.Text(LOCTEXT("Placeholder", "The live renderer will appear here."))
				]
			];
	}
};

IMPLEMENT_MODULE(FAshlarEditorModule, AshlarEditor)

#undef LOCTEXT_NAMESPACE
