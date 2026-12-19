#include "AshlarSettings.h"

#include "HAL/PlatformMisc.h"

UAshlarSettings::UAshlarSettings()
	: EndpointBaseUrl(TEXT("https://api.thesys.dev/v1"))
	, ModelId()
	, ApiKeyEnvVar(TEXT("THESYS_API_KEY"))
	, StreamIdleTimeoutSeconds(60.f)
	, Theme(EAshlarThemeSetting::Light)
	, MonidBaseUrl(TEXT("https://api.monid.ai"))
	, MonidApiKeyEnvVar(TEXT("MONID_API_KEY"))
	, MonidSessionBudgetUsd(1.0)
	, MonidMaxCostPerCallUsd(0.10)
{
	SectionName = TEXT("Ashlar");
}

FString UAshlarSettings::ResolveApiKey() const
{
	return ApiKeyEnvVar.IsEmpty() ? FString() : FPlatformMisc::GetEnvironmentVariable(*ApiKeyEnvVar);
}

FString UAshlarSettings::ResolveMonidApiKey() const
{
	return MonidApiKeyEnvVar.IsEmpty() ? FString() : FPlatformMisc::GetEnvironmentVariable(*MonidApiKeyEnvVar);
}
