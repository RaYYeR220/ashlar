#include "AshlarLang.h"
#include "AshlarRegexEngine.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <ashlar/ashlar.h>

#include <algorithm>
#include <string>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace AshlarLangTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** spec/libraries/<Name> in the repository that holds the plugin, else the plugin's own copy (Resources/Libraries). */
	static FString SpecPath(const TCHAR* Name)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar"));
		const FString PluginDir = Plugin.IsValid() ? Plugin->GetBaseDir() : FPaths::ProjectPluginsDir() / TEXT("Ashlar");
		const FString InRepository = FPaths::ConvertRelativePathToFull(PluginDir / TEXT("../../../spec/libraries") / Name);
		return FPaths::FileExists(InRepository) ? InRepository : FPaths::ConvertRelativePathToFull(PluginDir / TEXT("Resources/Libraries") / Name);
	}

	static std::string TypeOf(const ashlar::RenderNode& Node)
	{
		return Node.element ? Node.element->typeName : std::string();
	}
}

using namespace AshlarLangTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarLangStreamingRenderTest, "Ashlar.Lang.StreamingRender", AshlarLangTests::TestFlags)
bool FAshlarLangStreamingRenderTest::RunTest(const FString&)
{
	TArray<uint8> SpecBytes;
	const FString Path = SpecPath(TEXT("openui-chat.spec.json"));
	if (!TestTrue(FString::Printf(TEXT("read %s"), *Path), FFileHelper::LoadFileToArray(SpecBytes, *Path)))
	{
		return false;
	}

	const ashlar::Library::LoadResult Loaded = ashlar::Library::fromSpecJson(
		std::string_view(reinterpret_cast<const char*>(SpecBytes.GetData()), static_cast<size_t>(SpecBytes.Num())));
	if (!TestTrue(TEXT("library loads"), Loaded.library != nullptr))
	{
		AddError(AshlarLang::ToFString(Loaded.error));
		return false;
	}
	TestTrue(TEXT("root component"), Loaded.library->root() == "Card");

	const std::string Program =
		"root = Card([header, intro, chart])\n"
		"header = CardHeader(\"Q3 revenue\", \"By quarter, in thousands\")\n"
		"intro = TextContent(\"Revenue grew **18%** \xE2\x80\x94 led by Europe.\")\n"
		"chart = BarChart([\"Q1\", \"Q2\", \"Q3\"], [Series(\"Revenue\", [42, 51, 63])])\n";

	ashlar::ErrorList LastErrors;
	int32 ErrorReports = 0;
	ashlar::RuntimeOptions Options;
	Options.callbacks.onError = [&LastErrors, &ErrorReports](const ashlar::ErrorList& Errors)
	{
		LastErrors = Errors;
		++ErrorReports;
	};
	ashlar::Runtime Runtime(Loaded.library, Options);

	// Stream the program one character at a time, as a model would.
	bool bMounted = false;
	bool bRootKeyStable = true;
	bool bRevisionMonotonic = true;
	std::string RootKey;
	std::uint64_t LastRevision = 0;
	size_t MaxNodes = 0;
	int32 RendersWithTree = 0;
	for (size_t Length = 1; Length <= Program.size(); ++Length)
	{
		const ashlar::RenderTree& Tree = Runtime.render(std::string_view(Program).substr(0, Length), true);
		if (bMounted)
		{
			Runtime.commit();
		}
		else
		{
			Runtime.mount();
			bMounted = true;
		}

		bRevisionMonotonic &= Tree.revision >= LastRevision;
		LastRevision = Tree.revision;
		if (!Tree.nodes.empty())
		{
			++RendersWithTree;
			if (RootKey.empty())
			{
				RootKey = Tree.nodes[0].key;
			}
			bRootKeyStable &= Tree.nodes[0].key == RootKey;
		}
		MaxNodes = std::max(MaxNodes, Tree.nodes.size());
	}
	TestTrue(TEXT("tree appears while streaming"), RendersWithTree > 0);
	TestTrue(TEXT("root key stable while streaming"), bRootKeyStable);
	TestTrue(TEXT("revision never decreases"), bRevisionMonotonic);

	// Generation finished.
	const ashlar::RenderTree& Final = Runtime.render(Program, false);
	Runtime.commit();

	if (!TestTrue(TEXT("root is an element"), Final.root.isElement()) || !TestEqual(TEXT("node count"), static_cast<int32>(Final.nodes.size()), 5))
	{
		return false;
	}
	const std::vector<std::string> Expected = { "Card", "CardHeader", "TextContent", "BarChart", "Series" };
	for (size_t Index = 0; Index < Expected.size(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("node %d is %hs"), static_cast<int32>(Index), Expected[Index].c_str()), TypeOf(Final.nodes[Index]) == Expected[Index]);
	}
	TestEqual(TEXT("root key"), AshlarLang::ToFString(Final.nodes[0].key), AshlarLang::ToFString(RootKey));
	TestTrue(TEXT("children of the card"), Final.nodes[0].children.size() == 3);
	TestTrue(TEXT("nothing removed"), Final.removed.empty());
	TestTrue(TEXT("max nodes while streaming"), MaxNodes == 5);

	const ashlar::Element& Header = *Final.nodes[1].element;
	const ashlar::Value* Title = Header.props.find("title");
	TestTrue(TEXT("header title"), Title && Title->isString() && Title->asString() == "Q3 revenue");

	const ashlar::Value* Text = Final.nodes[2].element->props.find("text");
	TestEqual(TEXT("UTF-8 text survives"), Text && Text->isString() ? AshlarLang::ToFString(Text->asString()) : FString(),
		FString(TEXT("Revenue grew **18%** \u2014 led by Europe.")));

	const ashlar::Value* Labels = Final.nodes[3].element->props.find("labels");
	TestTrue(TEXT("chart labels"), Labels && Labels->isArray() && Labels->asArray().size() == 3);
	const ashlar::Value* Values = Final.nodes[4].element->props.find("values");
	TestTrue(TEXT("series values"), Values && Values->isArray() && Values->asArray().size() == 3 && Values->asArray()[2].asNumber() == 63.0);

	// Same input again: memoized, same revision, nothing marked as changed.
	const std::uint64_t Revision = Final.revision;
	const ashlar::RenderTree& Again = Runtime.render(Program, false);
	TestTrue(TEXT("memoized render"), Again.revision == Revision);
	TestTrue(TEXT("no change flags on an identical render"),
		std::none_of(Again.nodes.begin(), Again.nodes.end(), [](const ashlar::RenderNode& Node) { return Node.added || Node.selfChanged; }));

	TestTrue(TEXT("no errors after completion"), LastErrors.empty());
	if (!LastErrors.empty())
	{
		for (const ashlar::Error& Error : LastErrors)
		{
			AddInfo(AshlarLang::ToFString(Error.code + ": " + Error.message));
		}
	}
	Runtime.unmount();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarLangRegexTest, "Ashlar.Lang.RegexEngine", AshlarLangTests::TestFlags)
