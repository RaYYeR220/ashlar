#include "AshlarLibraryProfile.h"

#include "AshlarChat.h"
#include "AshlarLang.h"
#include "AshlarLibraries.h"
#include "AshlarToolSet.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "Theme/AshlarStyle.h"

#include <ashlar/authoring.h>
#include <ashlar/json.h>

namespace
{
	ashlar::Value LoadJsonFile(const FString& Path)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			UE_LOG(LogAshlarChat, Error, TEXT("Could not read %s"), *Path);
			return ashlar::Value();
		}
		ashlar::json::ParseError Error;
		const std::optional<ashlar::Value> Parsed = ashlar::json::parse(AshlarLang::ToUtf8(Text), &Error);
		if (!Parsed)
		{
			UE_LOG(LogAshlarChat, Error, TEXT("%s is not valid JSON: %s"), *Path, *AshlarLang::ToFString(Error.message));
			return ashlar::Value();
		}
		return *Parsed;
	}

	const ashlar::Object& EmptyObject()
	{
		static const ashlar::Object Empty;
		return Empty;
	}

	const ashlar::Object& ObjectOf(const ashlar::Value* Value)
	{
		const ashlar::Object* Object = Value ? Value->asObjectPtr() : nullptr;
		return Object ? *Object : EmptyObject();
	}

	/** Base entries, then every addition whose key the base does not have. */
	ashlar::Value MergeObjects(const ashlar::Value* Base, const ashlar::Value* Additions)
	{
		ashlar::Object Out = ObjectOf(Base);
		for (const ashlar::Object::Entry& Entry : ObjectOf(Additions))
		{
			if (!Out.contains(Entry.first))
			{
				Out.set(Entry.first, Entry.second);
			}
		}
		return ashlar::Value(std::move(Out));
	}

	ashlar::Value MergeArrays(const ashlar::Value* Base, const ashlar::Value* Additions, bool bUnique)
	{
		ashlar::Array Out;
		if (const ashlar::Array* Items = Base ? Base->asArrayPtr() : nullptr)
		{
			Out = *Items;
		}
		if (const ashlar::Array* Items = Additions ? Additions->asArrayPtr() : nullptr)
		{
			for (const ashlar::Value& Item : *Items)
			{
				const bool bPresent = bUnique && std::any_of(Out.begin(), Out.end(), [&Item](const ashlar::Value& Existing)
				{
					return Existing.isString() && Item.isString() && Existing.asString() == Item.asString();
				});
				if (!bPresent)
				{
					Out.push_back(Item);
				}
			}
		}
		return ashlar::Value(std::move(Out));
	}

	ashlar::Value WithField(const ashlar::Value& Object, const std::string& Key, ashlar::Value Field)
	{
		ashlar::Object Out = ObjectOf(&Object);
		Out.set(Key, std::move(Field));
		return ashlar::Value(std::move(Out));
	}

	ashlar::Value RefTo(const std::string& Name)
	{
		ashlar::Object Ref;
		Ref.set("$ref", ashlar::Value("#/$defs/" + Name));
		return ashlar::Value(std::move(Ref));
	}

	/** `{type: array, items: {anyOf: [...]}}` (or a single $ref) with refs to `Names` added. */
	ashlar::Value AddRefsToSlot(const ashlar::Value& PropSchema, const TArray<std::string>& Names)
	{
		const ashlar::Value* Items = PropSchema.find("items");
		const bool bArray = Items != nullptr;
		const ashlar::Value& Union = bArray ? *Items : PropSchema;

		ashlar::Array Options;
		if (const ashlar::Value* AnyOf = Union.find("anyOf"); AnyOf && AnyOf->isArray())
		{
			Options = AnyOf->asArray();
		}
		else if (Union.find("$ref"))
		{
			Options.push_back(Union);
		}
		for (const std::string& Name : Names)
		{
			Options.push_back(RefTo(Name));
		}
		ashlar::Object NewUnion;
		NewUnion.set("anyOf", ashlar::Value(std::move(Options)));
		return bArray ? WithField(PropSchema, "items", ashlar::Value(std::move(NewUnion))) : ashlar::Value(std::move(NewUnion));
	}
}

FAshlarLibraryProfile FAshlarLibraryProfile::Standard(EAshlarLibrary InLibrary)
{
	FAshlarLibraryProfile Profile;
	Profile.Id = InLibrary == EAshlarLibrary::Chat ? TEXT("openui-chat") : TEXT("openui-playground");
	Profile.Spec = LoadJsonFile(AshlarLibraries::SpecPath(InLibrary));
	Profile.Library = AshlarLibraries::Get(InLibrary);
	Profile.Registry = FAshlarComponentRegistry::CreateStandard();
	Profile.BaseOptions = AshlarPrompt::OfficialOptions(InLibrary);
	return Profile;
}

