#include "Widgets/SAshlarTextInput.h"

#include "Framework/Application/SlateApplication.h"
#include "Styling/SlateTypes.h"
#include "Theme/AshlarPaint.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/SMultiLineEditableText.h"

// ---------------------------------------------------------------------------------------------
// SAshlarFieldFrame

void SAshlarFieldFrame::Construct(const FArguments& InArgs)
{
	Kind = InArgs._Kind;
	Radius = InArgs._Radius;
	Focused = InArgs._Focused;
	Open = InArgs._Open;
	Error = InArgs._Error;

	ChildSlot
	.Padding(InArgs._Padding)
	[
		SNew(SBox)
		.MinDesiredHeight_Lambda([MinHeight = InArgs._MinHeight]() { return FOptionalSize(MinHeight.Get()); })
		.VAlign(VAlign_Center)
		[
			InArgs._Content.Widget
		]
	];
}

int32 SAshlarFieldFrame::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAshlarPalette& P = FAshlarStyle::Palette();
	auto L = [](const FColor& C) { return FAshlarStyle::ToLinear(C); };

	const bool bEnabled = ShouldBeEnabled(bParentEnabled);
	const bool bFocused = Focused.Get();
	const bool bOpen = Open.Get();
	const bool bError = Error.Get();
	const bool bHovered = IsHovered();
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	const float R = Radius.Get();

	FLinearColor Fill;
	FLinearColor Border;
	switch (Kind)
	{
	case EAshlarFieldKind::Select:
		// select.scss: highlight-subtle + border-default; hover/open: highlight + border-interactive.
		Fill = L((bHovered || bOpen) && bEnabled ? P.Highlight : P.HighlightSubtle);
		Border = L((bHovered || bOpen) && bEnabled ? P.BorderInteractive : P.BorderDefault);
		break;
	case EAshlarFieldKind::DateField:
		// datePicker.scss: sunk + border-default, shadow-s; hover/open: border-interactive.
		AshlarPaint::ShadowSmall(OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector, Size, R);
		Fill = L(P.Sunk);
		Border = L((bHovered || bOpen) && bEnabled ? P.BorderInteractive : P.BorderDefault);
		break;
	default:
		// input.scss: highlight-subtle + border-interactive; focus: emphasis border + 2.5px ring.
		Fill = L(bEnabled ? P.HighlightSubtle : P.Sunk);
		Border = L(!bEnabled ? P.BorderDefault : bError ? P.BorderDangerEmphasis : bFocused ? P.BorderInteractiveEmphasis : P.BorderInteractive);
		break;
	}

	if (Kind == EAshlarFieldKind::Input && bEnabled && (bFocused || bError))
	{
		const float Ring = 2.5f;
		const FLinearColor RingColor = L(bError ? P.BorderDanger : P.BorderDefault);
		AshlarPaint::RoundedBox(OutDrawElements, LayerId, AllottedGeometry, FVector2f(-Ring), Size + FVector2f(2.f * Ring),
			FLinearColor::Transparent, R + Ring, RingColor, Ring);
	}

	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	AshlarPaint::RoundedBox(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2f::ZeroVector, Size,
		AshlarPaint::WithAlpha(Fill, Opacity), R, AshlarPaint::WithAlpha(Border, Opacity), 1.f);

	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 2, InWidgetStyle, bParentEnabled);
}

// ---------------------------------------------------------------------------------------------
// SAshlarTextInput

