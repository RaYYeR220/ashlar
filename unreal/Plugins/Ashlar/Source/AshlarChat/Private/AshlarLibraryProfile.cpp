#include "AshlarLibraryProfile.h"

#include "AshlarChat.h"
#include "AshlarLang.h"
#include "AshlarLibraries.h"
#include "AshlarToolSet.h"
#include "Misc/FileHelper.h"
#include "Theme/AshlarStyle.h"

#include <ashlar/authoring.h>
#include <ashlar/json.h>

#include <algorithm>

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
		// SHA-256 (FIPS 180-4) of the UTF-8 text, as the replay files record it.
		static constexpr uint32 K[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
			0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
			0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
			0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
		uint32 H[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
		auto Rotr = [](uint32 X, uint32 N) { return (X >> N) | (X << (32 - N)); };

		const std::string Utf8 = AshlarLang::ToUtf8(Prompt);
		TArray<uint8> Data(reinterpret_cast<const uint8*>(Utf8.data()), static_cast<int32>(Utf8.size()));
		const uint64 BitLength = static_cast<uint64>(Utf8.size()) * 8;
		Data.Add(0x80);
		while (Data.Num() % 64 != 56)
		{
			Data.Add(0);
		}
		for (int32 Shift = 56; Shift >= 0; Shift -= 8)
		{
			Data.Add(static_cast<uint8>(BitLength >> Shift));
		}
		for (int32 Block = 0; Block < Data.Num(); Block += 64)
		{
			uint32 W[64];
			for (int32 I = 0; I < 16; ++I)
			{
				W[I] = (uint32(Data[Block + I * 4]) << 24) | (uint32(Data[Block + I * 4 + 1]) << 16) | (uint32(Data[Block + I * 4 + 2]) << 8) | uint32(Data[Block + I * 4 + 3]);
			}
			for (int32 I = 16; I < 64; ++I)
			{
				const uint32 S0 = Rotr(W[I - 15], 7) ^ Rotr(W[I - 15], 18) ^ (W[I - 15] >> 3);
				const uint32 S1 = Rotr(W[I - 2], 17) ^ Rotr(W[I - 2], 19) ^ (W[I - 2] >> 10);
				W[I] = W[I - 16] + S0 + W[I - 7] + S1;
			}
			uint32 A = H[0], B = H[1], C = H[2], D = H[3], E = H[4], F = H[5], G = H[6], Hh = H[7];
			for (int32 I = 0; I < 64; ++I)
			{
				const uint32 T1 = Hh + (Rotr(E, 6) ^ Rotr(E, 11) ^ Rotr(E, 25)) + ((E & F) ^ (~E & G)) + K[I] + W[I];
				const uint32 T2 = (Rotr(A, 2) ^ Rotr(A, 13) ^ Rotr(A, 22)) + ((A & B) ^ (A & C) ^ (B & C));
				Hh = G; G = F; F = E; E = D + T1; D = C; C = B; B = A; A = T1 + T2;
			}
			H[0] += A; H[1] += B; H[2] += C; H[3] += D; H[4] += E; H[5] += F; H[6] += G; H[7] += Hh;
		}
		FString Out;
		for (const uint32 Word : H)
		{
			Out += FString::Printf(TEXT("%08x"), Word);
		}
		return Out;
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
