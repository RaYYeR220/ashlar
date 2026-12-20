#include "SAshlarChatPanel.h"

#include "AshlarChat.h"
#include "AshlarLang.h"
#include "AshlarViewContext.h"
#include "AshlarMonidTools.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarContent.h"
#include "Widgets/SAshlarPanel.h"
#include "Widgets/SAshlarTextInput.h"
#include "Widgets/SBoxPanel.h"

#include <ashlar/runtime.h>

#define LOCTEXT_NAMESPACE "AshlarChatPanel"

namespace
{
	/** A rounded box filled with a palette color that follows the theme. */
	class SAshlarFill : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAshlarFill) : _Radius(AshlarTokens::Radius2xl), _Padding(FMargin(12.f)) {}
			SLATE_ARGUMENT(FAshlarColorToken, Fill)
			SLATE_ARGUMENT(FAshlarColorToken, Outline)
			SLATE_ARGUMENT(float, Radius)
			SLATE_ARGUMENT(FMargin, Padding)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Fill = InArgs._Fill;
			Outline = InArgs._Outline;
			Radius = InArgs._Radius;
			ChildSlot.Padding(InArgs._Padding)[InArgs._Content.Widget];
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
		{
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			AshlarPaint::RoundedBox(Out, Layer, Geometry, FVector2f::ZeroVector, Size, Fill ? FAshlarStyle::Color(Fill) : FLinearColor::Transparent,
				FMath::Min(Radius, Size.Y * 0.5f), Outline ? FAshlarStyle::Color(Outline) : FLinearColor::Transparent, Outline ? 1.f : 0.f);
			return SCompoundWidget::OnPaint(Args, Geometry, Culling, Out, Layer + 1, Style, bParentEnabled);
		}

	private:
		FAshlarColorToken Fill = nullptr;
		FAshlarColorToken Outline = nullptr;
		float Radius = 14.f;
	};

	/** A thin budget bar: spent over the session budget. */
	class SAshlarMeter : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAshlarMeter) {}
			SLATE_ATTRIBUTE(TOptional<float>, Fraction)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs) { Fraction = InArgs._Fraction; }

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(72.0, 6.0); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			AshlarPaint::RoundedBox(Out, Layer, Geometry, FVector2f::ZeroVector, Size, FAshlarStyle::Color(&FAshlarPalette::SunkDeep), Size.Y * 0.5f);
			const float Value = FMath::Clamp(Fraction.Get().Get(0.f), 0.f, 1.f);
			if (Value > 0.f)
			{
				const FLinearColor Color = FAshlarStyle::Color(Value > 0.85f ? &FAshlarPalette::TextDangerPrimary : &FAshlarPalette::InteractiveAccentDefault);
				AshlarPaint::RoundedBox(Out, Layer + 1, Geometry, FVector2f::ZeroVector, FVector2f(FMath::Max(Size.Y, Size.X * Value), Size.Y), Color, Size.Y * 0.5f);
			}
			return Layer + 1;
		}

	private:
		TAttribute<TOptional<float>> Fraction;
	};

	FString Money(double Usd)
	{
		if (Usd <= 0.0)
		{
			return TEXT("$0");
		}
		FString Text = Usd >= 0.1 ? FString::Printf(TEXT("$%.2f"), Usd) : FString::Printf(TEXT("$%.5f"), Usd);
		while (Text.Contains(TEXT(".")) && Text.EndsWith(TEXT("0")) && Text.Len() > 5)
		{
			Text.LeftChopInline(1);
		}
		return Text;
	}

	FString Duration(double Ms)
	{
		return Ms < 1000.0 ? FString::Printf(TEXT("%d ms"), FMath::RoundToInt(Ms)) : FString::Printf(TEXT("%.1f s"), Ms / 1000.0);
	}
}

TWeakPtr<SAshlarChatPanel> SAshlarChatPanel::LastPanel;

