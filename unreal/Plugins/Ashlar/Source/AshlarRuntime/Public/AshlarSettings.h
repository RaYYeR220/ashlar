#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AshlarSettings.generated.h"

UENUM()
enum class EAshlarThemeSetting : uint8
{
	Light,
	Dark,
};

/** The look of the Ashlar tab in the Unreal Editor. */
UENUM()
enum class EAshlarEditorThemeSetting : uint8
{
	/** OpenUI's dark theme on the editor's own panel greys. */
	FollowEditor,
	Light,
	/** OpenUI's dark theme with its own surfaces. */
	Dark,
};

/** Where conversations get their answers. */
UENUM()
enum class EAshlarProviderSetting : uint8
{
	/** The OpenUI Gateway when its key is set, else the OpenAI-compatible endpoint when its key is set, else Replay. */
	Auto,
	/** The OpenUI Gateway (cloud mode: the Gateway writes the prompt and Autofix validates the answer). */
	Gateway,
	/** Any OpenAI-compatible chat completions endpoint, with the system prompt written here. */
	OpenAICompatible,
	/** Recorded model streams from the replay directory: no key, no network, the recorded pacing. */
	Replay,
};

/** Project Settings > Plugins > Ashlar. Keys never live here: only the names of the environment variables that hold them. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Ashlar"))
class ASHLARRUNTIME_API UAshlarSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAshlarSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Which provider conversations use. -AshlarProvider=auto|gateway|compatible|replay overrides it. */
	UPROPERTY(Config, EditAnywhere, Category = "Model")
	EAshlarProviderSetting Provider;

	/** OpenUI Gateway base URL (OpenAI-compatible). */
	UPROPERTY(Config, EditAnywhere, Category = "Model|Gateway")
	FString EndpointBaseUrl;

	/** Model id for the OpenUI Gateway. */
	UPROPERTY(Config, EditAnywhere, Category = "Model|Gateway")
	FString ModelId;

	/** Environment variable that holds the OpenUI Gateway key. */
	UPROPERTY(Config, EditAnywhere, Category = "Model|Gateway")
	FString ApiKeyEnvVar;

	/** Send the library as a `]]>openui:config` system message and let the Gateway build the prompt. */
	UPROPERTY(Config, EditAnywhere, Category = "Model|Gateway")
	bool bGatewayCloudMode;

	/** Any OpenAI-compatible base URL (".../chat/completions" is appended). */
	UPROPERTY(Config, EditAnywhere, Category = "Model|OpenAI-compatible")
	FString CompatibleBaseUrl;

	UPROPERTY(Config, EditAnywhere, Category = "Model|OpenAI-compatible")
	FString CompatibleModelId;

	UPROPERTY(Config, EditAnywhere, Category = "Model|OpenAI-compatible")
	FString CompatibleApiKeyEnvVar;

	/** JSON object merged into every request body (server-specific options). */
	UPROPERTY(Config, EditAnywhere, Category = "Model|OpenAI-compatible", meta = (MultiLine = true))
	FString CompatibleExtraBodyJson;

	UPROPERTY(Config, EditAnywhere, Category = "Model", meta = (ClampMin = "64", ClampMax = "32000"))
	int32 MaxTokens;

	UPROPERTY(Config, EditAnywhere, Category = "Model", meta = (ClampMin = "0", ClampMax = "2"))
	float Temperature;

	/** Tool rounds the model may run (Monid discover/inspect, editor queries) before it writes the UI. */
	UPROPERTY(Config, EditAnywhere, Category = "Model", meta = (ClampMin = "0", ClampMax = "8"))
	int32 MaxToolRounds;

	/** Seconds without any streamed byte before a request is abandoned. */
	UPROPERTY(Config, EditAnywhere, Category = "Model", meta = (ClampMin = "5", Units = "s"))
	float StreamIdleTimeoutSeconds;

	/** Recorded streams, relative to the project directory (or absolute). */
	UPROPERTY(Config, EditAnywhere, Category = "Replay")
	FString ReplayDirectory;

	/** 1 plays at the recorded pace; 2 twice as fast. */
	UPROPERTY(Config, EditAnywhere, Category = "Replay", meta = (ClampMin = "0.1", ClampMax = "20"))
	float ReplaySpeed;

	/** Theme of games and widgets. */
	UPROPERTY(Config, EditAnywhere, Category = "Appearance")
	EAshlarThemeSetting Theme;

	/** Theme of the Ashlar tab in the Unreal Editor. */
	UPROPERTY(Config, EditAnywhere, Category = "Appearance")
	EAshlarEditorThemeSetting EditorTheme;

	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidBaseUrl;

	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidApiKeyEnvVar;

	/** Tenant sent as X-Monid-Tenant. Empty: one tenant per player (or editor user), created on first run. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidTenant;

	/** Total spend allowed per session, in USD. Calls that could exceed it are refused before they are sent. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid", meta = (ClampMin = "0"))
	double MonidSessionBudgetUsd;

	/** Upper bound for a single run, sent as maxCost, in USD. A program may ask for less, never more. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid", meta = (ClampMin = "0"))
	double MonidMaxCostPerCallUsd;

	/** Steer discovery to Monid's free endpoints when they fit the ask. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	bool bMonidPreferFree;

	/** Resolves ApiKeyEnvVar. Empty when unset. */
	FString ResolveApiKey() const;
	FString ResolveCompatibleApiKey() const;
	FString ResolveMonidApiKey() const;
	/** The provider after the command line override (-AshlarProvider=...). */
	EAshlarProviderSetting GetEffectiveProvider() const;
};
