#include "AshlarRuntimeModule.h"

#include "AshlarSettings.h"
#include "Modules/ModuleManager.h"
#include "Theme/AshlarStyle.h"

DEFINE_LOG_CATEGORY(LogAshlar);

void FAshlarRuntimeModule::StartupModule()
{
	FAshlarStyle::Initialize();
	if (const UAshlarSettings* Settings = GetDefault<UAshlarSettings>())
	{
		FAshlarStyle::SetTheme(Settings->Theme == EAshlarThemeSetting::Dark ? EAshlarTheme::Dark : EAshlarTheme::Light);
	}
}

void FAshlarRuntimeModule::ShutdownModule()
{
	FAshlarStyle::Shutdown();
}

IMPLEMENT_MODULE(FAshlarRuntimeModule, AshlarRuntime)
