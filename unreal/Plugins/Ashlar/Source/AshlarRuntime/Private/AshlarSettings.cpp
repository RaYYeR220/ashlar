#include "AshlarSettings.h"

#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	FString ReadEnv(const FString& Name)
	{
		return Name.IsEmpty() ? FString() : FPlatformMisc::GetEnvironmentVariable(*Name).TrimStartAndEnd();
	}
}

UAshlarSettings::UAshlarSettings()
	: Provider(EAshlarProviderSetting::Auto)
	, EndpointBaseUrl(TEXT("https://api.thesys.dev/v1"))
	, ModelId(TEXT("google/gemini-4-hydrogen-free"))
	, ApiKeyEnvVar(TEXT("THESYS_API_KEY"))
	, bGatewayCloudMode(true)
	, CompatibleBaseUrl(TEXT("https://api.venice.ai/api/v1"))
	, CompatibleModelId(TEXT("claude-haiku-5-5"))
	, CompatibleApiKeyEnvVar(TEXT("VENICE_API_KEY"))
	, CompatibleExtraBodyJson(TEXT("{\"venice_parameters\":{\"include_venice_system_prompt\":false,\"disable_thinking\":true}}"))
	, MaxTokens(1500)
	, Temperature(0.4f)
	, MaxToolRounds(3)
	, StreamIdleTimeoutSeconds(60.f)
	, ReplayDirectory(TEXT("Replays"))
	, ReplaySpeed(1.f)
	, Theme(EAshlarThemeSetting::Light)
	, EditorTheme(EAshlarEditorThemeSetting::FollowEditor)
	, MonidBaseUrl(TEXT("https://api.monid.ai"))
	, MonidApiKeyEnvVar(TEXT("MONID_API_KEY"))
	, MonidSessionBudgetUsd(1.0)
	, MonidMaxCostPerCallUsd(0.30)
	, bMonidPreferFree(true)
{
	SectionName = TEXT("Ashlar");
}

FString UAshlarSettings::ResolveApiKey() const
{
	return ReadEnv(ApiKeyEnvVar);
}

FString UAshlarSettings::ResolveCompatibleApiKey() const
{
	return ReadEnv(CompatibleApiKeyEnvVar);
}

FString UAshlarSettings::ResolveMonidApiKey() const
{
	return ReadEnv(MonidApiKeyEnvVar);
}

EAshlarProviderSetting UAshlarSettings::GetEffectiveProvider() const
{
	FString Override;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshlarProvider="), Override))
	{
		Override.ToLowerInline();
		if (Override == TEXT("replay")) return EAshlarProviderSetting::Replay;
		if (Override == TEXT("gateway")) return EAshlarProviderSetting::Gateway;
		if (Override == TEXT("compatible") || Override == TEXT("openai")) return EAshlarProviderSetting::OpenAICompatible;
		if (Override == TEXT("auto")) return EAshlarProviderSetting::Auto;
	}
	return Provider;
}
