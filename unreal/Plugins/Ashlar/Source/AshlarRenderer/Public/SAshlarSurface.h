// SAshlarSurface: everything needed to show an OpenUI answer as native widgets. It owns the
// language runtime, the component library and registry, the reconciler and the widgets, and
// renders as text arrives:
//
//   Surface->AppendChunk(Delta);     // as the model streams (or SetProgram(TextSoFar, true))
//   Surface->EndStream();            // the host ends the stream: queries run, actions enable
//
// Rendering is coalesced to once per frame on the core ticker; Flush() renders at once.
// Actions reach the host through OnHostEvent; links and @OpenUrl through OnOpenUrl (or, when
// AllowLaunchUrl is set, the system browser for http(s) URLs).
#pragma once

#include "CoreMinimal.h"
#include "AshlarReconciler.h"
#include "AshlarTypes.h"
#include "Containers/Ticker.h"
#include "Widgets/SCompoundWidget.h"

#include <memory>
#include <string>
#include <vector>

namespace ashlar
{
	class Library;
	class Runtime;
	class ToolProvider;
	struct ActionEvent;
	struct Error;
}

class FAshlarViewContext;
class SBox;
class SOverlay;
class SScrollBox;

DECLARE_DELEGATE_OneParam(FOnAshlarHostEvent, const FAshlarHostEvent& /*Event*/);
DECLARE_DELEGATE_OneParam(FOnAshlarErrors, const TArray<FAshlarError>& /*Errors*/);
/** Return true when the URL was handled. */
DECLARE_DELEGATE_RetVal_OneParam(bool, FOnAshlarOpenUrl, const FString& /*Url*/);

