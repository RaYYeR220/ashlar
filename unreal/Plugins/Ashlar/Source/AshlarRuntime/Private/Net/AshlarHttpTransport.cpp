#include "Net/AshlarHttpTransport.h"

#include "Containers/Ticker.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"

TSharedRef<IAshlarHttpTransport> FAshlarHttpTransport::Create()
{
	return MakeShared<FAshlarHttpTransport>();
}

void FAshlarHttpTransport::Send(const FAshlarHttpRequest& Request, FAshlarHttpCallback Callback)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetVerb(Request.Verb);
	Http->SetURL(Request.Url);
	for (const TPair<FString, FString>& Header : Request.Headers)
	{
		Http->SetHeader(Header.Key, Header.Value);
	}
	if (!Request.Body.IsEmpty())
	{
		Http->SetContentAsString(Request.Body);
	}
	if (Request.TimeoutSeconds > 0.f)
	{
		Http->SetTimeout(Request.TimeoutSeconds);
	}

	Http->OnProcessRequestComplete().BindLambda([Callback = MoveTemp(Callback)](FHttpRequestPtr Req, FHttpResponsePtr Response, bool)
	{
		FAshlarHttpResponse Out;
		if (Response.IsValid())
		{
			Out.Status = Response->GetResponseCode();
			Out.Body = Response->GetContentAsString();
			for (const FString& Header : Response->GetAllHeaders())
			{
				FString Name, Value;
				if (Header.Split(TEXT(":"), &Name, &Value))
				{
					Out.Headers.Add(Name.TrimStartAndEnd(), Value.TrimStartAndEnd());
				}
			}
		}
		Out.bTimedOut = Req.IsValid() && Req->GetFailureReason() == EHttpFailureReason::TimedOut;
		Callback(Out);
	});

	// When the request cannot start, the complete delegate still fires (without a response).
	Http->ProcessRequest();
}

void FAshlarHttpTransport::Schedule(float DelaySeconds, TFunction<void()> Function)
{
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Function = MoveTemp(Function)](float) mutable
	{
		Function();
		return false;
	}), DelaySeconds);
}
