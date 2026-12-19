// Small content primitives: SAshlarTag (tag.scss), SAshlarCallout (callout.scss) and
// SAshlarCodeBlock (codeBlock.scss: monospace body, copy button that appears on hover).
#pragma once

#include "CoreMinimal.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarWidgetStyles.h"
#include "Widgets/SCompoundWidget.h"

class SAshlarButton;
class SAshlarIcon;
class SAshlarPanel;
class STextBlock;

enum class EAshlarTagSize : uint8
{
	Small,
	Medium,
	Large,
};

class ASHLARRUNTIME_API SAshlarTag : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarTag) : _Tone(EAshlarTone::Neutral), _Size(EAshlarTagSize::Medium), _Icon(EAshlarIcon::None) {}
		SLATE_ATTRIBUTE(FText, Text)
		SLATE_ARGUMENT(EAshlarTone, Tone)
		SLATE_ARGUMENT(EAshlarTagSize, Size)
		SLATE_ARGUMENT(EAshlarIcon, Icon)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetText(TAttribute<FText> InText);
	void SetTone(EAshlarTone InTone) { Tone = InTone; }
	void SetSize(EAshlarTagSize InSize);
	void SetIcon(EAshlarIcon InIcon) { Icon = InIcon; }
	/** A widget before the text (an icon component); it draws in the tag's text color as foreground. */
	void SetLeading(const TSharedPtr<SWidget>& InLeading);

private:
	void ApplySize();

	EAshlarTone Tone = EAshlarTone::Neutral;
	EAshlarTagSize Size = EAshlarTagSize::Medium;
	EAshlarIcon Icon = EAshlarIcon::None;
	TSharedPtr<SAshlarPanel> Surface;
	TSharedPtr<STextBlock> Label;
	TSharedPtr<class SBox> Leading;
};

class ASHLARRUNTIME_API SAshlarCallout : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCallout) : _Tone(EAshlarTone::Neutral) {}
		SLATE_ATTRIBUTE(FText, Title)
		SLATE_ATTRIBUTE(FText, Description)
		SLATE_ARGUMENT(EAshlarTone, Tone)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetTitle(TAttribute<FText> InTitle);
	void SetDescription(TAttribute<FText> InDescription);
	void SetTone(EAshlarTone InTone) { Tone = InTone; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	EAshlarTone Tone = EAshlarTone::Neutral;
	TSharedPtr<STextBlock> TitleText;
	TSharedPtr<STextBlock> DescriptionText;
};

class ASHLARRUNTIME_API SAshlarCodeBlock : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarCodeBlock) {}
		SLATE_ARGUMENT(FString, Code)
		/** Optional language label shown in the header ("cpp", "json"). */
		SLATE_ARGUMENT(FString, Language)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Replaces the code; cheap when unchanged, so it can be called on every streamed update. */
	void SetCode(const FString& InCode);
	void SetLanguage(const FString& InLanguage);
	const FString& GetCode() const { return Code; }

private:
	void CopyToClipboard();
	EActiveTimerReturnType ResetCopied(double, float);

	FString Code;
	FString Language;
	bool bCopied = false;
	TSharedPtr<STextBlock> CodeText;
	TSharedPtr<STextBlock> LanguageText;
	TSharedPtr<SAshlarButton> CopyButton;
	TSharedPtr<FActiveTimerHandle> CopiedTimer;
};