void SAshlarTextInput::Construct(const FArguments& InArgs)
{
	Size = InArgs._Size;
	bError = InArgs._Error;
	LastExternalValue = InArgs._Value;
	OnValueChanged = InArgs._OnValueChanged;
	OnCommitted = InArgs._OnCommitted;

	ChildSlot
	[
		SNew(SAshlarFieldFrame)
		.Kind(EAshlarFieldKind::Input)
		.Radius_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Radius; })
		.Padding_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Padding; })
		.MinHeight_Lambda([this]() { return AshlarWidgetStyles::FieldMetrics(Size).Height; })
		.Focused_Lambda([this]() { return IsEditing(); })
		.Error_Lambda([this]() { return bError; })
		[
			SAssignNew(EditableText, SAshlarEditableText)
			.Text(FText::FromString(InArgs._Value))
			.HintText(InArgs._Placeholder)
			.IsPassword(InArgs._Password)
			.OnTextChanged(this, &SAshlarTextInput::HandleTextChanged)
			.OnTextCommitted(this, &SAshlarTextInput::HandleTextCommitted)
		]
	];

	ApplyStyle();
	FAshlarStyle::OnThemeChanged().AddSP(this, &SAshlarTextInput::ApplyStyle);
}

void SAshlarTextInput::ApplyStyle()
{
	EditableText->SetTextStyle(FAshlarStyle::Get().GetWidgetStyle<FEditableTextStyle>("Ashlar.EditableText"));
}

FReply SAshlarTextInput::OnFocusReceived(const FGeometry& MyGeometry, const FFocusEvent& InFocusEvent)
{
	// Focus on the wrapper goes straight to the text (tab order, programmatic focus).
	return FReply::Handled().SetUserFocus(EditableText.ToSharedRef(), InFocusEvent.GetCause());
}

bool SAshlarTextInput::IsEditing() const
{
	return EditableText.IsValid() && EditableText->HasKeyboardFocus();
}

FTextLocation SAshlarTextInput::GetCaretLocation() const
{
	return EditableText->GetCaretLocation();
}

FString SAshlarTextInput::GetValue() const
{
	return EditableText->GetText().ToString();
}

void SAshlarTextInput::SetValue(const FString& InValue)
{
	if (InValue.Equals(LastExternalValue, ESearchCase::CaseSensitive))
	{
		return;
	}
	LastExternalValue = InValue;
	if (IsEditing())
	{
		bPendingExternal = true;
		return;
	}
	ApplyExternalValue();
}

void SAshlarTextInput::ApplyExternalValue()
{
	bPendingExternal = false;
	if (!EditableText->GetText().ToString().Equals(LastExternalValue, ESearchCase::CaseSensitive))
	{
		TGuardValue<bool> Guard(bApplyingExternal, true);
		EditableText->SetText(FText::FromString(LastExternalValue));
	}
}

void SAshlarTextInput::SetPlaceholder(const FText& InPlaceholder)
{
	if (!EditableText->GetHintText().EqualTo(InPlaceholder))
	{
		EditableText->SetHintText(InPlaceholder);
	}
}

void SAshlarTextInput::SetPassword(bool bInPassword)
{
	EditableText->SetIsPassword(bInPassword);
}