SAshlarChatPanel::~SAshlarChatPanel()
{
	if (Conversation.IsValid())
	{
		Conversation->OnTurnAdded.RemoveAll(this);
		Conversation->OnAssistantDelta.RemoveAll(this);
		Conversation->OnProgramReset.RemoveAll(this);
		Conversation->OnToolStep.RemoveAll(this);
		Conversation->OnTurnFinished.RemoveAll(this);
		Conversation->OnReceipt.RemoveAll(this);
		Conversation->OnChanged.RemoveAll(this);
	}
}

void SAshlarChatPanel::Construct(const FArguments& InArgs)
{
	Conversation = InArgs._Conversation;
	Monid = InArgs._Monid;
	OnHostEvent = InArgs._OnHostEvent;
	MaxContentWidth = InArgs._MaxContentWidth;
	bCompact = InArgs._Compact;
	bAllowLaunchUrl = InArgs._AllowLaunchUrl;
	check(Conversation.IsValid());

	const float Side = bCompact ? AshlarTokens::SpaceM : AshlarTokens::SpaceXl;
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAshlarStyle::BrushAttr("Ashlar.Surface.Background"))
		.Padding(0.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				MakeHeader(InArgs._Title)
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				SAssignNew(Scroll, SScrollBox)
				.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
				+ SScrollBox::Slot()
				.HAlign(MaxContentWidth > 0.f ? HAlign_Center : HAlign_Fill)
				.Padding(TAttribute<FMargin>::CreateSP(this, &SAshlarChatPanel::GetMessagesPadding))
				[
					SNew(SBox)
					.WidthOverride(MaxContentWidth > 0.f ? MaxContentWidth : FOptionalSize())
					[
						SAssignNew(Messages, SVerticalBox)
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(MaxContentWidth > 0.f ? HAlign_Center : HAlign_Fill)
			.Padding(Side, 0.f, Side, bCompact ? AshlarTokens::SpaceM : AshlarTokens::SpaceL)
			[
				SNew(SBox)
				.WidthOverride(MaxContentWidth > 0.f ? MaxContentWidth : FOptionalSize())
				[
					MakeComposer(InArgs._Placeholder)
				]
			]
		]
	];

	Conversation->OnTurnAdded.AddSP(this, &SAshlarChatPanel::AddTurnView);
	Conversation->OnAssistantDelta.AddSPLambda(this, [this](int32 Turn, const FString& Chunk)
	{
		if (const FTurnView* View = Views.Find(Turn); View && View->Surface.IsValid())
		{
			View->Surface->AppendChunk(Chunk);
			ScrollToEndSoon();
		}
		RefreshTurn(Turn);
	});
	Conversation->OnProgramReset.AddSPLambda(this, [this](int32 Turn)
	{
		if (const FTurnView* View = Views.Find(Turn); View && View->Surface.IsValid())
		{
			View->Surface->Reset();
			if (View->Receipts.IsValid()) View->Receipts->ClearChildren();
			if (View->Steps.IsValid()) View->Steps->ClearChildren();
		}
		RefreshTurn(Turn);
	});
	Conversation->OnToolStep.AddSPLambda(this, [this](int32 Turn, const FAshlarToolStep& Step)
	{
		if (const FTurnView* View = Views.Find(Turn); View && View->Steps.IsValid())
		{
			View->Steps->AddSlot().AutoHeight().Padding(0.f, 2.f)[MakeStepRow(Step)];
		}
		ScrollToEndSoon();
	});
	Conversation->OnTurnFinished.AddSPLambda(this, [this](int32 Turn)
	{
		if (const FTurnView* View = Views.Find(Turn); View && View->Surface.IsValid())
		{
			View->Surface->EndStream();
			View->Surface->Flush();
		}
		RefreshTurn(Turn);
		RefreshSuggestions();
		RefreshChrome();
		ScrollToEndSoon();
	});
	Conversation->OnReceipt.AddSPLambda(this, [this](int32 Turn, const FAshlarMonidReceipt& Receipt)
	{
		if (const FTurnView* View = Views.Find(Turn); View && View->Receipts.IsValid())
		{
			View->Receipts->AddSlot().AutoHeight().Padding(0.f, 2.f)[MakeReceiptRow(Receipt)];
			View->Receipts->SetVisibility(EVisibility::Visible);
			ScrollToEndSoon();
		}
	});
	Conversation->OnChanged.AddSPLambda(this, [this]()
	{
		RefreshChrome();
		for (const TPair<int32, FTurnView>& Pair : Views)
		{
			RefreshTurn(Pair.Key);
		}
	});

	for (const FAshlarTurn& Turn : Conversation->GetTurns())
	{
		AddTurnView(Turn.Index);
	}
	RefreshSuggestions();
	RefreshChrome();
	LastPanel = SharedThis(this);
}

