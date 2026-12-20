// A chat built from native widgets: every answer is its own SAshlarSurface that keeps working
// after later turns (buttons in an old answer still continue the conversation). Under each
// answer the panel shows the tool steps the model took and a cost strip with one row per Monid
// run (provider, endpoint, cost, latency, health, failover); the header shows where answers
// come from (Replay or Live) and the session's Monid spend against its budget.
#pragma once

#include "CoreMinimal.h"
#include "AshlarConversation.h"
#include "SAshlarSurface.h"
#include "Widgets/SCompoundWidget.h"

class FAshlarMonidTools;
class SAshlarButton;
class SAshlarTextInput;
class SScrollBox;
class STextBlock;
class SVerticalBox;
class SWrapBox;

class ASHLARCHAT_API SAshlarChatPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarChatPanel)
		: _MaxContentWidth(880.f)
		, _Compact(false)
		, _AllowLaunchUrl(true)
	{}
		SLATE_ARGUMENT(TSharedPtr<FAshlarConversation>, Conversation)
		/** Shows the session budget and attributes receipts (optional). */
		SLATE_ARGUMENT(TSharedPtr<FAshlarMonidTools>, Monid)
		SLATE_ARGUMENT(FText, Title)
		SLATE_ARGUMENT(FText, Placeholder)
		SLATE_ARGUMENT(float, MaxContentWidth)
		/** Tighter spacing (editor tabs, side panels). */
		SLATE_ARGUMENT(bool, Compact)
		SLATE_ARGUMENT(bool, AllowLaunchUrl)
		/** Custom actions of the library (continue_conversation is handled by the panel). */
		SLATE_EVENT(FOnAshlarHostEvent, OnHostEvent)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SAshlarChatPanel() override;

	/** Sends text as if typed. */
	bool Submit(const FString& Text);
	TSharedPtr<FAshlarConversation> GetConversation() const { return Conversation; }
	/** The surface showing an assistant turn (null for user turns). */
	TSharedPtr<SAshlarSurface> GetSurface(int32 TurnIndex) const;
	/** Writes the transcript to Saved/Ashlar/Transcripts and returns the path. */
	FString ExportTranscript() const;

	/**
	 * Presses the first button of the latest answer whose label contains `Label`, as a click
	 * would (scripted demos and screenshots). False when there is none.
	 */
	bool PressButton(const FString& Label);
	/**
	 * Picks an option in the first Select of the latest answer, as a click in its menu would:
	 * by value or label, or "#2" for the third option. False when there is none.
	 */
	bool PickOption(const FString& Choice);
	/** Scrolls the conversation to its end. */
	void ScrollToBottom();

	/** The panel created last (console commands drive it: Ashlar.Ask, Ashlar.Capture). */
	static TSharedPtr<SAshlarChatPanel> GetLastPanel() { return LastPanel.Pin(); }

private:
	struct FTurnView
	{
		TSharedPtr<SWidget> Root;
		TSharedPtr<SAshlarSurface> Surface;
		TSharedPtr<SVerticalBox> Steps;
		TSharedPtr<SVerticalBox> Receipts;
		TSharedPtr<STextBlock> Status;
		TSharedPtr<SWidget> Failure;
		TSharedPtr<STextBlock> FailureText;
		TSharedPtr<STextBlock> Footer;
	};

	TSharedRef<SWidget> MakeHeader(const FText& Title);
	TSharedRef<SWidget> MakeComposer(const FText& Placeholder);
	void AddTurnView(int32 TurnIndex);
	TSharedRef<SWidget> MakeStepRow(const FAshlarToolStep& Step) const;
	FMargin GetMessagesPadding() const;
	TSharedRef<SWidget> MakeReceiptRow(const FAshlarMonidReceipt& Receipt) const;
	void RefreshTurn(int32 TurnIndex);
	void RefreshSuggestions();
	void RefreshChrome();
	void ScrollToEndSoon();
	void HandleHostEvent(const FAshlarHostEvent& Event, int32 TurnIndex);
	void HandleSend();

	FText GetBudgetText() const;
	TOptional<float> GetBudgetFraction() const;

	TSharedPtr<FAshlarConversation> Conversation;
	TSharedPtr<FAshlarMonidTools> Monid;
	TMap<int32, FTurnView> Views;
	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<SVerticalBox> Messages;
	TSharedPtr<SWrapBox> Suggestions;
	TSharedPtr<SAshlarTextInput> Input;
	TSharedPtr<SAshlarButton> SendButton;
	TSharedPtr<SAshlarButton> RegenerateButton;
	FOnAshlarHostEvent OnHostEvent;
	float MaxContentWidth = 880.f;
	bool bCompact = false;
	bool bAllowLaunchUrl = true;
	TArray<FDelegateHandle> Handles;

	static TWeakPtr<SAshlarChatPanel> LastPanel;
};
