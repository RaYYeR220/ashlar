// Shared helpers of the chat module: logging and the JSON bridges between Unreal's FJson
// types, the language core's ashlar::Value and text.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

#include <ashlar/value.h>

ASHLARCHAT_API DECLARE_LOG_CATEGORY_EXTERN(LogAshlarChat, Log, All);

namespace AshlarJson
{
	/** Condensed JSON text. */
	ASHLARCHAT_API FString Write(const TSharedPtr<FJsonObject>& Object);
	ASHLARCHAT_API FString Write(const TSharedPtr<FJsonValue>& Value);
	ASHLARCHAT_API FString Write(const TArray<TSharedPtr<FJsonValue>>& Array);
	/** Indented JSON text (files people read). */
	ASHLARCHAT_API FString WritePretty(const TSharedPtr<FJsonObject>& Object);

	ASHLARCHAT_API TSharedPtr<FJsonObject> ParseObject(const FString& Text);
	ASHLARCHAT_API TSharedPtr<FJsonValue> ParseValue(const FString& Text);

	/** FJson to the core's value (through JSON text, so numbers keep JSON's meaning). */
	ASHLARCHAT_API ashlar::Value ToValue(const TSharedPtr<FJsonValue>& Value);
	ASHLARCHAT_API ashlar::Value ToValue(const TSharedPtr<FJsonObject>& Object);
	/** The core's value to FJson (actions, bindings and expressions become their JSON shapes). */
	ASHLARCHAT_API TSharedPtr<FJsonValue> FromValue(const ashlar::Value& Value);

	ASHLARCHAT_API TSharedPtr<FJsonValue> StringArray(const TArray<FString>& Items);
	/** A JSON Schema object from JSON text written in code. */
	ASHLARCHAT_API TSharedPtr<FJsonObject> Schema(const TCHAR* JsonText);
}