TSharedRef<SWidget> SAshlarChatPanel::MakeHeader(const FText& Title)
{
	const bool bReplay = Conversation->IsReplay();
	const FText ModeText = FText::FromString(Conversation->GetModeLabel());
	const FString Note = Conversation->GetConfig().ModeNote;
	const float Side = bCompact ? AshlarTokens::SpaceM : AshlarTokens::SpaceXl;

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			Ashlar::Text(Title.IsEmpty() ? LOCTEXT("DefaultTitle", "Ashlar") : Title, EAshlarText::HeadingSm)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(AshlarTokens::SpaceM, 0.f, 0.f, 0.f)
		[
			SNew(SBox)
			.ToolTipText(Note.IsEmpty() ? FText::GetEmpty() : FText::FromString(Note))
			[
				SNew(SAshlarTag)
				.Text(ModeText)
				.Tone(bReplay ? EAshlarTone::Info : EAshlarTone::Success)
				.Size(EAshlarTagSize::Small)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNullWidget::NullWidget
		];

	if (Monid.IsValid())
	{
		Row->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
		[
			Ashlar::Text(TAttribute<FText>::CreateSP(this, &SAshlarChatPanel::GetBudgetText), EAshlarText::LabelSm, &FAshlarPalette::TextNeutralSecondary)
		];
		Row->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, AshlarTokens::SpaceM, 0.f)
		[
			SNew(SAshlarMeter)
			.Fraction(TAttribute<TOptional<float>>::CreateSP(this, &SAshlarChatPanel::GetBudgetFraction))
		];
	}

	Row->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(AshlarTokens::SpaceXs, 0.f)
	[
		SNew(SAshlarButton)
		.Variant(EAshlarButtonVariant::Tertiary)
		.Size(EAshlarButtonSize::Small)
		.Icon(EAshlarIcon::Copy)
		.IconOnly(bCompact)
		.Text(LOCTEXT("Export", "Transcript"))
		.ToolTipText(LOCTEXT("ExportTip", "Save the conversation (stored messages, steps, receipts, errors) as JSON under Saved/Ashlar/Transcripts"))
		.OnClicked(FSimpleDelegate::CreateLambda([this]() { ExportTranscript(); }))
	];
	Row->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(SAshlarButton)
		.Variant(EAshlarButtonVariant::Tertiary)
		.Size(EAshlarButtonSize::Small)
		.Icon(EAshlarIcon::Plus)
		.IconOnly(bCompact)
		.ToolTipText(LOCTEXT("NewTip", "Start a new conversation"))
		.Text(LOCTEXT("New", "New chat"))
		.OnClicked(FSimpleDelegate::CreateLambda([this]()
		{
			Conversation->Clear();
			Messages->ClearChildren();
			Views.Reset();
			RefreshSuggestions();
			RefreshChrome();
		}))
	];

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(Side, bCompact ? AshlarTokens::SpaceS : AshlarTokens::SpaceM)
		[
			Row
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SAshlarSeparator)
		];
}

