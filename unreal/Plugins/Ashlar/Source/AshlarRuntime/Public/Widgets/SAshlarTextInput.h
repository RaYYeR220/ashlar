// Text fields (input.scss, textArea.scss).
//
// Both fields are "controlled" the way a streamed UI needs: SetValue() with a value equal to
// the last one passed in is a no-op, even if the user has typed since, so the reconciler can
// re-apply unchanged props on every streamed update without touching text, caret, selection
// or focus. A genuinely new value is applied at once, or deferred until the user leaves the
// field if they are typing in it.
#pragma once

#include "CoreMinimal.h"
#include "Framework/Text/TextLayout.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/SCompoundWidget.h"

class SMultiLineEditableText;

DECLARE_DELEGATE_OneParam(FOnAshlarTextChanged, const FString& /*Value*/);
DECLARE_DELEGATE_TwoParams(FOnAshlarTextCommitted, const FString& /*Value*/, ETextCommit::Type /*How*/);

enum class EAshlarFieldKind : uint8
{
	/** Text input and text area. */
	Input,
	/** Select trigger. */
	Select,
	/** Date picker trigger. */
	DateField,
};

/** The painted box around a field: fill, hairline, focus ring and error ring per state. */
class ASHLARRUNTIME_API SAshlarFieldFrame : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarFieldFrame)
		: _Kind(EAshlarFieldKind::Input)
		, _Radius(AshlarTokens::RadiusM)
		, _Padding(FMargin(11.f, 0.f))
		, _MinHeight(36.f)
		, _Focused(false)
		, _Open(false)
		, _Error(false)
	{}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(EAshlarFieldKind, Kind)
		SLATE_ATTRIBUTE(float, Radius)
		SLATE_ATTRIBUTE(FMargin, Padding)
		SLATE_ATTRIBUTE(float, MinHeight)
		SLATE_ATTRIBUTE(bool, Focused)
		SLATE_ATTRIBUTE(bool, Open)
		SLATE_ATTRIBUTE(bool, Error)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	EAshlarFieldKind Kind = EAshlarFieldKind::Input;
	TAttribute<float> Radius;
	TAttribute<bool> Focused;
	TAttribute<bool> Open;
	TAttribute<bool> Error;
};

/** SEditableText that also reports its caret, which the stock widget keeps private. */
class ASHLARRUNTIME_API SAshlarEditableText : public SEditableText
{
public:
	FTextLocation GetCaretLocation() const { return SlateEditableTextLayout.GetCursorLocation(); }
	/** Inserts text at the caret as typing does (change notifications included). */
	void TypeAtCaret(const FString& Text) { SlateEditableTextLayout.InsertTextAtCursor(Text); }
};

class ASHLARRUNTIME_API SAshlarTextInput : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarTextInput) : _Password(false), _Size(EAshlarControlSize::Medium), _Error(false) {}
		SLATE_ARGUMENT(FString, Value)
		SLATE_ARGUMENT(FText, Placeholder)
		SLATE_ARGUMENT(bool, Password)
		SLATE_ARGUMENT(EAshlarControlSize, Size)
		SLATE_ARGUMENT(bool, Error)
		SLATE_EVENT(FOnAshlarTextChanged, OnValueChanged)
		SLATE_EVENT(FOnAshlarTextCommitted, OnCommitted)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** See the file comment: unchanged values never disturb the user. */
	void SetValue(const FString& InValue);
	FString GetValue() const;

	void SetPlaceholder(const FText& InPlaceholder);
	void SetPassword(bool bInPassword);
	void SetSize(EAshlarControlSize InSize);
	void SetError(bool bInError);

	bool IsEditing() const;
	FTextLocation GetCaretLocation() const;
	TSharedRef<SAshlarEditableText> GetEditableText() const { return EditableText.ToSharedRef(); }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnFocusReceived(const FGeometry& MyGeometry, const FFocusEvent& InFocusEvent) override;

private:
	void ApplyStyle();
	void HandleTextChanged(const FText& Text);
	void HandleTextCommitted(const FText& Text, ETextCommit::Type How);
	void ApplyExternalValue();

	TSharedPtr<SAshlarEditableText> EditableText;
	EAshlarControlSize Size = EAshlarControlSize::Medium;
	bool bError = false;

	FString LastExternalValue;
	bool bPendingExternal = false;
	bool bUserEditedThisSession = false;
	bool bApplyingExternal = false;

	FOnAshlarTextChanged OnValueChanged;
	FOnAshlarTextCommitted OnCommitted;
};

class ASHLARRUNTIME_API SAshlarTextArea : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarTextArea) : _Rows(3), _Error(false) {}
		SLATE_ARGUMENT(FString, Value)
		SLATE_ARGUMENT(FText, Placeholder)
		SLATE_ARGUMENT(int32, Rows)
		SLATE_ARGUMENT(bool, Error)
		SLATE_EVENT(FOnAshlarTextChanged, OnValueChanged)
		SLATE_EVENT(FOnAshlarTextCommitted, OnCommitted)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetValue(const FString& InValue);
	FString GetValue() const;
	void SetPlaceholder(const FText& InPlaceholder);
	void SetRows(int32 InRows);
	void SetError(bool bInError);

	bool IsEditing() const;
	FTextLocation GetCaretLocation() const;
	TSharedRef<SMultiLineEditableText> GetEditableText() const { return EditableText.ToSharedRef(); }

private:
	void ApplyStyle();
	void HandleTextChanged(const FText& Text);
	void HandleTextCommitted(const FText& Text, ETextCommit::Type How);
	void ApplyExternalValue();

	TSharedPtr<SMultiLineEditableText> EditableText;
	int32 Rows = 3;
	bool bError = false;

	FString LastExternalValue;
	bool bPendingExternal = false;
	bool bUserEditedThisSession = false;
	bool bApplyingExternal = false;

	FOnAshlarTextChanged OnValueChanged;
	FOnAshlarTextCommitted OnCommitted;
};