bool FAshlarLangRegexTest::RunTest(const FString&)
{
	FAshlarRegexEngine Engine;
	bool bOk = false;

	TestTrue(TEXT("anchored match"), Engine.search("^[a-z]+$", "abc", bOk) && bOk);
	TestFalse(TEXT("anchored mismatch"), Engine.search("^[a-z]+$", "abc1", bOk));
	TestTrue(TEXT("mismatch still compiles"), bOk);
	TestTrue(TEXT("search anywhere"), Engine.search("\\d{3}-\\d{4}", "call 555-1234 now", bOk));
	TestTrue(TEXT("UTF-8 text"), Engine.search("^caf\xC3\xA9$", "caf\xC3\xA9", bOk) && bOk);
	TestFalse(TEXT("invalid pattern"), Engine.search("([a-z", "abc", bOk));
	TestFalse(TEXT("invalid pattern reported"), bOk);

	// Through the core's validator: the `pattern` rule uses the injected engine.
	ashlar::Object Rules;
	Rules.set("pattern", ashlar::Value("^[A-Z]{3}-\\d+$"));
	const std::vector<ashlar::ValidationRule> Parsed = ashlar::parseStructuredRules(ashlar::Value(Rules));
	ashlar::ValidationOptions Options;
	Options.regex = &Engine;
	TestFalse(TEXT("valid value passes"), ashlar::validate(ashlar::Value("ABC-42"), Parsed, Options).has_value());
	TestTrue(TEXT("invalid value fails"), ashlar::validate(ashlar::Value("abc-42"), Parsed, Options).has_value());
	return true;
}

#endif