TSharedRef<SWidget> SAshlarChatPanel::MakeComposer(const FText& Placeholder)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceS)
		[
			SAssignNew(Suggestions, SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(AshlarTokens::SpaceXs, AshlarTokens::SpaceXs))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(Input, SAshlarTextInput)
				.Size(EAshlarControlSize::Large)
				.Placeholder(Placeholder.IsEmpty() ? LOCTEXT("Placeholder", "Ask for a panel, a table, live data or a 3D prop...") : Placeholder)
				.OnCommitted_Lambda([this](const FString&, ETextCommit::Type How)
				{
					if (How == ETextCommit::OnEnter)
					{
						HandleSend();
					}
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
			[
				SAssignNew(RegenerateButton, SAshlarButton)
				.Variant(EAshlarButtonVariant::Secondary)
				.Size(EAshlarButtonSize::Large)
				.Text(LOCTEXT("Regenerate", "Regenerate"))
				.OnClicked(FSimpleDelegate::CreateLambda([this]() { Conversation->Regenerate(); }))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
			[
				SAssignNew(SendButton, SAshlarButton)
				.Variant(EAshlarButtonVariant::Primary)
				.Size(EAshlarButtonSize::Large)
				.Text(LOCTEXT("Send", "Send"))
				.OnClicked(FSimpleDelegate::CreateSP(this, &SAshlarChatPanel::HandleSend))
			]
		];
}

void SAshlarChatPanel::HandleSend()
{
	if (Conversation->IsBusy())
	{
		Conversation->Cancel();
		return;
	}
	if (Submit(Input->GetValue()))
	{
		Input->GetEditableText()->SetText(FText::GetEmpty());
	}
}

bool SAshlarChatPanel::Submit(const FString& Text)
{
	const bool bSent = Conversation->Send(Text);
	RefreshChrome();
	return bSent;
}

TSharedPtr<SAshlarSurface> SAshlarChatPanel::GetSurface(int32 TurnIndex) const
{
	const FTurnView* View = Views.Find(TurnIndex);
	return View ? View->Surface : nullptr;
}

void SAshlarChatPanel::AddTurnView(int32 TurnIndex)
{
	const FAshlarTurn* Turn = Conversation->GetTurn(TurnIndex);
	if (!Turn || Views.Contains(TurnIndex))
	{
		return;
	}
	FTurnView& View = Views.Add(TurnIndex);
	const FAshlarLibraryProfile& Profile = Conversation->GetConfig().Profile;

	if (Turn->bUser)
	{
		TSharedRef<SVerticalBox> Bubble = SNew(SVerticalBox);
		if (Turn->bFromAction)
		{
			Bubble->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(0.f, 0.f, 0.f, 2.f)
			[
				Ashlar::Text(LOCTEXT("FromAction", "from the answer"), EAshlarText::LabelXs, &FAshlarPalette::TextNeutralTertiary)
			];
		}
		Bubble->AddSlot()
		.AutoHeight()
		.HAlign(HAlign_Right)
		[
			SNew(SBox)
			.MaxDesiredWidth(MaxContentWidth > 0.f ? MaxContentWidth * 0.75f : 560.f)
			[
				SNew(SAshlarFill)
				.Fill(&FAshlarPalette::ChatUserResponseBg)
				.Radius(AshlarTokens::Radius3xl)
				.Padding(FMargin(AshlarTokens::SpaceML, AshlarTokens::SpaceSM))
				[
					Ashlar::Text(FText::FromString(Turn->Message), EAshlarText::Body, &FAshlarPalette::ChatUserResponseText, true)
				]
			]
		];
		View.Root = Bubble;
		Messages->AddSlot().AutoHeight().Padding(0.f, AshlarTokens::SpaceL, 0.f, AshlarTokens::SpaceM)[Bubble];
		ScrollToEndSoon();
		return;
	}

	SAssignNew(View.Surface, SAshlarSurface)
		.CustomLibrary(Profile.Library)
		.Registry(Profile.Registry)
		.Scrollable(false)
		.AllowLaunchUrl(bAllowLaunchUrl)
		.ContentPadding(FMargin(0.f))
		.OnHostEvent_Lambda([this, TurnIndex](const FAshlarHostEvent& Event) { HandleHostEvent(Event, TurnIndex); })
		.OnErrors_Lambda([this, TurnIndex](const TArray<FAshlarError>& Errors)
		{
			if (const FTurnView* Found = Views.Find(TurnIndex); Found && Found->Surface.IsValid())
			{
				const int32 Count = Errors.FilterByPredicate([](const FAshlarError& E) { return !E.bWarning; }).Num();
				Conversation->ReportErrors(TurnIndex, Found->Surface->GetErrorsJson(), Count);
			}
		});
	if (const TSharedPtr<FAshlarToolHub> Hub = Conversation->GetTools(); Hub.IsValid() && !Hub->IsEmpty())
	{
		View.Surface->SetToolProvider(Hub->MakeProgramProvider(TurnIndex));
	}

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(View.Steps, SVerticalBox)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, AshlarTokens::SpaceXs)
		[
			SAssignNew(View.Status, STextBlock)
			.Font(FAshlarStyle::Font(EAshlarText::LabelSm))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			View.Surface.ToSharedRef()
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
		[
			SAssignNew(View.Failure, SAshlarFill)
			.Fill(&FAshlarPalette::AlertBackground)
			.Radius(AshlarTokens::RadiusXl)
			.Padding(FMargin(AshlarTokens::SpaceM, AshlarTokens::SpaceS))
			.Visibility(EVisibility::Collapsed)
			[
				SAssignNew(View.FailureText, STextBlock)
				.Font(FAshlarStyle::Font(EAshlarText::BodySm))
				.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextAlertPrimary))
				.AutoWrapText(true)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
		[
			SAssignNew(View.Receipts, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, AshlarTokens::SpaceXs, 0.f, 0.f)
		[
			SAssignNew(View.Footer, STextBlock)
			.Font(FAshlarStyle::Font(EAshlarText::LabelXs))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		];

	for (const FAshlarToolStep& Step : Turn->Steps)
	{
		View.Steps->AddSlot().AutoHeight().Padding(0.f, 2.f)[MakeStepRow(Step)];
	}
	if (!Turn->Program.IsEmpty())
	{
		View.Surface->SetProgram(Turn->Program, !Turn->IsFinished());
	}
	View.Root = Column;
	Messages->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, AshlarTokens::SpaceS)[Column];
	RefreshTurn(TurnIndex);
	ScrollToEndSoon();
}

TSharedRef<SWidget> SAshlarChatPanel::MakeStepRow(const FAshlarToolStep& Step) const
{
	// One line per tool call: an ok or failed mark, then the summary, cut with an ellipsis (full text on hover).
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
		[
			SNew(SAshlarIcon)
			.Icon(Step.bOk ? EAshlarIcon::CircleCheck : EAshlarIcon::CircleX)
			.Size(14.f)
			.Color(FAshlarStyle::ColorAttr(Step.bOk ? &FAshlarPalette::TextAccentTertiary : &FAshlarPalette::TextDangerPrimary))
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			Ashlar::FittedText(FText::FromString(Step.Summary), EAshlarText::LabelSm, &FAshlarPalette::TextNeutralSecondary)
		];
}

TSharedRef<SWidget> SAshlarChatPanel::MakeReceiptRow(const FAshlarMonidReceipt& Receipt) const
{
	const bool bOk = Receipt.IsCompleted();
	const bool bRefused = Receipt.Status == TEXT("REFUSED");
	const bool bReplay = Monid.IsValid() && Monid->IsReplay();

	TArray<FString> Parts;
	Parts.Add(Receipt.Provider + TEXT(" ") + Receipt.Endpoint);
	if (!bRefused)
	{
		Parts.Add(Money(Receipt.CostUsd));
		Parts.Add(Duration(Receipt.LatencyMs));
	}
	if (!Receipt.Health.IsEmpty())
	{
		Parts.Add(Receipt.Health);
	}
	if (!Receipt.RunId.IsEmpty())
	{
		Parts.Add(TEXT("run ") + Receipt.RunId.Left(10));
	}
	const FString Line = FString::Join(Parts, TEXT("  \u00B7  "));

	// A run Monid completed whose provider answered an error ("Nothing was found": 404) says so.
	const bool bProviderError = !bOk && Receipt.Status == TEXT("COMPLETED") && Receipt.ProviderHttpStatus >= 400;
	FString Badge = bOk ? TEXT("ok") : bRefused ? TEXT("refused") : bProviderError ? FString::Printf(TEXT("provider %d"), Receipt.ProviderHttpStatus) : Receipt.Status.ToLower();
	if (!bOk && !Receipt.ErrorCode.IsEmpty() && Receipt.ErrorCode != Receipt.Status)
	{
		Badge += TEXT(" \u00B7 ") + Receipt.ErrorCode;
	}

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, AshlarTokens::SpaceS, 0.f)
			[
				Ashlar::Text(bReplay ? LOCTEXT("MonidReplay", "monid \u00B7 replay") : LOCTEXT("Monid", "monid"), EAshlarText::LabelXsHeavy, &FAshlarPalette::TextNeutralPrimary)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				Ashlar::FittedText(FText::FromString(Line), EAshlarText::NumbersXs, &FAshlarPalette::TextNeutralSecondary)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(AshlarTokens::SpaceS, 0.f, 0.f, 0.f)
			[
				SNew(SAshlarTag)
				.Text(FText::FromString(Badge))
				.Tone(bOk ? EAshlarTone::Success : bRefused ? EAshlarTone::Warning : EAshlarTone::Danger)
				.Size(EAshlarTagSize::Small)
			]
		];
	if (!Receipt.FailoverFrom.IsEmpty())
	{
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 2.f, 0.f, 0.f)
		[
			Ashlar::FittedText(FText::Format(LOCTEXT("Failover", "failover from {0}"), FText::FromString(Receipt.FailoverFrom)), EAshlarText::LabelXs, &FAshlarPalette::TextAlertPrimary)
		];
	}
	return SNew(SAshlarFill)
		.Fill(&FAshlarPalette::Sunk)
		.Outline(&FAshlarPalette::BorderDefault)
		.Radius(AshlarTokens::RadiusL)
		.Padding(FMargin(AshlarTokens::SpaceM, AshlarTokens::SpaceS))
		[
			Box
		];
}