namespace AshlarPrompt
{
	ashlar::PromptOptions OfficialOptions(EAshlarLibrary Library)
	{
		static const ashlar::Value All = LoadJsonFile(FAshlarStyle::ResourcePath(TEXT("Libraries/prompt-options.json")));
		const ashlar::Value* Options = All.find(Library == EAshlarLibrary::Chat ? "openuiChatPromptOptions" : "openuiPromptOptions");
		return Options ? ashlar::PromptOptions::fromJson(*Options) : ashlar::PromptOptions();
	}

	ashlar::PromptOptions OptionsFor(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools)
	{
		ashlar::PromptOptions Options = Profile.BaseOptions;
		std::vector<std::string> Rules = Options.additionalRules.value_or(std::vector<std::string>());
		for (const FString& Rule : Profile.ExtraRules)
		{
			Rules.push_back(AshlarLang::ToUtf8(Rule));
		}
		if (Tools)
		{
			ashlar::Array Specs = Tools->GetProgramToolSpecs();
			if (!Specs.empty())
			{
				Options.tools = std::move(Specs);
			}
			for (const FString& Rule : Tools->GetPromptRules())
			{
				Rules.push_back(AshlarLang::ToUtf8(Rule));
			}
		}
		if (!Rules.empty())
		{
			Options.additionalRules = std::move(Rules);
		}
		return Options;
	}

	FString SystemPrompt(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools)
	{
		return AshlarLang::ToFString(ashlar::generateSystemPrompt(Profile.Spec, OptionsFor(Profile, Tools)));
	}

	FString CloudConfig(const FAshlarLibraryProfile& Profile, const FAshlarToolHub* Tools, FString* OutError)
	{
		ashlar::PromptOptions Full = OptionsFor(Profile, Tools);
		ashlar::PromptOptions Wire;
		Wire.examples = Full.examples;
		Wire.preamble = Full.preamble;
		Wire.additionalRules = Full.additionalRules;

		std::string Instructions;
		if (Full.tools && !Full.tools->empty())
		{
			Instructions = "Tools available to Query() and Mutation() (name, description, input and output JSON Schema):\n"
				+ ashlar::json::write(ashlar::Value(*Full.tools));
		}
		ashlar::CloudConfigRequest Request;
		Request.library = &Profile.Spec;
		Request.promptOptions = std::move(Wire);
		Request.instructions = std::move(Instructions);
		const ashlar::PromptResult Result = ashlar::generateCloudConfig(Request);
		if (!Result.ok())
		{
			if (OutError)
			{
				*OutError = AshlarLang::ToFString(Result.error);
			}
			return FString();
		}
		return AshlarLang::ToFString(Result.text);
	}

	FString Hash(const FString& Prompt)
	{
		const std::string Utf8 = AshlarLang::ToUtf8(Prompt);
		FSHA256Signature Signature;
		if (!FPlatformMisc::GetSHA256Signature(Utf8.data(), static_cast<uint32>(Utf8.size()), Signature))
		{
			return FMD5::HashBytes(reinterpret_cast<const uint8*>(Utf8.data()), static_cast<int32>(Utf8.size()));
		}
		return Signature.ToString().ToLower();
	}
}

namespace AshlarSpec
{
	FString AddToSignatureUnion(const FString& Signature, const FString& Prop, const FString& Name)
	{
		const int32 Open = Signature.Find(TEXT("("));
		if (Open == INDEX_NONE)
		{
			return Signature;
		}

		// Top-level parameters: split at commas outside brackets and strings.
		struct FParam { int32 Start; int32 End; };
		TArray<FParam> Params;
		int32 Depth = 0;
		bool bInString = false;
		int32 Start = Open + 1;
		int32 Close = INDEX_NONE;
		for (int32 Index = Open + 1; Index < Signature.Len(); ++Index)
		{
			const TCHAR Char = Signature[Index];
			if (bInString)
			{
				if (Char == TEXT('\\')) { ++Index; }
				else if (Char == TEXT('"')) { bInString = false; }
				continue;
			}
			if (Char == TEXT('"')) { bInString = true; }
			else if (Char == TEXT('(') || Char == TEXT('[') || Char == TEXT('{')) { ++Depth; }
			else if (Char == TEXT(')') || Char == TEXT(']') || Char == TEXT('}'))
			{
				if (Depth == 0 && Char == TEXT(')'))
				{
					Params.Add({ Start, Index });
					Close = Index;
					break;
				}
				--Depth;
			}
			else if (Char == TEXT(',') && Depth == 0)
			{
				Params.Add({ Start, Index });
				Start = Index + 1;
			}
		}
		if (Close == INDEX_NONE)
		{
			return Signature;
		}

		for (const FParam& Param : Params)
		{
			const FString Text = Signature.Mid(Param.Start, Param.End - Param.Start);
			const int32 Colon = Text.Find(TEXT(":"));
			if (Colon == INDEX_NONE)
			{
				continue;
			}
			FString ParamName = Text.Left(Colon).TrimStartAndEnd();
			ParamName.RemoveFromEnd(TEXT("?"));
			if (ParamName != Prop)
			{
				continue;
			}
			const FString Head = Text.Left(Colon + 1);
			const FString Type = Text.Mid(Colon + 1).TrimStartAndEnd();
			FString NewType;
			if (Type.StartsWith(TEXT("(")) && Type.EndsWith(TEXT(")[]")))
			{
				NewType = Type.LeftChop(3) + TEXT(" | ") + Name + TEXT(")[]");
			}
			else if (Type.EndsWith(TEXT("[]")))
			{
				NewType = TEXT("(") + Type.LeftChop(2) + TEXT(" | ") + Name + TEXT(")[]");
			}
			else
			{
				NewType = Type + TEXT(" | ") + Name;
			}
			return Signature.Left(Param.Start) + Head + TEXT(" ") + NewType + Signature.Mid(Param.End);
		}
		return Signature;
	}

