#include "SAshlarNodeHost.h"

#include "Framework/Application/SlateApplication.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	double Now()
	{
		return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : FPlatformTime::Seconds();
	}

	/** Rise distance of the reveal, in slate units. */
	constexpr float RevealRise = 4.f;
}

void SAshlarNodeHost::Construct(const FArguments& InArgs, const std::string& InKey)
{
	Key = InKey;
	Type = InArgs._Type;
	RevealSeconds = InArgs._RevealSeconds;

	if (RevealSeconds > 0.f)
	{
		RevealStart = Now();
		SetColorAndOpacity(TAttribute<FLinearColor>::CreateSP(this, &SAshlarNodeHost::GetRevealColor));
		SetRenderTransform(FSlateRenderTransform(FVector2f(0.f, RevealRise)));
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAshlarNodeHost::TickReveal));
	}
}

void SAshlarNodeHost::SetContent(const TSharedRef<SWidget>& InContent)
{
	Content = InContent;
	if (!bShowingError)
	{
		ChildSlot[InContent];
	}
}

void SAshlarNodeHost::ShowError(const FString& Message)
{
	bShowingError = true;
	ChildSlot
	[
		AshlarDiagnostics::MakeChip(FText::Format(NSLOCTEXT("Ashlar", "RenderFailed", "{0} could not render"), FText::FromString(Type)),
			FText::FromString(Message))
	];
}

void SAshlarNodeHost::ClearError()
{
	if (!bShowingError)
	{
		return;
	}
	bShowingError = false;
	if (Content.IsValid())
	{
		ChildSlot[Content.ToSharedRef()];
	}
	else
	{
		ChildSlot[SNullWidget::NullWidget];
	}
}

float SAshlarNodeHost::RevealAlpha() const
{
	if (RevealStart < 0.0 || RevealSeconds <= 0.f)
	{
		return 1.f;
	}
	const float T = FMath::Clamp(static_cast<float>((Now() - RevealStart) / RevealSeconds), 0.f, 1.f);
	// ease-out cubic
	return 1.f - FMath::Pow(1.f - T, 3.f);
}

FLinearColor SAshlarNodeHost::GetRevealColor() const
{
	return FLinearColor(1.f, 1.f, 1.f, RevealAlpha());
}

EActiveTimerReturnType SAshlarNodeHost::TickReveal(double InCurrentTime, float InDeltaTime)
{
	const float Alpha = RevealAlpha();
	if (Alpha >= 1.f)
	{
		RevealStart = -1.0;
		SetColorAndOpacity(FLinearColor::White);
		SetRenderTransform(TOptional<FSlateRenderTransform>());
		return EActiveTimerReturnType::Stop;
	}
	SetRenderTransform(FSlateRenderTransform(FVector2f(0.f, RevealRise * (1.f - Alpha))));
	return EActiveTimerReturnType::Continue;
}

TSharedRef<SWidget> AshlarDiagnostics::MakeChip(const FText& Title, const FText& Detail)
{
	return SNew(SBox)
		.HAlign(HAlign_Left)
		[
			SNew(SAshlarPanel)
			.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::SunkLight))
			.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderAlert))
			.Radius(AshlarTokens::RadiusM)
			.Padding(FMargin(AshlarTokens::SpaceS, AshlarTokens::Space2xs))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, AshlarTokens::SpaceXs, 0.f)
				[
					SNew(SAshlarIcon)
					.Icon(EAshlarIcon::AlertTriangle)
					.Size(14.f)
					.Color(FAshlarStyle::ColorAttr(&FAshlarPalette::TextAlertPrimary))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					Ashlar::Text(Title, EAshlarText::LabelSmHeavy, &FAshlarPalette::TextNeutralPrimary)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(AshlarTokens::SpaceXs, 0.f, 0.f, 0.f)
				[
					Ashlar::Text(Detail, EAshlarText::LabelSm, &FAshlarPalette::TextNeutralSecondary)
				]
			]
		];
}
