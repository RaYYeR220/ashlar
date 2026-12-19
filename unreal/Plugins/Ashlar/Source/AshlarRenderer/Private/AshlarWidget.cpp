#include "AshlarWidget.h"

#include "SAshlarSurface.h"
#include "Theme/AshlarStyle.h"

#define LOCTEXT_NAMESPACE "AshlarWidget"

UAshlarWidget::UAshlarWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TSharedRef<SWidget> UAshlarWidget::RebuildWidget()
{
	Surface = SNew(SAshlarSurface)
		.Library(Library)
		.AllowLaunchUrl(bAllowLaunchUrl)
		.Scrollable(bScrollable)
		.MaxContentWidth(MaxContentWidth)
		.OnHostEvent(FOnAshlarHostEvent::CreateUObject(this, &UAshlarWidget::ForwardHostEvent))
		.OnErrors(FOnAshlarErrors::CreateUObject(this, &UAshlarWidget::ForwardErrors));

	if (!PendingProgram.IsEmpty())
	{
		Surface->SetProgram(PendingProgram, bPendingStreaming);
	}
	else if (!InitialProgram.IsEmpty())
	{
		Surface->SetProgram(InitialProgram, false);
	}
	Surface->Flush();
	return Surface.ToSharedRef();
}

void UAshlarWidget::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	if (FAshlarStyle::IsInitialized())
	{
		FAshlarStyle::SetTheme(Theme == EAshlarWidgetTheme::Dark ? EAshlarTheme::Dark : EAshlarTheme::Light);
	}
	if (Surface.IsValid())
	{
		Surface->SetLibrary(Library);
		Surface->SetAllowLaunchUrl(bAllowLaunchUrl);
	}
}

void UAshlarWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	if (Surface.IsValid())
	{
		PendingProgram = Surface->GetProgram();
		bPendingStreaming = Surface->IsStreaming();
	}
	Surface.Reset();
}

void UAshlarWidget::SetProgram(const FString& Text, bool bIsStreaming)
{
	PendingProgram = Text;
	bPendingStreaming = bIsStreaming;
	if (Surface.IsValid())
	{
		Surface->SetProgram(Text, bIsStreaming);
	}
}

void UAshlarWidget::AppendChunk(const FString& Chunk)
{
	PendingProgram += Chunk;
	bPendingStreaming = true;
	if (Surface.IsValid())
	{
		Surface->AppendChunk(Chunk);
	}
}

void UAshlarWidget::EndStream()
{
	bPendingStreaming = false;
	if (Surface.IsValid())
	{
		Surface->EndStream();
	}
}

void UAshlarWidget::Reset()
{
	PendingProgram.Reset();
	bPendingStreaming = false;
	if (Surface.IsValid())
	{
		Surface->Reset();
	}
}

void UAshlarWidget::SetLibrary(EAshlarLibrary InLibrary)
{
	Library = InLibrary;
	if (Surface.IsValid())
	{
		Surface->SetLibrary(InLibrary);
	}
}

void UAshlarWidget::SetTheme(EAshlarWidgetTheme InTheme)
{
	Theme = InTheme;
	if (FAshlarStyle::IsInitialized())
	{
		FAshlarStyle::SetTheme(InTheme == EAshlarWidgetTheme::Dark ? EAshlarTheme::Dark : EAshlarTheme::Light);
	}
}

FString UAshlarWidget::GetProgram() const
{
	return Surface.IsValid() ? Surface->GetProgram() : PendingProgram;
}

bool UAshlarWidget::IsStreaming() const
{
	return Surface.IsValid() ? Surface->IsStreaming() : bPendingStreaming;
}

void UAshlarWidget::ForwardHostEvent(const FAshlarHostEvent& Event)
{
	OnHostEvent.Broadcast(Event);
}

void UAshlarWidget::ForwardErrors(const TArray<FAshlarError>& Errors)
{
	OnErrors.Broadcast(Errors);
}

#if WITH_EDITOR
const FText UAshlarWidget::GetPaletteCategory()
{
	return LOCTEXT("PaletteCategory", "Ashlar");
}
#endif

#undef LOCTEXT_NAMESPACE