void SAshlarChatPanel::RefreshTurn(int32 TurnIndex)
{
	const FAshlarTurn* Turn = Conversation->GetTurn(TurnIndex);
	FTurnView* View = Views.Find(TurnIndex);
	if (!Turn || !View || Turn->bUser)
	{
		return;
	}

	FText Status;
	switch (Turn->Status)
	{
	case EAshlarTurnStatus::Waiting: Status = Turn->Steps.Num() > 0 ? LOCTEXT("Writing", "Designing the answer\u2026") : LOCTEXT("Thinking", "Thinking\u2026"); break;
	case EAshlarTurnStatus::CallingTools: Status = LOCTEXT("Tools", "Calling tools\u2026"); break;
	default: break;
	}
	View->Status->SetText(Status);
	View->Status->SetVisibility(Status.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);

	const bool bFailed = Turn->Status == EAshlarTurnStatus::Failed || Turn->Status == EAshlarTurnStatus::Cancelled;
	if (bFailed)
	{
		View->FailureText->SetText(Turn->Status == EAshlarTurnStatus::Cancelled ? LOCTEXT("Cancelled", "Stopped.") : FText::FromString(Turn->FailureMessage));
	}
	View->Failure->SetVisibility(bFailed ? EVisibility::Visible : EVisibility::Collapsed);

	if (Turn->IsFinished())
	{
		TArray<FString> Parts;
		if (Conversation->IsReplay())
		{
			Parts.Add(TEXT("replay"));
		}
		if (!Turn->Model.IsEmpty())
		{
			Parts.Add(Turn->Model);
		}
		if (Turn->FirstTokenSeconds > 0.0)
		{
			Parts.Add(TEXT("first token ") + Duration((Turn->FirstTokenSeconds - Turn->StartSeconds) * 1000.0));
		}
		if (Turn->EndSeconds > 0.0)
		{
			Parts.Add(Duration((Turn->EndSeconds - Turn->StartSeconds) * 1000.0));
		}
		Parts.Add(Turn->ErrorCount == 1 ? FString(TEXT("1 error")) : FString::Printf(TEXT("%d errors"), Turn->ErrorCount));
		if (Turn->Attempts > 1)
		{
			Parts.Add(FString::Printf(TEXT("attempt %d"), Turn->Attempts));
		}
		View->Footer->SetText(FText::FromString(FString::Join(Parts, TEXT("  \u00B7  "))));
		View->Footer->SetVisibility(EVisibility::Visible);
	}
	else
	{
		View->Footer->SetVisibility(EVisibility::Collapsed);
	}
}

