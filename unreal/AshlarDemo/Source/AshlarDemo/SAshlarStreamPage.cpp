#include "SAshlarStreamPage.h"

#include "Containers/Ticker.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SAshlarSurface.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "AshlarStreamPage"

namespace AshlarStreamPage
{
	/** Model-like pacing: about 70 tokens a second, a token being 2-7 characters. */
	static constexpr double TokensPerSecond = 70.0;
}

void SAshlarStreamPage::Construct(const FArguments& InArgs)
{
	FFileHelper::LoadFileToString(Program, *(FPaths::ProjectDir() / TEXT("Programs") / InArgs._ProgramFile));
	Program.ReplaceInline(TEXT("\r\n"), TEXT("\n"));

	// The same deterministic token split the streaming harness uses.
	uint32 State = 2166136261u;
	for (int32 Index = 0; Index < Program.Len();)
	{
		State = State * 1664525u + 1013904223u;
		const int32 Length = FMath::Min(2 + static_cast<int32>((State >> 16) % 6), Program.Len() - Index);
		Chunks.Add(Program.Mid(Index, Length));
		Index += Length;
	}

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(AshlarTokens::SpaceXl, AshlarTokens::SpaceM, AshlarTokens::SpaceXl, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				Ashlar::Text(FText::FromString(InArgs._Title), EAshlarText::LabelSmHeavy)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(AshlarTokens::SpaceM, 0.f)
			[
				SAssignNew(Status, STextBlock)
				.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SAshlarButton)
				.Variant(EAshlarButtonVariant::Secondary)
				.Size(EAshlarButtonSize::Small)
				.Text(LOCTEXT("Replay", "Replay stream"))
				.OnClicked(FSimpleDelegate::CreateSP(this, &SAshlarStreamPage::Replay))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SAssignNew(Surface, SAshlarSurface)
			.Library(InArgs._Library)
			.MaxContentWidth(1040.f)
			.ContentPadding(FMargin(AshlarTokens::SpaceXl, AshlarTokens::SpaceM, AshlarTokens::SpaceXl, AshlarTokens::Space3xl))
		]
	];
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SAshlarStreamPage::TickStream));
	ShowAt(1.f);
}

SAshlarStreamPage::~SAshlarStreamPage()
{
	FTSTicker::RemoveTicker(Ticker);
}

void SAshlarStreamPage::Replay()
{
	Surface->Reset();
	NextChunk = 0;
	Budget = 0.0;
	bRunning = true;
	UpdateStatus();
}

void SAshlarStreamPage::ShowAt(float Fraction)
{
	bRunning = false;
	Surface->Reset();
	NextChunk = FMath::Clamp(FMath::RoundToInt(Fraction * Chunks.Num()), 0, Chunks.Num());
	FString Text;
	for (int32 Index = 0; Index < NextChunk; ++Index)
	{
		Text += Chunks[Index];
	}
	Surface->SetProgram(Text, NextChunk < Chunks.Num());
	Surface->Flush();
	UpdateStatus();
}

void SAshlarStreamPage::SetScrollOffset(float Offset)
{
	Surface->SetScrollOffset(Offset);
}

bool SAshlarStreamPage::TickStream(float DeltaTime)
{
	if (!bRunning)
	{
		return true;
	}
	Budget += DeltaTime * AshlarStreamPage::TokensPerSecond;
	while (Budget >= 1.0 && NextChunk < Chunks.Num())
	{
		Surface->AppendChunk(Chunks[NextChunk++]);
		Budget -= 1.0;
	}
	if (NextChunk >= Chunks.Num())
	{
		Surface->EndStream();
		bRunning = false;
	}
	Surface->Flush();
	UpdateStatus();
	return true;
}

void SAshlarStreamPage::UpdateStatus()
{
	const FAshlarReconcileStats& Totals = Surface->GetReconciler().GetTotals();
	Status->SetText(FText::Format(LOCTEXT("Status", "{0}  ·  {1}/{2} tokens  ·  {3} widgets created, {4} updates, {5} recreated  ·  reconcile {6} µs"),
		Surface->IsStreaming() ? LOCTEXT("Streaming", "streaming") : LOCTEXT("Done", "complete"),
		FText::AsNumber(NextChunk), FText::AsNumber(Chunks.Num()), FText::AsNumber(Totals.Created), FText::AsNumber(Totals.Updated),
		FText::AsNumber(Totals.Recreated), FText::AsNumber(FMath::RoundToInt(Surface->GetLastReconcileSeconds() * 1e6))));
}

#undef LOCTEXT_NAMESPACE
