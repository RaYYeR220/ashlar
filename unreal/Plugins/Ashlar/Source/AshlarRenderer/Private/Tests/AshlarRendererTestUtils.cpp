#include "Tests/AshlarRendererTestUtils.h"

#include "AshlarLang.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SAshlarNodeHost.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

namespace AshlarTestUtils
{
	static FString PluginDir()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar"));
		return FPaths::ConvertRelativePathToFull(Plugin.IsValid() ? Plugin->GetBaseDir() : FPaths::ProjectPluginsDir() / TEXT("Ashlar"));
	}

	static bool InRepository()
	{
		const FString Repo = FPaths::ConvertRelativePathToFull(PluginDir() / TEXT("../../.."));
		return FPaths::DirectoryExists(Repo / TEXT("spec/libraries")) && FPaths::DirectoryExists(Repo / TEXT("core/include"));
	}

	FString RepoDir()
	{
		static const FString Dir = InRepository()
			? FPaths::ConvertRelativePathToFull(PluginDir() / TEXT("../../.."))
			: PluginDir() / TEXT("Resources/TestData");
		return Dir;
	}

	FString ResultsPath(const TCHAR* File)
	{
		return InRepository() ? RepoDir() / TEXT("results") / File : FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()) / TEXT("Ashlar") / File;
	}

	std::shared_ptr<const ashlar::Library> LibraryAt(const FString& RepoRelativeSpec)
	{
		static TMap<FString, std::shared_ptr<const ashlar::Library>> Cache;
		if (const std::shared_ptr<const ashlar::Library>* Found = Cache.Find(RepoRelativeSpec))
		{
			return *Found;
		}
		FString Json;
		std::shared_ptr<const ashlar::Library> Loaded;
		if (FFileHelper::LoadFileToString(Json, *(RepoDir() / RepoRelativeSpec)))
		{
			Loaded = AshlarLibraries::FromSpecJson(Json);
		}
		Cache.Add(RepoRelativeSpec, Loaded);
		return Loaded;
	}

	TSharedRef<SAshlarSurface> MakeSurface(std::shared_ptr<const ashlar::Library> Library, TSharedPtr<ashlar::ToolProvider> Tools)
	{
		TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).CustomLibrary(Library).RevealSeconds(0.f).Scrollable(false);
		if (Tools.IsValid())
		{
			Surface->SetToolProvider(Tools);
		}
		return Surface;
	}

	/** Token-sized pieces (2-7 characters, deterministic), roughly what a model streams. */
	static TArray<FString> TokenChunks(const FString& Text)
	{
		TArray<FString> Out;
		uint32 State = 2166136261u;
		int32 Index = 0;
		while (Index < Text.Len())
		{
			State = State * 1664525u + 1013904223u;
			const int32 Length = FMath::Min(2 + static_cast<int32>((State >> 16) % 6), Text.Len() - Index);
			Out.Add(Text.Mid(Index, Length));
			Index += Length;
		}
		return Out;
	}

	static TArray<FString> LineChunks(const FString& Text)
	{
		TArray<FString> Out;
		int32 Start = 0;
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			if (Text[Index] == TEXT('\n'))
			{
				Out.Add(Text.Mid(Start, Index + 1 - Start));
				Start = Index + 1;
			}
		}
		if (Start < Text.Len())
		{
			Out.Add(Text.Mid(Start));
		}
		return Out;
	}

	TArray<FProgram> KitchenSinks()
	{
		TArray<FProgram> Out;
		const FString Dir = RepoDir() / TEXT("unreal/AshlarDemo/Programs");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.oui")), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *(Dir / File)))
			{
				continue;
			}
			Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
			const FString Spec = File.StartsWith(TEXT("playground")) ? TEXT("spec/libraries/openui-playground.spec.json") : TEXT("spec/libraries/openui-chat.spec.json");
			Out.Add({ FPaths::GetBaseFilename(File) + TEXT("/tokens"), Text, Spec, TokenChunks(Text) });
			Out.Add({ FPaths::GetBaseFilename(File) + TEXT("/lines"), Text, Spec, LineChunks(Text) });
		}
		return Out;
	}

	TArray<FProgram> Replays()
	{
		TArray<FProgram> Out;
		const FString Dir = RepoDir() / TEXT("unreal/AshlarDemo/Replays");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			FString Json;
			TSharedPtr<FJsonObject> Object;
			if (!FFileHelper::LoadFileToString(Json, *(Dir / File)) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) || !Object.IsValid())
			{
				continue;
			}
			FProgram& Program = Out.AddDefaulted_GetRef();
			Program.Name = TEXT("replay/") + FPaths::GetBaseFilename(File);
			Program.LibrarySpec = Object->GetStringField(TEXT("library")) == TEXT("playground")
				? TEXT("spec/libraries/openui-playground.spec.json") : TEXT("spec/libraries/openui-chat.spec.json");
			for (const TSharedPtr<FJsonValue>& Chunk : Object->GetArrayField(TEXT("chunks")))
			{
				Program.Chunks.Add(Chunk->AsString());
				Program.Source += Chunk->AsString();
			}
		}
		return Out;
	}

	TArray<FProgram> SampleCorpus()
	{
		TArray<FProgram> Out;
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *(RepoDir() / TEXT("tools/reference/out/sample.jsonl"))))
		{
			return Out;
		}
		for (const FString& Line : Lines)
		{
			TSharedPtr<FJsonObject> Object;
			if (Line.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Object) || !Object.IsValid())
			{
				continue;
			}
			FProgram& Program = Out.AddDefaulted_GetRef();
			Program.Name = TEXT("sample/") + Object->GetStringField(TEXT("id"));
			Program.LibrarySpec = Object->GetStringField(TEXT("library"));
			for (const TSharedPtr<FJsonValue>& Chunk : Object->GetArrayField(TEXT("chunks")))
			{
				Program.Chunks.Add(Chunk->AsString());
				Program.Source += Chunk->AsString();
			}
		}
		return Out;
	}

	static void Walk(const TSharedRef<SWidget>& Widget, const FString& ParentHost, TMap<FString, int32>& Counters, TArray<FHostEntry>& Out)
	{
		FString Parent = ParentHost;
		if (Widget->GetType() == FName("SAshlarNodeHost"))
		{
			const TSharedRef<SAshlarNodeHost> Host = StaticCastSharedRef<SAshlarNodeHost>(Widget);
			FHostEntry& Entry = Out.AddDefaulted_GetRef();
			Entry.Key = AshlarLang::ToFString(Host->GetKey());
			Entry.Type = Host->GetType();
			Entry.Parent = ParentHost;
			Entry.Order = Counters.FindOrAdd(ParentHost)++;
			Parent = Entry.Key;
		}
		// A switcher (tabs) reports only its active page as a child; walk every page.
		if (Widget->GetType() == FName("SWidgetSwitcher"))
		{
			const TSharedRef<SWidgetSwitcher> Switcher = StaticCastSharedRef<SWidgetSwitcher>(Widget);
			for (int32 Index = 0; Index < Switcher->GetNumWidgets(); ++Index)
			{
				if (const TSharedPtr<SWidget> Page = Switcher->GetWidget(Index))
				{
					Walk(Page.ToSharedRef(), Parent, Counters, Out);
				}
			}
			return;
		}
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			Walk(Children->GetChildAt(Index), Parent, Counters, Out);
		}
	}

	TArray<FHostEntry> HostTree(const TSharedRef<SWidget>& Root)
	{
		TArray<FHostEntry> Out;
		TMap<FString, int32> Counters;
		Walk(Root, FString(), Counters, Out);
		return Out;
	}

	TSharedPtr<SWidget> FindWidgetOfType(const TSharedRef<SWidget>& Root, const FName& Type)
	{
		if (Root->GetType() == Type)
		{
			return Root;
		}
		if (Root->GetType() == FName("SWidgetSwitcher"))
		{
			const TSharedRef<SWidgetSwitcher> Switcher = StaticCastSharedRef<SWidgetSwitcher>(Root);
			for (int32 Index = 0; Index < Switcher->GetNumWidgets(); ++Index)
			{
				const TSharedPtr<SWidget> Page = Switcher->GetWidget(Index);
				if (TSharedPtr<SWidget> Found = Page.IsValid() ? FindWidgetOfType(Page.ToSharedRef(), Type) : nullptr)
				{
					return Found;
				}
			}
			return nullptr;
		}
		FChildren* Children = Root->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (TSharedPtr<SWidget> Found = FindWidgetOfType(Children->GetChildAt(Index), Type))
			{
				return Found;
			}
		}
		return nullptr;
	}

	bool WriteJson(const FString& Path, const TSharedRef<FJsonObject>& Object)
	{
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Object, Writer);
		return FFileHelper::SaveStringToFile(Text + TEXT("\n"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
}
