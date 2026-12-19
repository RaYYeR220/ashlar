#include "AshlarChat.h"

#include "AshlarLang.h"
#include "Modules/ModuleManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include <ashlar/json.h>

DEFINE_LOG_CATEGORY(LogAshlarChat);

namespace AshlarJson
{
	using FCondensedWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;
	using FCondensedWriterFactory = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	FString Write(const TSharedPtr<FJsonObject>& Object)
	{
		FString Out;
		if (Object.IsValid())
		{
			const TSharedRef<FCondensedWriter> Writer = FCondensedWriterFactory::Create(&Out);
			FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
		}
		else
		{
			Out = TEXT("null");
		}
		return Out;
	}

	FString Write(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid() || Value->IsNull())
		{
			return TEXT("null");
		}
		FString Out;
		const TSharedRef<FCondensedWriter> Writer = FCondensedWriterFactory::Create(&Out);
		FJsonSerializer::Serialize(Value.ToSharedRef(), FString(), Writer);
		return Out;
	}

	FString Write(const TArray<TSharedPtr<FJsonValue>>& Array)
	{
		FString Out;
		const TSharedRef<FCondensedWriter> Writer = FCondensedWriterFactory::Create(&Out);
		FJsonSerializer::Serialize(Array, Writer);
		return Out;
	}

	FString WritePretty(const TSharedPtr<FJsonObject>& Object)
	{
		FString Out;
		if (Object.IsValid())
		{
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
			FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
		}
		return Out;
	}

	TSharedPtr<FJsonObject> ParseObject(const FString& Text)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	TSharedPtr<FJsonValue> ParseValue(const FString& Text)
	{
		TSharedPtr<FJsonValue> Value;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Value) ? Value : nullptr;
	}

	ashlar::Value ToValue(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return ashlar::Value();
		}
		const std::optional<ashlar::Value> Parsed = ashlar::json::parse(AshlarLang::ToUtf8(Write(Value)));
		return Parsed ? *Parsed : ashlar::Value();
	}

	ashlar::Value ToValue(const TSharedPtr<FJsonObject>& Object)
	{
		return Object.IsValid() ? ToValue(MakeShared<FJsonValueObject>(Object)) : ashlar::Value();
	}

	TSharedPtr<FJsonValue> FromValue(const ashlar::Value& Value)
	{
		const TSharedPtr<FJsonValue> Parsed = ParseValue(AshlarLang::ToFString(ashlar::json::write(Value)));
		return Parsed.IsValid() ? Parsed : MakeShared<FJsonValueNull>();
	}

	TSharedPtr<FJsonValue> StringArray(const TArray<FString>& Items)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FString& Item : Items)
		{
			Values.Add(MakeShared<FJsonValueString>(Item));
		}
		return MakeShared<FJsonValueArray>(Values);
	}

	TSharedPtr<FJsonObject> Schema(const TCHAR* JsonText)
	{
		const TSharedPtr<FJsonObject> Parsed = ParseObject(JsonText);
		ensureMsgf(Parsed.IsValid(), TEXT("Invalid schema JSON: %s"), JsonText);
		return Parsed;
	}
}

IMPLEMENT_MODULE(FDefaultModuleImpl, AshlarChat)
