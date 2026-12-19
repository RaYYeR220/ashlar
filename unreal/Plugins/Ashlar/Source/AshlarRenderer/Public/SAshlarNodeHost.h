// The widget the reconciler gives every node: it holds the view's widget, plays the reveal when
// the node first appears, and shows a diagnostic chip when the view could not build.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

#include <string>

class ASHLARRENDERER_API SAshlarNodeHost : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarNodeHost) : _RevealSeconds(0.16f) {}
		SLATE_ARGUMENT(FString, Type)
		/** Fade and rise from 4 px below; 0 shows the node at once. */
		SLATE_ARGUMENT(float, RevealSeconds)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const std::string& InKey);

	void SetContent(const TSharedRef<SWidget>& InContent);
	TSharedPtr<SWidget> GetContent() const { return Content; }

	/** Shows a chip in place of the content (the view failed to build), until ClearError. */
	void ShowError(const FString& Message);
	void ClearError();
	bool HasError() const { return bShowingError; }

	void SetKey(const std::string& InKey) { Key = InKey; }
	const std::string& GetKey() const { return Key; }
	const FString& GetType() const { return Type; }

private:
	EActiveTimerReturnType TickReveal(double InCurrentTime, float InDeltaTime);
	FLinearColor GetRevealColor() const;
	float RevealAlpha() const;

	std::string Key;
	FString Type;
	TSharedPtr<SWidget> Content;
	bool bShowingError = false;
	float RevealSeconds = 0.16f;
	double RevealStart = -1.0;
};

/** A small inline diagnostic: "Unknown component Foo", "Chart failed: ...". */
namespace AshlarDiagnostics
{
	ASHLARRENDERER_API TSharedRef<SWidget> MakeChip(const FText& Title, const FText& Detail);
}
