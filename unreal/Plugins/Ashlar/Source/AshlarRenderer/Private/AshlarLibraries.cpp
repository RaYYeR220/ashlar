#include "AshlarLibraries.h"

#include "AshlarLang.h"
#include "AshlarRenderer.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	std::shared_ptr<const ashlar::Library> Load(EAshlarLibrary Library)
	{
		FString Json;
		const FString Path = AshlarLibraries::SpecPath(Library);
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			UE_LOG(LogAshlarRenderer, Error, TEXT("Cannot read the component library %s"), *Path);
			return nullptr;
		}
		FString Error;
		std::shared_ptr<const ashlar::Library> Loaded = AshlarLibraries::FromSpecJson(Json, &Error);
		if (!Loaded)
		{
			UE_LOG(LogAshlarRenderer, Error, TEXT("Invalid component library %s: %s"), *Path, *Error);
		}
		return Loaded;
	}
}

namespace AshlarLibraries
{
	FString SpecPath(EAshlarLibrary Library)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar"));
		const FString Dir = Plugin.IsValid() ? Plugin->GetBaseDir() : FPaths::ProjectPluginsDir() / TEXT("Ashlar");
		const TCHAR* File = Library == EAshlarLibrary::Playground ? TEXT("openui-playground.spec.json") : TEXT("openui-chat.spec.json");
		return FPaths::ConvertRelativePathToFull(Dir / TEXT("Resources/Libraries") / File);
	}

	std::shared_ptr<const ashlar::Library> Get(EAshlarLibrary Library)
	{
		check(IsInGameThread());
		static std::shared_ptr<const ashlar::Library> Chat;
		static std::shared_ptr<const ashlar::Library> Playground;
		std::shared_ptr<const ashlar::Library>& Slot = Library == EAshlarLibrary::Playground ? Playground : Chat;
		if (!Slot)
		{
			Slot = Load(Library);
		}
		return Slot;
	}

	std::shared_ptr<const ashlar::Library> FromSpecJson(const FString& Json, FString* OutError)
	{
		const std::string Utf8 = AshlarLang::ToUtf8(Json);
		ashlar::Library::LoadResult Result = ashlar::Library::fromSpecJson(Utf8);
		if (!Result.library && OutError)
		{
			*OutError = AshlarLang::ToFString(Result.error);
		}
		return Result.library;
	}
}
