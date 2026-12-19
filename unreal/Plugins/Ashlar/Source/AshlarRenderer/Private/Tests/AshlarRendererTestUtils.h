// Helpers shared by the renderer tests: repository paths, program sources, the Slate widget tree
// as the reconciler built it, and JSON output into results/.
#pragma once

#include "CoreMinimal.h"
#include "AshlarLibraries.h"
#include "SAshlarSurface.h"

#include <memory>
#include <string>

namespace ashlar
{
	class ToolProvider;
}

namespace AshlarTestUtils
{
	/**
	 * The repository that holds the plugin (unreal/Plugins/Ashlar/../../..). A packaged plugin has no
	 * repository around it; it carries the files the tests read in Resources/TestData, laid out the
	 * same way (spec/..., unreal/AshlarDemo/Programs, ...), and that folder is returned instead.
	 */
	FString RepoDir();
	/** results/<File> in the repository; Saved/Ashlar/<File> in the project for a packaged plugin. */
	FString ResultsPath(const TCHAR* File);

	/** A library by spec path relative to the repository ("spec/libraries/openui-chat.spec.json"). */
	std::shared_ptr<const ashlar::Library> LibraryAt(const FString& RepoRelativeSpec);

	/** A surface for tests: no reveal, no scrolling, the given library. */
	TSharedRef<SAshlarSurface> MakeSurface(std::shared_ptr<const ashlar::Library> Library, TSharedPtr<ashlar::ToolProvider> Tools = nullptr);

	struct FProgram
	{
		FString Name;
		FString Source;
		/** Repository-relative spec path. */
		FString LibrarySpec;
		TArray<FString> Chunks;
	};

	/** unreal/AshlarDemo/Programs/*.oui, each in two chunkings (token-sized and line by line). */
	TArray<FProgram> KitchenSinks();
	/** unreal/AshlarDemo/Replays/*.json: recorded model streams with their real chunks. */
	TArray<FProgram> Replays();
	/** tools/reference/out/sample.jsonl: the reference corpus sample with its chunks. */
	TArray<FProgram> SampleCorpus();

	/** One node host in the Slate hierarchy: key, type, the nearest host above, order under it. */
	struct FHostEntry
	{
		FString Key;
		FString Type;
		FString Parent;
		int32 Order = 0;

		bool operator==(const FHostEntry& Other) const
		{
			return Key == Other.Key && Type == Other.Type && Parent == Other.Parent && Order == Other.Order;
		}
	};

	/** Every SAshlarNodeHost under `Root` (all children, including inactive tabs). */
	TArray<FHostEntry> HostTree(const TSharedRef<SWidget>& Root);

	/** The first widget of a Slate type (by GetType name) under `Root`. */
	TSharedPtr<SWidget> FindWidgetOfType(const TSharedRef<SWidget>& Root, const FName& Type);

	bool WriteJson(const FString& Path, const TSharedRef<class FJsonObject>& Object);
}