void SAshlarChatPanel::RefreshSuggestions()
{
	Suggestions->ClearChildren();
	// A fresh chat offers every recorded prompt; later, only the follow-ups of the answer on screen.
	const bool bFresh = Conversation->GetTurns().Num() == 0;
	TArray<FString> Prompts = Conversation->GetSuggestions(bFresh ? (bCompact ? 4 : 6) : 3);
	if (!bFresh)
	{
		Prompts = Conversation->GetFollowUpSuggestions(3);
	}
	for (const FString& Prompt : Prompts)
	{
		Suggestions->AddSlot()
		[
			SNew(SAshlarButton)
			.Variant(EAshlarButtonVariant::Secondary)
			.Size(EAshlarButtonSize::Small)
			.Text(FText::FromString(Prompt.Len() > 64 ? Prompt.Left(62).TrimEnd() + TEXT("\u2026") : Prompt))
			.ToolTipText(FText::FromString(Prompt))
			.OnClicked(FSimpleDelegate::CreateLambda([this, Prompt]() { Submit(Prompt); }))
		];
	}
	Suggestions->SetVisibility(Suggestions->GetChildren()->Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed);
}

void SAshlarChatPanel::RefreshChrome()
{
	const bool bBusy = Conversation->IsBusy();
	SendButton->SetText(bBusy ? LOCTEXT("Stop", "Stop") : LOCTEXT("Send", "Send"));
	SendButton->SetVariant(bBusy ? EAshlarButtonVariant::Secondary : EAshlarButtonVariant::Primary);
	const bool bCanRegenerate = !bBusy && Conversation->GetTurns().Num() > 0 && !Conversation->GetTurns().Last().bUser;
	RegenerateButton->SetVisibility(bCanRegenerate ? EVisibility::Visible : EVisibility::Collapsed);
}

