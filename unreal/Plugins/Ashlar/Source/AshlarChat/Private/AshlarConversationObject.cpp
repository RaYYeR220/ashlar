#include "AshlarConversationObject.h"

#include "AshlarChat.h"
#include "AshlarConversation.h"
#include "AshlarMonidTools.h"
#include "AshlarSettings.h"
#include "AshlarWidget.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SAshlarSurface.h"

UAshlarConversation* UAshlarConversation::CreateAshlarConversation(UObject* Outer, EAshlarLibrary Library, bool bWithMonid)
{
	const UAshlarSettings* Settings = GetDefault<UAshlarSettings>();
	const TSharedRef<FAshlarReplayLibrary> Replays = MakeShared<FAshlarReplayLibrary>();
	const FString Directory = FPaths::IsRelative(Settings->ReplayDirectory) ? FPaths::ProjectDir() / Settings->ReplayDirectory : Settings->ReplayDirectory;
	Replays->LoadDirectory(Directory);

	FAshlarConversationConfig Config = FAshlarConversationConfig::FromSettings(FAshlarLibraryProfile::Standard(Library),
		{ Library == EAshlarLibrary::Chat ? FString(TEXT("chat")) : FString(TEXT("playground")) }, Replays);

	const TSharedRef<FAshlarToolHub> Tools = MakeShared<FAshlarToolHub>();
	TSharedPtr<FAshlarMonidTools> Monid;
	if (bWithMonid)
	{
		FAshlarMonidToolsConfig MonidConfig = FAshlarMonidTools::ConfigFromSettings(Config.Mode == EAshlarConversationMode::Replay, TEXT("player"));
		MonidConfig.ReplayExchanges = Replays->AllExchanges();
		Monid = FAshlarMonidTools::Create(MonidConfig);
		Tools->Add(Monid.ToSharedRef());
	}

	UAshlarConversation* Object = NewObject<UAshlarConversation>(Outer ? Outer : GetTransientPackage());
	Object->Initialize(FAshlarConversation::Create(MoveTemp(Config), Tools), Monid);
	return Object;
}

void UAshlarConversation::Initialize(TSharedRef<FAshlarConversation> InConversation, TSharedPtr<FAshlarMonidTools> InMonid)
{
	Conversation = InConversation;
	Monid = InMonid;
	if (Monid.IsValid())
	{
		Conversation->AttachMonid(Monid.ToSharedRef());
	}

	const TWeakObjectPtr<UAshlarConversation> WeakThis(this);
	Conversation->OnTurnAdded.AddLambda([WeakThis](int32 Turn)
	{
		UAshlarConversation* This = WeakThis.Get();
		const FAshlarTurn* Found = This ? This->Conversation->GetTurn(Turn) : nullptr;
		if (Found && !Found->bUser)
		{
			if (UAshlarWidget* Widget = This->BoundWidget.Get())
			{
				Widget->Reset();
			}
		}
	});
	Conversation->OnProgramReset.AddLambda([WeakThis](int32)
	{
		if (UAshlarWidget* Widget = WeakThis.IsValid() ? WeakThis->BoundWidget.Get() : nullptr)
		{
			Widget->Reset();
		}
	});
	Conversation->OnAssistantDelta.AddLambda([WeakThis](int32, const FString& Chunk)
	{
		if (UAshlarWidget* Widget = WeakThis.IsValid() ? WeakThis->BoundWidget.Get() : nullptr)
		{
			Widget->AppendChunk(Chunk);
		}
	});
	Conversation->OnTurnFinished.AddLambda([WeakThis](int32 Turn)
	{
		UAshlarConversation* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		if (UAshlarWidget* Widget = This->BoundWidget.Get())
		{
			Widget->EndStream();
		}
		const FAshlarTurn* Found = This->Conversation->GetTurn(Turn);
		This->OnAnswerFinished.Broadcast(Turn, Found ? Found->Program : FString());
	});
}

void UAshlarConversation::BindWidget(UAshlarWidget* Widget)
{
	if (UAshlarWidget* Previous = BoundWidget.Get())
	{
		Previous->OnHostEvent.RemoveDynamic(this, &UAshlarConversation::HandleWidgetEvent);
	}
	BoundWidget = Widget;
	if (Widget)
	{
		Widget->OnHostEvent.AddUniqueDynamic(this, &UAshlarConversation::HandleWidgetEvent);
		if (Monid.IsValid() && Widget->GetSurface().IsValid() && Conversation.IsValid())
		{
			Widget->GetSurface()->SetToolProvider(Conversation->GetTools()->MakeProgramProvider(Conversation->GetTurns().Num()));
		}
	}
}

void UAshlarConversation::HandleWidgetEvent(const FAshlarHostEvent& Event)
{
	if (Event.Type == TEXT("continue_conversation"))
	{
		if (Conversation.IsValid())
		{
			Conversation->SendAction(Event);
		}
		return;
	}
	OnHostEvent.Broadcast(Event);
}

bool UAshlarConversation::Send(const FString& Message)
{
	return Conversation.IsValid() && Conversation->Send(Message);
}

bool UAshlarConversation::Regenerate()
{
	return Conversation.IsValid() && Conversation->Regenerate();
}

void UAshlarConversation::Cancel()
{
	if (Conversation.IsValid())
	{
		Conversation->Cancel();
	}
}

FString UAshlarConversation::ExportTranscript() const
{
	if (!Conversation.IsValid())
	{
		return FString();
	}
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("Ashlar") / TEXT("Transcripts");
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString Path = Directory / FString::Printf(TEXT("transcript-%s.json"), *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
	return FFileHelper::SaveStringToFile(Conversation->ExportTranscriptJson(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ? Path : FString();
}

bool UAshlarConversation::IsBusy() const
{
	return Conversation.IsValid() && Conversation->IsBusy();
}

FString UAshlarConversation::GetModeLabel() const
{
	return Conversation.IsValid() ? Conversation->GetModeLabel() : FString();
}

TArray<FString> UAshlarConversation::GetSuggestions(int32 Max) const
{
	return Conversation.IsValid() ? Conversation->GetSuggestions(Max) : TArray<FString>();
}

void UAshlarConversation::BeginDestroy()
{
	if (Conversation.IsValid())
	{
		Conversation->Cancel();
		Conversation.Reset();
	}
	Super::BeginDestroy();
}
