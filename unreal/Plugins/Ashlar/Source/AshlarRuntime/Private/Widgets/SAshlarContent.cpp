#include "Widgets/SAshlarContent.h"

#include "HAL/PlatformApplicationMisc.h"
#include "Widgets/AshlarText.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SOverlay.h"

// ---------------------------------------------------------------------------------------------
// SAshlarTag

namespace AshlarTag
{
	struct FMetrics
	{
		float Height;
		FMargin Padding;
		float Radius;
		float Gap;
	};

	static FMetrics Metrics(EAshlarTagSize Size)
	{
		using namespace AshlarTokens;
		switch (Size)
		{
		case EAshlarTagSize::Small: return { 24.f, FMargin(SpaceXs, 0.f), RadiusS, Space2xs };
		case EAshlarTagSize::Large: return { 36.f, FMargin(SpaceM, 0.f), RadiusM, SpaceXs };
		default: return { 32.f, FMargin(SpaceS, 0.f), RadiusS, SpaceXs };
		}
	}
}

void SAshlarTag::Construct(const FArguments& InArgs)
{
	Tone = InArgs._Tone;
	Size = InArgs._Size;
	Icon = InArgs._Icon;

	auto ToneText = [this]() { return FSlateColor(AshlarWidgetStyles::ToneColors(FAshlarStyle::Palette(), Tone).Text); };

	ChildSlot
	[
		SAssignNew(Surface, SAshlarPanel)
		.Fill_Lambda([this]() { return AshlarWidgetStyles::ToneColors(FAshlarStyle::Palette(), Tone).Background; })
		.Radius_Lambda([this]() { return AshlarTag::Metrics(Size).Radius; })
		.Padding_Lambda([this]() { return AshlarTag::Metrics(Size).Padding; })
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.MinDesiredHeight_Lambda([this]() { return AshlarTag::Metrics(Size).Height; })
			.VAlign(VAlign_Center)
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
				.Padding(0.f)
				.ForegroundColor_Lambda(ToneText)
				[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(0.f, 0.f, Leading.IsValid() && Leading->GetVisibility() != EVisibility::Collapsed ? AshlarTag::Metrics(Size).Gap : 0.f, 0.f); }))
				[
					SAssignNew(Leading, SBox)
					.Visibility(EVisibility::Collapsed)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(0.f, 0.f, Icon == EAshlarIcon::None ? 0.f : AshlarTag::Metrics(Size).Gap, 0.f); }))
				[
					SNew(SAshlarIcon)
					.Icon_Lambda([this]() { return Icon; })
					.Size(14.f)
					.StrokeWidth(2.5f)
					.Color_Lambda(ToneText)
					.Visibility_Lambda([this]() { return Icon == EAshlarIcon::None ? EVisibility::Collapsed : EVisibility::Visible; })
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(Label, STextBlock)
					.Text(InArgs._Text)
					.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
					.ColorAndOpacity_Lambda(ToneText)
				]
				]
			]
		]
	];
}

void SAshlarTag::SetLeading(const TSharedPtr<SWidget>& InLeading)
{
	Leading->SetContent(InLeading.IsValid() ? InLeading.ToSharedRef() : SNullWidget::NullWidget);
	Leading->SetVisibility(InLeading.IsValid() ? EVisibility::Visible : EVisibility::Collapsed);
}

void SAshlarTag::SetText(TAttribute<FText> InText)
{
	Label->SetText(MoveTemp(InText));
}

void SAshlarTag::SetSize(EAshlarTagSize InSize)
{
	Size = InSize;
	Invalidate(EInvalidateWidgetReason::Layout);
}

// ---------------------------------------------------------------------------------------------
// SAshlarCallout

