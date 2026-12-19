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

/** Project Settings > Plugins > Ashlar. Keys never live here: only the names of the environment variables that hold them. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Ashlar"))
class ASHLARRUNTIME_API UAshlarSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAshlarSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** OpenAI-compatible base URL. The OpenUI Gateway is https://api.thesys.dev/v1. */
	UPROPERTY(Config, EditAnywhere, Category = "Model")
	FString EndpointBaseUrl;

	/** Model id sent with every chat request (for the OpenUI Gateway, one of its c1/... models). */
	UPROPERTY(Config, EditAnywhere, Category = "Model")
	FString ModelId;

	/** Environment variable that holds the API key for the endpoint above. */
	UPROPERTY(Config, EditAnywhere, Category = "Model")
	FString ApiKeyEnvVar;

	/** Seconds without any streamed byte before a request is abandoned. */
	UPROPERTY(Config, EditAnywhere, Category = "Model", meta = (ClampMin = "5", Units = "s"))
	float StreamIdleTimeoutSeconds;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance")
	EAshlarThemeSetting Theme;

	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidBaseUrl;

	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidApiKeyEnvVar;

	/** Optional tenant id sent as X-Monid-Tenant. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid")
	FString MonidTenant;

	/** Total spend allowed per session, in USD. Calls that could exceed it are refused before they are sent. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid", meta = (ClampMin = "0"))
	double MonidSessionBudgetUsd;

	/** Upper bound for a single run, sent as maxCost, in USD. */
	UPROPERTY(Config, EditAnywhere, Category = "Monid", meta = (ClampMin = "0"))
	double MonidMaxCostPerCallUsd;

	/** Resolves ApiKeyEnvVar. Empty when unset. */
	FString ResolveApiKey() const;
	FString ResolveMonidApiKey() const;
};
