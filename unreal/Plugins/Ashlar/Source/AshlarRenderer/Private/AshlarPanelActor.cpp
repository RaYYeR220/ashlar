#include "AshlarPanelActor.h"

#include "Components/WidgetComponent.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/Layout/SBorder.h"

AAshlarPanelActor::AAshlarPanelActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Panel = CreateDefaultSubobject<UWidgetComponent>(TEXT("Panel"));
	Panel->SetWidgetSpace(EWidgetSpace::World);
	Panel->SetDrawSize(FVector2D(DrawSize));
	Panel->SetPivot(FVector2D(0.5f, 0.5f));
	Panel->SetTwoSided(false);
	Panel->SetWindowFocusable(true);
	Panel->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	RootComponent = Panel;
}

void AAshlarPanelActor::BeginPlay()
{
	Super::BeginPlay();

	Surface = NewObject<UAshlarWidget>(this);
	Surface->Library = Library;
	Surface->bScrollable = true;
	Surface->InitialProgram = InitialProgram;
	Surface->OnHostEvent.AddDynamic(this, &AAshlarPanelActor::HandleHostEvent);

	Panel->SetDrawSize(FVector2D(DrawSize));
	Panel->SetSlateWidget(
		SNew(SBorder)
		.BorderImage(FAshlarStyle::BrushAttr("Ashlar.Surface.Background"))
		.Padding(0.f)
		[
			Surface->TakeWidget()
		]);
}

void AAshlarPanelActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Panel)
	{
		Panel->SetSlateWidget(nullptr);
	}
	if (Surface)
	{
		Surface->ReleaseSlateResources(true);
		Surface = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AAshlarPanelActor::SetProgram(const FString& Text, bool bIsStreaming)
{
	if (Surface)
	{
		Surface->SetProgram(Text, bIsStreaming);
	}
}

void AAshlarPanelActor::AppendChunk(const FString& Chunk)
{
	if (Surface)
	{
		Surface->AppendChunk(Chunk);
	}
}

void AAshlarPanelActor::EndStream()
{
	if (Surface)
	{
		Surface->EndStream();
	}
}

void AAshlarPanelActor::Reset()
{
	if (Surface)
	{
		Surface->Reset();
	}
}

void AAshlarPanelActor::HandleHostEvent(const FAshlarHostEvent& Event)
{
	OnHostEvent.Broadcast(Event);
}