void SAshlarChatPanel::ScrollToEndSoon()
{
	// Following the stream would carry a field the user is typing into (in an answer that is
	// still arriving) out of view; while one has keyboard focus, the messages stay where they are.
	if (Scroll.IsValid() && Scroll->HasFocusedDescendants())
	{
		return;
	}
	if (Scroll.IsValid() && Scroll->GetScrollOffsetOfEnd() - Scroll->GetScrollOffset() < 160.f)
	{
		Scroll->ScrollToEnd();
	}
}

void SAshlarChatPanel::HandleHostEvent(const FAshlarHostEvent& Event, int32 TurnIndex)
{
	if (Event.Type == TEXT("continue_conversation"))
	{
		Conversation->SendAction(Event);
		RefreshChrome();
		return;
	}
	OnHostEvent.ExecuteIfBound(Event);
}

FMargin SAshlarChatPanel::GetMessagesPadding() const
{
	// The scroll bar takes its width beside the messages; the right padding gives it back so
	// answers line up with the composer and the receipts below them.
	const float Side = bCompact ? AshlarTokens::SpaceM : AshlarTokens::SpaceXl;
	const FScrollBarStyle& Bar = FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar");
	const float Gutter = Scroll.IsValid() && Scroll->GetViewFraction() < 1.f ? Bar.Thickness + 2.f * 2.f : 0.f;
	return FMargin(Side, AshlarTokens::SpaceM, FMath::Max(0.f, Side - Gutter), AshlarTokens::SpaceXl);
}