void SAshlarTextInput::SetSize(EAshlarControlSize InSize)
{
	if (Size != InSize)
	{
		Size = InSize;
		Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SAshlarTextInput::SetError(bool bInError)
{
	bError = bInError;
}

void SAshlarTextInput::HandleTextChanged(const FText& Text)
{
	if (bApplyingExternal)
	{
		return;
	}
	bUserEditedThisSession = true;
	OnValueChanged.ExecuteIfBound(Text.ToString());
}

void SAshlarTextInput::HandleTextCommitted(const FText& Text, ETextCommit::Type How)
{
	if (How == ETextCommit::OnUserMovedFocus || How == ETextCommit::OnCleared || How == ETextCommit::OnEnter)
	{
		// The user's text stands; a value that changed meanwhile only lands if they did not type.
		if (bPendingExternal && !bUserEditedThisSession)
		{
			ApplyExternalValue();
		}
		bPendingExternal = false;
		bUserEditedThisSession = false;
	}
	OnCommitted.ExecuteIfBound(Text.ToString(), How);
}

// ---------------------------------------------------------------------------------------------
// SAshlarTextArea

void SAshlarTextArea::Construct(const FArguments& InArgs)
{
	Rows = FMath::Max(1, InArgs._Rows);
	bError = InArgs._Error;
	LastExternalValue = InArgs._Value;
	OnValueChanged = InArgs._OnValueChanged;
	OnCommitted = InArgs._OnCommitted;

	ChildSlot
	[
		SNew(SAshlarFieldFrame)
		.Kind(EAshlarFieldKind::Input)
		.Radius(AshlarTokens::RadiusXl)
		.Padding(FMargin(AshlarTokens::SpaceM, AshlarTokens::SpaceS))
		.Focused_Lambda([this]() { return IsEditing(); })
		.Error_Lambda([this]() { return bError; })
		[
			SNew(SBox)
			.MinDesiredHeight_Lambda([this]()
			{
				const AshlarTokens::FTextToken& Token = FAshlarStyle::TextToken(EAshlarText::Body);
				return Rows * Token.SizePx * Token.LineHeight;
			})
			.VAlign(VAlign_Top)
			[
				SAssignNew(EditableText, SMultiLineEditableText)
				.Text(FText::FromString(InArgs._Value))
				.HintText(InArgs._Placeholder)
				.AutoWrapText(true)
				.LineHeightPercentage(FAshlarStyle::LineHeightPercentage(EAshlarText::Body))
				.OnTextChanged(this, &SAshlarTextArea::HandleTextChanged)
				.OnTextCommitted(this, &SAshlarTextArea::HandleTextCommitted)
			]
		]
	];

	ApplyStyle();
	FAshlarStyle::OnThemeChanged().AddSP(this, &SAshlarTextArea::ApplyStyle);
}

void SAshlarTextArea::ApplyStyle()
{
	EditableText->SetTextStyle(&FAshlarStyle::Get().GetWidgetStyle<FTextBlockStyle>("Ashlar.MultiLineText"));
}

bool SAshlarTextArea::IsEditing() const
{
	return EditableText.IsValid() && EditableText->HasKeyboardFocus();
}

FTextLocation SAshlarTextArea::GetCaretLocation() const
{
	return EditableText->GetCursorLocation();
}

FString SAshlarTextArea::GetValue() const
{
	return EditableText->GetText().ToString();
}

void SAshlarTextArea::SetValue(const FString& InValue)
{
	if (InValue.Equals(LastExternalValue, ESearchCase::CaseSensitive))
	{
		return;
	}
	LastExternalValue = InValue;
	if (IsEditing())
	{
		bPendingExternal = true;
		return;
	}
	ApplyExternalValue();
}

void SAshlarTextArea::ApplyExternalValue()
{
	bPendingExternal = false;
	if (!EditableText->GetText().ToString().Equals(LastExternalValue, ESearchCase::CaseSensitive))
	{
		TGuardValue<bool> Guard(bApplyingExternal, true);
		EditableText->SetText(FText::FromString(LastExternalValue));
	}
}

void SAshlarTextArea::SetPlaceholder(const FText& InPlaceholder)
{
	EditableText->SetHintText(InPlaceholder);
}

void SAshlarTextArea::SetRows(int32 InRows)
{
	Rows = FMath::Max(1, InRows);
	Invalidate(EInvalidateWidgetReason::Layout);
}

void SAshlarTextArea::SetError(bool bInError)
{
	bError = bInError;
}

void SAshlarTextArea::HandleTextChanged(const FText& Text)
{
	if (bApplyingExternal)
	{
		return;
	}
	bUserEditedThisSession = true;
	OnValueChanged.ExecuteIfBound(Text.ToString());
}

void SAshlarTextArea::HandleTextCommitted(const FText& Text, ETextCommit::Type How)
{
	if (How != ETextCommit::Default)
	{
		if (bPendingExternal && !bUserEditedThisSession)
		{
			ApplyExternalValue();
		}
		bPendingExternal = false;
		bUserEditedThisSession = false;
	}
	OnCommitted.ExecuteIfBound(Text.ToString(), How);
}
