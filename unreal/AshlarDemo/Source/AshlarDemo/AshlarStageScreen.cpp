#include "AshlarStageScreen.h"

#include "AshlarConversation.h"
#include "AshlarLang.h"
#include "AshlarReplay.h"
#include "AshlarToolSet.h"
#include "AshlarViewContext.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/RectLightComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SAshlarSurface.h"
#include "Styling/CoreStyle.h"
#include "Theme/AshlarStyle.h"
#include "UObject/UnrealType.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

#include <ashlar/runtime.h>

#define LOCTEXT_NAMESPACE "AshlarStage"

namespace AshlarStage
{
	/** Shown while nothing has been asked yet. */
	static const TCHAR* IdleProgram =
		TEXT("root = Card([head, body, tags])\n")
		TEXT("head = CardHeader(\"Workshop\", \"Ask for an interface in the chat\")\n")
		TEXT("body = TextContent(\"The answer streams onto this screen as native Unreal widgets, built while the model writes it.\", \"large\")\n")
		TEXT("tags = TagBlock([\"Live data through Monid\", \"3D props for the level\", \"Game UI\"], \"md\")\n");

	static const FSlateRoundedBoxBrush DotBrush(FLinearColor::White, 4.f);
	static const FLinearColor Amber(1.f, 0.62f, 0.26f, 1.f);
}

AAshlarStageScreen::AAshlarStageScreen()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Screen = CreateDefaultSubobject<UWidgetComponent>(TEXT("Screen"));
	Screen->SetupAttachment(Root);
	Screen->SetWidgetSpace(EWidgetSpace::World);
	Screen->SetPivot(FVector2D(0.5f, 0.5f));
	Screen->SetBlendMode(EWidgetBlendMode::Transparent);
	Screen->SetTwoSided(false);
	Screen->SetBackgroundColor(FLinearColor::Transparent);
	Screen->SetTickWhenOffscreen(true);
	Screen->SetWindowFocusable(true);
	Screen->SetCastShadow(false);
	Screen->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	// The mouse works on the panel like on the chat (bReceiveHardwareInput has no setter).
	if (FBoolProperty* HardwareInput = FindFProperty<FBoolProperty>(UWidgetComponent::StaticClass(), TEXT("bReceiveHardwareInput")))
	{
		HardwareInput->SetPropertyValue_InContainer(Screen, true);
	}

	Glow = CreateDefaultSubobject<URectLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(3.0, 0.0, 0.0));
	Glow->SetIntensityUnits(ELightUnits::Nits);
	Glow->SetIntensity(0.f);
	Glow->SetLightColor(FLinearColor(0.86f, 0.9f, 1.f));
	Glow->SetAttenuationRadius(1100.f);
	Glow->SetBarnDoorAngle(88.f);
	Glow->SetBarnDoorLength(0.f);
	Glow->SetCastShadows(true);
	Glow->SetVolumetricScatteringIntensity(0.35f);
	Glow->SetSpecularScale(0.6f);
}

void AAshlarStageScreen::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplySize();
}

void AAshlarStageScreen::ApplySize()
{
	const FIntPoint Size(FMath::Max(DrawSize.X, 64), FMath::Max(DrawSize.Y, 64));
	const double Scale = WorldWidth / Size.X;
	Screen->SetDrawSize(FVector2D(Size));
	Screen->SetRelativeScale3D(FVector(Scale));
	Glow->SetSourceWidth(WorldWidth);
	Glow->SetSourceHeight(WorldWidth * Size.Y / Size.X);
}

void AAshlarStageScreen::BeginPlay()
{
	Super::BeginPlay();
	ApplySize();
	if (ScreenMaterial)
	{
		Screen->SetMaterial(0, ScreenMaterial);
	}
	Content = BuildContent();
	Screen->SetSlateWidget(Content);
	Power = 0.f;
	ShowIdle();
}

void AAshlarStageScreen::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Player.IsValid())
	{
		Player->Cancel();
		Player.Reset();
	}
	if (const TSharedPtr<FAshlarConversation> Pinned = Conversation.Pin())
	{
		Pinned->OnTurnAdded.RemoveAll(this);
		Pinned->OnAssistantDelta.RemoveAll(this);
		Pinned->OnProgramReset.RemoveAll(this);
		Pinned->OnTurnFinished.RemoveAll(this);
		Pinned->OnToolStep.RemoveAll(this);
	}
	Screen->SetSlateWidget(nullptr);
	Surface.Reset();
	Scroll.Reset();
	Content.Reset();
	Super::EndPlay(Reason);
}

