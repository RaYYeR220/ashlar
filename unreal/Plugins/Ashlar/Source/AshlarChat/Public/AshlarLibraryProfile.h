// What a conversation renders with and teaches the model: a LibrarySpec, the runtime library
// and view registry built from it, and the official prompt options of that library.
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentRegistry.h"
#include "AshlarTypes.h"

#include <ashlar/library.h>
#include <ashlar/prompt.h>
#include <ashlar/value.h>

#include <memory>
#include <string>

namespace ashlar
{
	class AuthoredLibrary;
}

class FAshlarToolHub;

struct ASHLARCHAT_API FAshlarLibraryProfile
{
	/** Short id ("openui-chat", "ashlar-unreal"); written to stored messages as library=<id>. */
	FString Id;
	/** The LibrarySpec (components, groups, actions, JSON Schema). */
	ashlar::Value Spec;
	std::shared_ptr<const ashlar::Library> Library;
	TSharedPtr<const FAshlarComponentRegistry> Registry;
	/** The library's official prompt options (examples, rules). */
	ashlar::PromptOptions BaseOptions;
	/** Rules the host adds (appended after the official ones). */
	TArray<FString> ExtraRules;

	bool IsValid() const { return Library != nullptr; }

	/** openui-chat or openui-playground with react-ui's prompt options. */
	static FAshlarLibraryProfile Standard(EAshlarLibrary Library);
};

namespace AshlarPrompt
{
	/** The official prompt options of a standard library (Resources/Libraries/prompt-options.json). */
	ASHLARCHAT_API ashlar::PromptOptions OfficialOptions(EAshlarLibrary Library);

	/** The options sent for a profile with these tools: official options, the tools, and every rule. */
	ASHLARCHAT_API ashlar::PromptOptions OptionsFor(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools);

	/** generateSystemPrompt(spec, OptionsFor(...)). */
	ASHLARCHAT_API FString SystemPrompt(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools);

	/**
	 * The OpenUI Gateway's `]]>openui:config` system message (cloud mode): the library and the
	 * options the Gateway reads (examples, preamble, rules); tools travel as instructions.
	 */
	ASHLARCHAT_API FString CloudConfig(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools, FString* OutError = nullptr);

	/** SHA-256 hex of a prompt (recorded with replays). */
	ASHLARCHAT_API FString Hash(const FString& Prompt);
}

namespace AshlarSpec
{
	/** A prop of an existing component that new components should be accepted in ("Card", "children"). */
	struct FSlot
	{
		FString Component;
		FString Prop;
	};

	/**
	 * Adds the components, actions and functions of an authored library (LibraryBuilder) to a
	 * LibrarySpec read from disk, as lang-core's `extend({add: [{component, slots}]})` would:
	 * the new components join the listed slots (schema unions and the parents' signatures), and
	 * their groups are appended. Returns null with OutError set when the result is not usable.
	 */
	ASHLARCHAT_API ashlar::Value Extend(const ashlar::Value& BaseSpec, const ashlar::AuthoredLibrary& Additions,
		const TArray<FSlot>& Slots, FString* OutError = nullptr);

	/**
	 * A signature with `Name` added to the component union of one prop:
	 * `Card(children: (A | B)[], x?: T)` + Z -> `Card(children: (A | B | Z)[], x?: T)`.
	 * Returns the signature unchanged when the prop is not found.
	 */
	ASHLARCHAT_API FString AddToSignatureUnion(const FString& Signature, const FString& Prop, const FString& Name);
}