void SAshlarCallout::Construct(const FArguments& InArgs)
{
	Tone = InArgs._Tone;

	ChildSlot
	.Padding(14.f, 0.f, 14.f, 0.f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(TitleText, SAshlarWrapTextBlock)
			.Text(InArgs._Title)
			.Font(FAshlarStyle::Font(EAshlarText::BodyHeavy))
			.ColorAndOpacity_Lambda([this]() { return FSlateColor(AshlarWidgetStyles::ToneColors(FAshlarStyle::Palette(), Tone).Text); })
			.AutoWrapText(true)
			.Visibility_Lambda([this]() { return TitleText->GetText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 2.f, 0.f, 0.f)
		[
			SAssignNew(DescriptionText, SAshlarWrapTextBlock)
			.Text(InArgs._Description)
			.Font(FAshlarStyle::Font(EAshlarText::Body))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
			.AutoWrapText(true)
			.LineHeightPercentage(FAshlarStyle::LineHeightPercentage(EAshlarText::Body))
			.ApplyLineHeightToBottomLine(false)
			.Visibility_Lambda([this]() { return DescriptionText->GetText().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		]
	];
}

void SAshlarCallout::SetTitle(TAttribute<FText> InTitle)
{
	TitleText->SetText(MoveTemp(InTitle));
}

void SAshlarCallout::SetDescription(TAttribute<FText> InDescription)
{
	DescriptionText->SetText(MoveTemp(InDescription));
}

int32 SAshlarCallout::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// 2px left rule in the tone's emphasis border color.
	const FLinearColor Accent = AshlarWidgetStyles::ToneColors(FAshlarStyle::Palette(), Tone).Accent * InWidgetStyle.GetColorAndOpacityTint();
	AshlarPaint::Rect(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, FVector2f(2.f, AllottedGeometry.GetLocalSize().Y), Accent);
	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 1, InWidgetStyle, bParentEnabled);
}

// ---------------------------------------------------------------------------------------------
// SAshlarCodeBlock

void SAshlarCodeBlock::Construct(const FArguments& InArgs)
{
	Code = InArgs._Code;
	Language = InArgs._Language;

	ChildSlot
	[
		SNew(SAshlarPanel)
		.Fill(FAshlarStyle::LinearColorAttr(&FAshlarPalette::Sunk))
		.Border(FAshlarStyle::LinearColorAttr(&FAshlarPalette::BorderDefault))
		.Radius(AshlarTokens::RadiusM)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(AshlarTokens::SpaceML, AshlarTokens::SpaceS, AshlarTokens::SpaceS, 0.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(LanguageText, STextBlock)
					.Text_Lambda([this]() { return FText::FromString(Language); })
					.Font(FAshlarStyle::Font(EAshlarText::LabelXs))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SAssignNew(CopyButton, SAshlarButton)
					.Variant(EAshlarButtonVariant::Tertiary)
					.Size(EAshlarButtonSize::ExtraSmall)
					.Icon(EAshlarIcon::Copy)
					.Text(INVTEXT("Copy"))
					.OnClicked(FSimpleDelegate::CreateSP(this, &SAshlarCodeBlock::CopyToClipboard))
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SScrollBox)
				.Orientation(Orient_Horizontal)
				.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
				.ScrollBarThickness(FVector2D(4.f))
				+ SScrollBox::Slot()
				.Padding(AshlarTokens::SpaceML, AshlarTokens::Space2xs, AshlarTokens::SpaceML, AshlarTokens::SpaceML)
				[
					SAssignNew(CodeText, STextBlock)
					.Text(FText::FromString(Code))
					.Font(FAshlarStyle::Font(EAshlarText::CodeSm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
					.LineHeightPercentage(FAshlarStyle::LineHeightPercentage(EAshlarText::CodeSm))
					.ApplyLineHeightToBottomLine(false)
				]
			]
		]
	];
}

void SAshlarCodeBlock::SetCode(const FString& InCode)
{
	if (!Code.Equals(InCode, ESearchCase::CaseSensitive))
	{
		Code = InCode;
		CodeText->SetText(FText::FromString(Code));
	}
}

void SAshlarCodeBlock::SetLanguage(const FString& InLanguage)
{
	Language = InLanguage;
}

void SAshlarCodeBlock::CopyToClipboard()
{
	FPlatformApplicationMisc::ClipboardCopy(*Code);
	bCopied = true;
	CopyButton->SetIcon(EAshlarIcon::Check);
	CopyButton->SetText(INVTEXT("Copied"));
	if (CopiedTimer.IsValid())
	{
		UnRegisterActiveTimer(CopiedTimer.ToSharedRef());
	}
	CopiedTimer = RegisterActiveTimer(1.f, FWidgetActiveTimerDelegate::CreateSP(this, &SAshlarCodeBlock::ResetCopied));
}

EActiveTimerReturnType SAshlarCodeBlock::ResetCopied(double, float)
{
	bCopied = false;
	CopyButton->SetIcon(EAshlarIcon::Copy);
	CopyButton->SetText(INVTEXT("Copy"));
	CopiedTimer.Reset();
	return EActiveTimerReturnType::Stop;
}
