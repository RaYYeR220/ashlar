// Types the renderer shares with UMG and Blueprints.
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.generated.h"

/** Which component library a surface renders with. */
UENUM(BlueprintType)
enum class EAshlarLibrary : uint8
{
	/** openui-chat: a Card root, for chat answers. */
	Chat,
	/** openui-playground: a Stack root, layout props on Card, Modal. */
	Playground,
};

/**
 * An action that reached the host (language.md section 6.3): "continue_conversation" (send
 * HumanFriendlyMessage as the user's next message), "open_url", or a custom action's name.
 */
USTRUCT(BlueprintType)
struct ASHLARRENDERER_API FAshlarHostEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Type;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString HumanFriendlyMessage;

	/** `params` as JSON (`{"context": ...}`, `{"url": ...}`, or a custom action's arguments). */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString ParamsJson;

	/** The form's fields (`{form: {field: {value, componentType}}}`), or the page state, as JSON. */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString FormStateJson;

	/** The nearest form around the component that fired; empty outside a form. */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString FormName;

	/** The whole event as JSON, in the shape of language.md section 6.3. */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Json;
};

/** One entry of the error list (language.md section 8.3). */
USTRUCT(BlueprintType)
struct ASHLARRENDERER_API FAshlarError
{
	GENERATED_BODY()

	/** "parser", "runtime", "query" or "mutation". */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Source;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Code;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Message;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString StatementId;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Component;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Hint;

	/** JSON pointer to the prop ("/labels"); empty for the whole call. */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString Path;

	/** Query and mutation errors: the tool. */
	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	FString ToolName;

	UPROPERTY(BlueprintReadOnly, Category = "Ashlar")
	bool bWarning = false;
};