class ASHLARRENDERER_API SAshlarSurface : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarSurface)
		: _Library(EAshlarLibrary::Chat)
		, _Scrollable(true)
		, _AllowLaunchUrl(false)
		, _RevealSeconds(0.16f)
		, _ContentPadding(FMargin(24.f))
		, _MaxContentWidth(0.f)
	{}
		SLATE_ARGUMENT(EAshlarLibrary, Library)
		/** A library of your own (ashlar::LibraryBuilder or a LibrarySpec); overrides Library. */
		SLATE_ARGUMENT(std::shared_ptr<const ashlar::Library>, CustomLibrary)
		/** Views per component; the standard registry when not set. */
		SLATE_ARGUMENT(TSharedPtr<const FAshlarComponentRegistry>, Registry)
		SLATE_ARGUMENT(bool, Scrollable)
		/** Open http(s) links in the system browser when OnOpenUrl does not handle them. */
		SLATE_ARGUMENT(bool, AllowLaunchUrl)
		/** Fade-in of new nodes; 0 shows them at once. */
		SLATE_ARGUMENT(float, RevealSeconds)
		SLATE_ARGUMENT(FMargin, ContentPadding)
		/** Caps the content width (centered); 0 for none. */
		SLATE_ARGUMENT(float, MaxContentWidth)
		SLATE_EVENT(FOnAshlarHostEvent, OnHostEvent)
		SLATE_EVENT(FOnAshlarErrors, OnErrors)
		SLATE_EVENT(FOnAshlarOpenUrl, OnOpenUrl)
	SLATE_END_ARGS()

	SAshlarSurface();
	virtual ~SAshlarSurface() override;
	void Construct(const FArguments& InArgs);

	// Feeding text ----------------------------------------------------------------------------

	/** The whole response so far. `bIsStreaming` false finishes it. */
	void SetProgram(const FString& Text, bool bIsStreaming);
	/** Appends a streamed chunk (starts a stream if none is running). */
	void AppendChunk(const FString& Chunk);
	/** The host ends the stream: the pending tail is finalized, queries run, actions enable. */
	void EndStream();
	/** Clears text, state and widgets. */
	void Reset();
	/** Renders now if text or state changed since the last render. */
	void Flush();

	// Configuration --------------------------------------------------------------------------

	void SetLibrary(EAshlarLibrary InLibrary);
	void SetCustomLibrary(std::shared_ptr<const ashlar::Library> InLibrary);
	/** Tools behind Query() and Mutation(); completions may arrive on any thread. */
	void SetToolProvider(TSharedPtr<ashlar::ToolProvider> InTools);
	void SetAllowLaunchUrl(bool bAllow) { bAllowLaunchUrl = bAllow; }
	void SetOnHostEvent(FOnAshlarHostEvent InDelegate) { OnHostEvent = MoveTemp(InDelegate); }
	void SetOnErrors(FOnAshlarErrors InDelegate) { OnErrors = MoveTemp(InDelegate); }
	void SetOnOpenUrl(FOnAshlarOpenUrl InDelegate) { OnOpenUrl = MoveTemp(InDelegate); }
	/** Scrolls a scrollable surface to Offset px from the top. */
	void SetScrollOffset(float Offset);

	// State ----------------------------------------------------------------------------------

	const FString& GetProgram() const { return Program; }
	bool IsStreaming() const { return bStreaming; }
	const TArray<FAshlarError>& GetErrors() const { return Errors; }
	/** The error list in the wire shape of language.md 8.3 (a JSON array), ready to send to a model. */
	const FString& GetErrorsJson() const { return ErrorsJson; }
	FAshlarReconciler& GetReconciler() const { return *Reconciler; }
	const FAshlarReconcileStats& GetLastStats() const { return Reconciler->GetLastStats(); }
	ashlar::Runtime* GetRuntime() const { return Runtime.Get(); }
	TSharedRef<FAshlarViewContext> GetContext() const { return Context.ToSharedRef(); }
	/** The widget showing the node with this key, or null. */
	TSharedPtr<SWidget> FindNodeWidget(const std::string& Key) const { return Reconciler->FindWidget(Key); }
	/** Time the last render spent in the language runtime (parse + evaluate) and in reconciling, in seconds. */
	double GetLastRuntimeSeconds() const { return LastRuntimeSeconds; }
	double GetLastReconcileSeconds() const { return LastReconcileSeconds; }
	/** The overlay layer (modals, previews). */
	TSharedRef<SOverlay> GetOverlayLayer() const { return OverlayLayer.ToSharedRef(); }

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	/**
	 * Measures the widgets at the widths they are about to be given. Slate measures a widget
	 * before its parent arranges it, so wrapped text, wrapping rows and card grids would be
	 * measured at last frame's width (none at all when new): a block that streamed in, or whose
	 * box narrowed when a sibling arrived, would paint more lines than the box it got. This
	 * arranges the content at `Size` the way paint will, gives every width-dependent widget its
	 * width, and measures the content again.
	 */
	void SettleLayout(const FVector2f& Size, float LayoutScaleMultiplier) const;

	void CreateRuntime();
	void Render();
	void UpdateRoot();
	bool HandleTicker(float DeltaTime);
	void HandleAction(const ashlar::ActionEvent& Event);
	void HandleErrors(const std::vector<ashlar::Error>& InErrors);
	void HandleOverlay(const std::string& Key, const TSharedPtr<SWidget>& Widget);
	void OpenUrl(const FString& Url);

	std::shared_ptr<const ashlar::Library> Library;
	TSharedPtr<const FAshlarComponentRegistry> Registry;
	TSharedPtr<ashlar::ToolProvider> HostTools;
	TUniquePtr<ashlar::ToolProvider> Tools;
	TUniquePtr<ashlar::Runtime> Runtime;
	TSharedPtr<FAshlarViewContext> Context;
	TUniquePtr<FAshlarReconciler> Reconciler;
	/** Kept alive while runtime callbacks may still arrive (tool completions on other threads). */
	TSharedPtr<bool> AliveToken;

	FString Program;
	bool bStreaming = false;
	bool bDirty = false;
	bool bMounted = false;
	bool bRendering = false;
	bool bAllowLaunchUrl = false;
	float RevealSeconds = 0.16f;
	double LastRuntimeSeconds = 0.0;
	double LastReconcileSeconds = 0.0;
	TArray<FAshlarError> Errors;
	FString ErrorsJson = TEXT("[]");
	TMap<FString, TSharedPtr<SWidget>> Overlays;

	TSharedPtr<SBox> RootBox;
	TSharedPtr<SScrollBox> ScrollBox;
	TSharedPtr<SWidget> ShownRoot;
	TSharedPtr<SOverlay> OverlayLayer;
	FTSTicker::FDelegateHandle TickHandle;
	/** The size the last layout pass ran at; a new render or a new width runs it again. */
	mutable FVector2f SettledSize = FVector2f::ZeroVector;
	mutable bool bSettlePending = true;

	FOnAshlarHostEvent OnHostEvent;
	FOnAshlarErrors OnErrors;
	FOnAshlarOpenUrl OnOpenUrl;
};