FText SAshlarChatPanel::GetBudgetText() const
{
	if (!Monid.IsValid())
	{
		return FText::GetEmpty();
	}
	if (!Monid->CanRun())
	{
		return LOCTEXT("MonidNoKey", "Monid: catalog only (no key)");
	}
	if (bCompact)
	{
		return FText::Format(LOCTEXT("BudgetCompact", "Monid {0}/{1}"), FText::FromString(Money(Monid->GetSpentUsd())), FText::FromString(Money(Monid->GetBudgetUsd())));
	}
	return FText::Format(LOCTEXT("Budget", "Monid{0}  {1} of {2}"), Monid->IsReplay() ? LOCTEXT("ReplaySuffix", " \u00B7 replay") : FText::GetEmpty(),
		FText::FromString(Money(Monid->GetSpentUsd())), FText::FromString(Money(Monid->GetBudgetUsd())));
}

TOptional<float> SAshlarChatPanel::GetBudgetFraction() const
{
	if (!Monid.IsValid() || Monid->GetBudgetUsd() <= 0.0)
	{
		return {};
	}
	return static_cast<float>(Monid->GetSpentUsd() / Monid->GetBudgetUsd());
}

void SAshlarChatPanel::ScrollToBottom()
{
	Scroll->ScrollToEnd();
}

bool SAshlarChatPanel::PressButton(const FString& Label)
{
	for (int32 Turn = Conversation->GetTurns().Num() - 1; Turn >= 0; --Turn)
	{
		const TSharedPtr<SAshlarSurface> Surface = GetSurface(Turn);
		ashlar::Runtime* Runtime = Surface.IsValid() ? Surface->GetRuntime() : nullptr;
		if (!Runtime)
		{
			continue;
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
	return false;
}

bool SAshlarChatPanel::PickOption(const FString& Choice)
{
	for (int32 Turn = Conversation->GetTurns().Num() - 1; Turn >= 0; --Turn)
	{
		const TSharedPtr<SAshlarSurface> Surface = GetSurface(Turn);
		ashlar::Runtime* Runtime = Surface.IsValid() ? Surface->GetRuntime() : nullptr;
		if (!Runtime)
		{
			continue;
		}
		for (const ashlar::RenderNode& Node : Runtime->tree().nodes)
		{
			if (!Node.element || Node.element->typeName != "Select")
			{
				continue;
			}
			const TSharedRef<FAshlarViewContext> Context = Surface->GetContext();
			const FAshlarNode Latest = Context->LatestNode(Node.key);
			const TArray<FAshlarProps> Items = Latest.Props().Items("items");
			const int32 Index = Choice.StartsWith(TEXT("#")) ? FCString::Atoi(*Choice.Mid(1)) : INDEX_NONE;
			for (int32 Item = 0; Item < Items.Num(); ++Item)
			{
				const FString Value = Items[Item].String("value");
				if (!Value.IsEmpty() && (Item == Index || Value == Choice || Items[Item].String("label") == Choice))
				{
					Context->WriteField(Latest, "select", ashlar::Value(AshlarLang::ToUtf8(Value)));
					return true;
				}
			}
			return false;
		}
		return false;
	}
	return false;
}

FString SAshlarChatPanel::ExportTranscript() const
{
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("Ashlar") / TEXT("Transcripts");
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString Path = Directory / FString::Printf(TEXT("transcript-%s.json"), *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
	if (FFileHelper::SaveStringToFile(Conversation->ExportTranscriptJson(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogAshlarChat, Display, TEXT("Transcript saved to %s"), *Path);
		return Path;
	}
	return FString();
}

#undef LOCTEXT_NAMESPACE