TSharedRef<SWidget> AAshlarStageScreen::BuildContent()
{
	const TWeakObjectPtr<AAshlarStageScreen> WeakThis(this);
	SAssignNew(Surface, SAshlarSurface)
		.Library(EAshlarLibrary::Chat)
		.Scrollable(false)
		.ContentPadding(FMargin(28.f, 20.f))
		.OnHostEvent_Lambda([WeakThis](const FAshlarHostEvent& Event)
		{
			if (AAshlarStageScreen* This = WeakThis.Get())
			{
				This->OnHostEvent.ExecuteIfBound(Event);
			}
		});
	ShownLibrary = EAshlarLibrary::Chat;
	bCustomLibrary = false;

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(44.f, 30.f, 44.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 12.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(9.f)
				.HeightOverride(9.f)
				[
					SNew(SImage)
					.Image(&AshlarStage::DotBrush)
					.ColorAndOpacity_UObject(this, &AAshlarStageScreen::GetDotColor)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				Ashlar::Text(LOCTEXT("Brand", "ASHLAR"), EAshlarText::LabelSmHeavy, &FAshlarPalette::TextNeutralPrimary)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(14.f, 0.f, 0.f, 0.f)
			[
				Ashlar::Text(TAttribute<FText>::CreateWeakLambda(this, [this]() { return FText::FromString(Source); }),
					EAshlarText::LabelSm, &FAshlarPalette::TextNeutralTertiary)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNullWidget::NullWidget
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				Ashlar::Text(TAttribute<FText>::CreateWeakLambda(this, [this]() { return GetStatusText(); }), EAshlarText::NumbersXs, &FAshlarPalette::TextNeutralTertiary)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(44.f, 14.f, 44.f, 0.f)
		[
			SNew(SBox)
			.MaxDesiredHeight(52.f)
			[
				Ashlar::Text(TAttribute<FText>::CreateWeakLambda(this, [this]() { return FText::FromString(Prompt); }),
					EAshlarText::BodySm, &FAshlarPalette::TextNeutralSecondary, true)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(44.f, 16.f, 44.f, 4.f)
		[
			SNew(SBox)
			.HeightOverride(1.f)
			[
				SNew(SImage)
				.Image(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.ColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, 0.07f))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(16.f, 0.f, 16.f, 18.f)
		[
			SAssignNew(Scroll, SScrollBox)
			.ScrollBarVisibility(EVisibility::Collapsed)
			.ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
			+ SScrollBox::Slot()
			[
				Surface.ToSharedRef()
			]
		];
}

void AAshlarStageScreen::SetLibrary(EAshlarLibrary InLibrary)
{
	if (bCustomLibrary || ShownLibrary != InLibrary)
	{
		Surface->SetLibrary(InLibrary);
		ShownLibrary = InLibrary;
		bCustomLibrary = false;
	}
}

void AAshlarStageScreen::Attach(const TSharedRef<FAshlarConversation>& InConversation, const TSharedPtr<FAshlarToolHub>& InTools)
{
	if (const TSharedPtr<FAshlarConversation> Previous = Conversation.Pin())
	{
		Previous->OnTurnAdded.RemoveAll(this);
		Previous->OnAssistantDelta.RemoveAll(this);
		Previous->OnProgramReset.RemoveAll(this);
		Previous->OnTurnFinished.RemoveAll(this);
		Previous->OnToolStep.RemoveAll(this);
	}
	Conversation = InConversation;
	Tools = InTools;

	// The answers use the conversation's library and views (ModelPreview is not a standard view).
	const FAshlarLibraryProfile& Profile = InConversation->GetConfig().Profile;
	const TWeakObjectPtr<AAshlarStageScreen> WeakThis(this);
	TSharedRef<SAshlarSurface> NewSurface = SNew(SAshlarSurface)
		.CustomLibrary(Profile.Library)
		.Registry(Profile.Registry)
		.Scrollable(false)
		.ContentPadding(FMargin(28.f, 20.f))
		.OnHostEvent_Lambda([WeakThis](const FAshlarHostEvent& Event)
		{
			if (AAshlarStageScreen* This = WeakThis.Get())
			{
				This->OnHostEvent.ExecuteIfBound(Event);
			}
		});
	Scroll->ClearChildren();
	Scroll->AddSlot()[NewSurface];
	Surface = NewSurface;
	bCustomLibrary = true;

	InConversation->OnTurnAdded.AddUObject(this, &AAshlarStageScreen::BeginAnswer);
	InConversation->OnAssistantDelta.AddWeakLambda(this, [this](int32 Turn, const FString& Chunk)
	{
		if (Turn == ActiveTurn && Surface.IsValid())
		{
			Surface->AppendChunk(Chunk);
			++Chunks;
		}
	});
	InConversation->OnToolStep.AddWeakLambda(this, [this](int32 Turn, const FAshlarToolStep& ToolStep)
	{
		if (Turn == ActiveTurn)
		{
			Step = ToolStep.Summary;
		}
	});
	InConversation->OnProgramReset.AddWeakLambda(this, [this](int32 Turn)
	{
		if (Turn == ActiveTurn && Surface.IsValid())
		{
			Surface->Reset();
			Chunks = 0;
		}
	});
	InConversation->OnTurnFinished.AddWeakLambda(this, [this](int32 Turn)
	{
		if (Turn == ActiveTurn && Surface.IsValid())
		{
			Surface->EndStream();
			Surface->Flush();
			EndSeconds = FPlatformTime::Seconds();
			HoldScrollUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + 3.f : 0.f;
		}
	});
	Source = InConversation->GetModeLabel();
	ShowIdle();
}

void AAshlarStageScreen::BeginAnswer(int32 TurnIndex)
{
	const TSharedPtr<FAshlarConversation> Pinned = Conversation.Pin();
	const FAshlarTurn* Turn = Pinned.IsValid() ? Pinned->GetTurn(TurnIndex) : nullptr;
	if (!Turn || Turn->bUser || !Surface.IsValid())
	{
		return;
	}
	if (Player.IsValid())
	{
		Player->Cancel();
		Player.Reset();
	}
	ActiveTurn = TurnIndex;
	const FAshlarTurn* Asked = Pinned->GetTurn(TurnIndex - 1);
	Prompt = Asked && Asked->bUser ? Asked->Message : FString();
	Source = Pinned->GetModeLabel();

	Surface->Reset();
	if (!bCustomLibrary)
	{
		Surface->SetCustomLibrary(Pinned->GetConfig().Profile.Library);
		bCustomLibrary = true;
	}
	Surface->SetToolProvider(Tools.IsValid() && !Tools->IsEmpty() ? TSharedPtr<ashlar::ToolProvider>(Tools->MakeProgramProvider(TurnIndex)) : nullptr);
	StartSeconds = FPlatformTime::Seconds();
	EndSeconds = 0.0;
	Chunks = 0;
	Step.Reset();
	TargetPower = 1.f;
	Scroll->SetScrollOffset(0.f);
}

void AAshlarStageScreen::PlayRecord(const FAshlarReplayRecord& Record, float Speed)
{
	if (!Surface.IsValid())
	{
		return;
	}
	if (Player.IsValid())
	{
		Player->Cancel();
	}
	ActiveTurn = INDEX_NONE;
	SetLibrary(Record.Library == TEXT("playground") ? EAshlarLibrary::Playground : EAshlarLibrary::Chat);
	Surface->Reset();
	Surface->SetToolProvider(nullptr);
	Prompt = Record.User;
	Step.Reset();
	Source = FString::Printf(TEXT("Replay \u00B7 %s"), *Record.Model);
	StartSeconds = FPlatformTime::Seconds();
	EndSeconds = 0.0;
	Chunks = 0;
	TargetPower = 1.f;
	Scroll->SetScrollOffset(0.f);

	Player = MakeShared<FAshlarReplayPlayer>();
	Player->OnDelta.BindWeakLambda(this, [this](const FString& Chunk)
	{
		if (Surface.IsValid())
		{
			Surface->AppendChunk(Chunk);
			++Chunks;
		}
	});
	Player->OnFinished.BindWeakLambda(this, [this]()
	{
		if (Surface.IsValid())
		{
			Surface->EndStream();
			Surface->Flush();
		}
		EndSeconds = FPlatformTime::Seconds();
		HoldScrollUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + 3.f : 0.f;
	});
	Player->Start(Record, FMath::Max(Speed, 0.05f));
}

void AAshlarStageScreen::ShowIdle()
{
	if (!Surface.IsValid())
	{
		return;
	}
	if (Player.IsValid())
	{
		Player->Cancel();
		Player.Reset();
	}
	ActiveTurn = INDEX_NONE;
	Surface->Reset();
	Surface->SetProgram(AshlarStage::IdleProgram, false);
	Prompt.Reset();
	StartSeconds = EndSeconds = 0.0;
	Chunks = 0;
	TargetPower = IdlePower;
	if (Scroll.IsValid())
	{
		Scroll->SetScrollOffset(0.f);
	}
}

bool AAshlarStageScreen::IsStreaming() const
{
	return (Surface.IsValid() && Surface->IsStreaming()) || (Player.IsValid() && Player->IsPlaying());
}

bool AAshlarStageScreen::PressButton(const FString& Label)
{
	ashlar::Runtime* Runtime = Surface.IsValid() ? Surface->GetRuntime() : nullptr;
	if (!Runtime)
	{
		return false;
	}
	for (const ashlar::RenderNode& Node : Runtime->tree().nodes)
	{
		if (!Node.element || Node.element->typeName != "Button")
		{
			continue;
		}
		const ashlar::Value* Text = Node.element->props.find("label");
		const FString Found = Text ? AshlarLang::ToFString(Text->asStringOr()) : FString();
		if (Found.Contains(Label))
		{
			const ashlar::Value* Action = Node.element->props.find("action");
			Runtime->triggerAction(AshlarLang::ToUtf8(Found), Surface->GetContext()->FormNameOf(Node.key), Action ? *Action : ashlar::Value());
			return true;
		}
	}
	return false;
}

FText AAshlarStageScreen::GetStatusText() const
{
	if (StartSeconds <= 0.0)
	{
		return LOCTEXT("Ready", "ready");
	}
	if (EndSeconds <= 0.0)
	{
		if (Chunks == 0 && !Step.IsEmpty())
		{
			return FText::FromString(Step);
		}
		return FText::FromString(FString::Printf(TEXT("streaming  %d chunks  %.1f s"), Chunks, FPlatformTime::Seconds() - StartSeconds));
	}
	return FText::FromString(FString::Printf(TEXT("rendered in %.1f s  %d chunks"), EndSeconds - StartSeconds, Chunks));
}

FSlateColor AAshlarStageScreen::GetDotColor() const
{
	if (StartSeconds > 0.0 && EndSeconds <= 0.0)
	{
		const float Pulse = 0.55f + 0.45f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 6.f);
		return FLinearColor(AshlarStage::Amber.R, AshlarStage::Amber.G, AshlarStage::Amber.B, Pulse);
	}
	return StartSeconds > 0.0 ? AshlarStage::Amber : FLinearColor(1.f, 1.f, 1.f, 0.35f);
}

void AAshlarStageScreen::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Power = FMath::FInterpTo(Power, TargetPower, DeltaSeconds, 2.5f);
	if (UMaterialInstanceDynamic* MID = Screen->GetMaterialInstance())
	{
		MID->SetScalarParameterValue(TEXT("Power"), Power);
	}
	Glow->SetIntensity(GlowNits * Power);

	if (bTexturedGlow && !bGlowTextured)
	{
		if (UTextureRenderTarget2D* Target = Screen->GetRenderTarget())
		{
			Glow->SetSourceTexture(Target);
			bGlowTextured = true;
		}
	}

	// Follow the answer down while it streams (and while its data arrives), then hold.
	if (Scroll.IsValid())
	{
		const UWorld* World = GetWorld();
		const bool bFollow = IsStreaming() || (World && World->GetTimeSeconds() < HoldScrollUntil);
		const float Current = Scroll->GetScrollOffset();
		const float End = Scroll->GetScrollOffsetOfEnd();
		if (bFollow && !FMath::IsNearlyEqual(Current, End, 0.5f))
		{
			Scroll->SetScrollOffset(FMath::FInterpTo(Current, End, DeltaSeconds, 2.f));
		}
	}
}

#undef LOCTEXT_NAMESPACE
