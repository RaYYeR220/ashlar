// Minimal request/response transport for JSON APIs, so clients can be tested against
// recorded responses without a network.
#pragma once

#include "CoreMinimal.h"

struct FAshlarHttpRequest
{
	FString Verb = TEXT("GET");
	FString Url;
	TMap<FString, FString> Headers;
	FString Body;
	float TimeoutSeconds = 30.f;
};

struct FAshlarHttpResponse
{
	/** 0 when no response arrived (connection failure or timeout). */
	int32 Status = 0;
	FString Body;
	TMap<FString, FString> Headers;
	bool bTimedOut = false;

	bool IsSuccess() const { return Status >= 200 && Status < 300; }
};

using FAshlarHttpCallback = TFunction<void(const FAshlarHttpResponse&)>;

class ASHLARRUNTIME_API IAshlarHttpTransport
{
public:
	virtual ~IAshlarHttpTransport() = default;

	/** Sends the request; the callback runs on the game thread exactly once. */
	virtual void Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback) = 0;

	/** Runs a function on the game thread after a delay (polling). */
	virtual void Schedule(float DelaySeconds, TFunction<void()> Function) = 0;
};

/** IHttpRequest + FTSTicker implementation. */
class ASHLARRUNTIME_API FAshlarHttpTransport final : public IAshlarHttpTransport
{
public:
	static TSharedRef<IAshlarHttpTransport> Create();

	virtual void Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback) override;
	virtual void Schedule(float DelaySeconds, TFunction<void()> Function) override;
};