	ashlar::Value Extend(const ashlar::Value& BaseSpec, const ashlar::AuthoredLibrary& Additions, const TArray<FSlot>& Slots, FString* OutError)
	{
		const ashlar::Value Added = Additions.toSpec();
		const ashlar::Value* BaseSchema = BaseSpec.find("schema");
		const ashlar::Value* AddedSchema = Added.find("schema");
		if (!BaseSpec.isObject() || !BaseSchema || !AddedSchema)
		{
			if (OutError)
			{
				*OutError = TEXT("Both specs need a schema");
			}
			return ashlar::Value();
		}

		TArray<std::string> NewComponents;
		for (const ashlar::Object::Entry& Entry : ObjectOf(Added.find("components")))
		{
			if (!ObjectOf(BaseSpec.find("components")).contains(Entry.first))
			{
				NewComponents.Add(Entry.first);
			}
		}

		// Top level: components, groups, functions, actions.
		ashlar::Value Spec = BaseSpec;
		ashlar::Value Components = MergeObjects(BaseSpec.find("components"), Added.find("components"));
		Spec = WithField(Spec, "componentGroups", MergeArrays(BaseSpec.find("componentGroups"), Added.find("componentGroups"), false));
		for (const char* Key : { "functions", "actions" })
		{
			if (BaseSpec.find(Key) || Added.find(Key))
			{
				Spec = WithField(Spec, Key, MergeObjects(BaseSpec.find(Key), Added.find(Key)));
			}
		}

		// Schema: properties, required, $defs, functions, actions.
		ashlar::Value Schema = *BaseSchema;
		Schema = WithField(Schema, "properties", MergeObjects(BaseSchema->find("properties"), AddedSchema->find("properties")));
		Schema = WithField(Schema, "required", MergeArrays(BaseSchema->find("required"), AddedSchema->find("required"), true));
		ashlar::Value Defs = MergeObjects(BaseSchema->find("$defs"), AddedSchema->find("$defs"));
		for (const char* Key : { "functions", "actions" })
		{
			if (BaseSchema->find(Key) || AddedSchema->find(Key))
			{
				Schema = WithField(Schema, Key, MergeObjects(BaseSchema->find(Key), AddedSchema->find(Key)));
			}
		}

		// Slots: the parent's schema union and its signature.
		for (const FSlot& Slot : Slots)
		{
			const std::string Parent = AshlarLang::ToUtf8(Slot.Component);
			const std::string Prop = AshlarLang::ToUtf8(Slot.Prop);
			const ashlar::Value* ParentDef = Defs.find(Parent);
			const ashlar::Value* ParentProps = ParentDef ? ParentDef->find("properties") : nullptr;
			const ashlar::Value* PropSchema = ParentProps ? ParentProps->find(Prop) : nullptr;
			if (!PropSchema)
			{
				if (OutError)
				{
					*OutError = FString::Printf(TEXT("%s has no prop %s"), *Slot.Component, *Slot.Prop);
				}
				return ashlar::Value();
			}
			const ashlar::Value NewProps = WithField(*ParentProps, Prop, AddRefsToSlot(*PropSchema, NewComponents));
			Defs = WithField(Defs, Parent, WithField(*ParentDef, "properties", NewProps));

			if (const ashlar::Value* Entry = Components.find(Parent))
			{
				FString Signature = AshlarLang::ToFString(Entry->find("signature") ? Entry->find("signature")->asStringOr() : std::string());
				for (const std::string& Name : NewComponents)
				{
					Signature = AddToSignatureUnion(Signature, Slot.Prop, AshlarLang::ToFString(Name));
				}
				Components = WithField(Components, Parent, WithField(*Entry, "signature", ashlar::Value(AshlarLang::ToUtf8(Signature))));
			}
		}

		Schema = WithField(Schema, "$defs", Defs);
		Spec = WithField(Spec, "components", Components);
		Spec = WithField(Spec, "schema", Schema);
		return Spec;
	}
}
