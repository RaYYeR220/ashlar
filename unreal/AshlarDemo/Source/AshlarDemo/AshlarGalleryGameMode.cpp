#include "AshlarGalleryGameMode.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "SAshlarGallery.h"

AAshlarGalleryGameMode::AAshlarGalleryGameMode()
{
	DefaultPawnClass = nullptr;
}

void AAshlarGalleryGameMode::BeginPlay()
{
	Super::BeginPlay();

	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;
	}

	Viewport->bDisableWorldRendering = true;
	Gallery = SNew(SAshlarGallery);
	Viewport->AddViewportWidgetContent(Gallery.ToSharedRef(), 10);

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(Gallery);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(InputMode);
	}
}

void AAshlarGalleryGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Gallery.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Gallery.ToSharedRef());
		}
		Gallery.Reset();
	}
	Super::EndPlay(Reason);
}
