#include "SAshlarSurface.h"

#include "AshlarLang.h"
#include "AshlarLibraries.h"
#include "AshlarRenderer.h"
#include "AshlarViewContext.h"
#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"

#include <ashlar/json.h>
#include <ashlar/runtime.h>

namespace
{
	/**
	 * Delivers tool completions on the game thread, the only thread the runtime may be called
	 * from, and drops them when the surface (or the runtime they belong to) is gone.
	 */
	class FAshlarGameThreadTools final : public ashlar::ToolProvider
	{
	public:
		FAshlarGameThreadTools(TSharedPtr<ashlar::ToolProvider> InInner, TWeakPtr<bool> InAlive)
			: Inner(MoveTemp(InInner)), Alive(MoveTemp(InAlive)) {}

		virtual void callTool(const std::string& Tool, const ashlar::Value& Args, ashlar::ToolCompletion Done) override
		{
			if (!Inner.IsValid())
			{
				Done(ashlar::ToolResult::error("No tools are available"));
				return;
			}
			TWeakPtr<bool> WeakAlive = Alive;
			Inner->callTool(Tool, Args, [WeakAlive, Done = MoveTemp(Done)](ashlar::ToolResult Result) mutable
			{
				if (IsInGameThread())
				{
					if (WeakAlive.IsValid())
					{
						Done(MoveTemp(Result));
					}
					return;
				}
				AsyncTask(ENamedThreads::GameThread, [WeakAlive, Done = MoveTemp(Done), Result = MoveTemp(Result)]() mutable
				{
					if (WeakAlive.IsValid())
					{
						Done(MoveTemp(Result));
					}
				});
			});
		}

	private:
		TSharedPtr<ashlar::ToolProvider> Inner;
		TWeakPtr<bool> Alive;
	};

	FString OptionalText(const std::optional<std::string>& Text)
	{
		return Text ? AshlarLang::ToFString(*Text) : FString();
	}
}

SAshlarSurface::SAshlarSurface() = default;

SAshlarSurface::~SAshlarSurface()
{
	if (TickHandle.IsValid())
	{
		FTSTicker::RemoveTicker(TickHandle);
	}
	AliveToken.Reset();
	if (Reconciler)
	{
		Reconciler->Reset();
	}
	if (Context)
	{
		Context->SetRuntime(nullptr);
	}
	Runtime.Reset();
}

void SAshlarSurface::Construct(const FArguments& InArgs)
{
	Library = InArgs._CustomLibrary ? InArgs._CustomLibrary : AshlarLibraries::Get(InArgs._Library);
	Registry = InArgs._Registry.IsValid() ? InArgs._Registry : TSharedPtr<const FAshlarComponentRegistry>(FAshlarComponentRegistry::CreateStandard());
	bAllowLaunchUrl = InArgs._AllowLaunchUrl;
	RevealSeconds = InArgs._RevealSeconds;
	OnHostEvent = InArgs._OnHostEvent;
	OnErrors = InArgs._OnErrors;
	OnOpenUrl = InArgs._OnOpenUrl;

	Context = MakeShared<FAshlarViewContext>();
	Context->SetUrlHandler([this](const FString& Url) { OpenUrl(Url); });
	Context->SetOverlayHandler([this](const std::string& Key, const TSharedPtr<SWidget>& Widget) { HandleOverlay(Key, Widget); });
	Reconciler = MakeUnique<FAshlarReconciler>(Registry.ToSharedRef(), Context.ToSharedRef());
	Reconciler->SetRevealSeconds(RevealSeconds);

	TSharedRef<SWidget> Content = SNew(SBox)
		.Padding(InArgs._ContentPadding)
		.HAlign(InArgs._MaxContentWidth > 0.f ? HAlign_Center : HAlign_Fill)
		[
			SNew(SBox)
			.MinDesiredWidth(InArgs._MaxContentWidth > 0.f ? InArgs._MaxContentWidth : FOptionalSize())
			.MaxDesiredWidth(InArgs._MaxContentWidth > 0.f ? InArgs._MaxContentWidth : FOptionalSize())
			[
				SAssignNew(RootBox, SBox)
			]
		];
	if (InArgs._Scrollable)
	{
		Content = SAssignNew(ScrollBox, SScrollBox)
			.ScrollBarStyle(&FAshlarStyle::Get().GetWidgetStyle<FScrollBarStyle>("Ashlar.ScrollBar"))
			+ SScrollBox::Slot()
			[
				Content
			];
	}

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Content
		]
		+ SOverlay::Slot()
		[
			SAssignNew(OverlayLayer, SOverlay)
			.Visibility(EVisibility::SelfHitTestInvisible)
		]
	];

	CreateRuntime();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SAshlarSurface::HandleTicker));
}

void SAshlarSurface::CreateRuntime()
{
	Reconciler->Reset();
	Context->Validation().Reset();
	Context->SetRuntime(nullptr);
	Runtime.Reset();
	Tools.Reset();
	for (const TPair<FString, TSharedPtr<SWidget>>& Overlay : Overlays)
	{
		OverlayLayer->RemoveSlot(Overlay.Value.ToSharedRef());
	}
	Overlays.Reset();
	Errors.Reset();
	ErrorsJson = TEXT("[]");
	bMounted = false;
	bDirty = !Program.IsEmpty();
	AliveToken = MakeShared<bool>(true);

	if (!Library)
	{
		UE_LOG(LogAshlarRenderer, Error, TEXT("SAshlarSurface has no component library"));
		UpdateRoot();
		return;
	}

	ashlar::RuntimeOptions Options;
	if (HostTools.IsValid())
	{
		Tools = MakeUnique<FAshlarGameThreadTools>(HostTools, AliveToken);
		Options.tools = Tools.Get();
	}
	const TWeakPtr<SAshlarSurface> WeakThis = SharedThis(this);
	Options.callbacks.onAction = [WeakThis](const ashlar::ActionEvent& Event)
	{
		if (const TSharedPtr<SAshlarSurface> Surface = WeakThis.Pin())
		{
			Surface->HandleAction(Event);
		}
	};
	Options.callbacks.onError = [WeakThis](const ashlar::ErrorList& List)
	{
		if (const TSharedPtr<SAshlarSurface> Surface = WeakThis.Pin())
		{
			Surface->HandleErrors(List);
		}
	};
	Options.clock = [] { return static_cast<std::int64_t>(FPlatformTime::Seconds() * 1000.0); };

	Runtime = MakeUnique<ashlar::Runtime>(Library, MoveTemp(Options));
	Runtime->subscribe([WeakThis]
	{
		// Never call back into the runtime from its listener: render on the next tick.
		if (const TSharedPtr<SAshlarSurface> Surface = WeakThis.Pin())
		{
			Surface->bDirty = true;
		}
	});
	Context->SetRuntime(Runtime.Get());
	UpdateRoot();
}

void SAshlarSurface::SetProgram(const FString& Text, bool bIsStreaming)
{
	if (Text.Equals(Program, ESearchCase::CaseSensitive) && bIsStreaming == bStreaming)
	{
		return;
	}
	Program = Text;
	bStreaming = bIsStreaming;
	bDirty = true;
}

void SAshlarSurface::AppendChunk(const FString& Chunk)
{
	Program += Chunk;
	bStreaming = true;
	bDirty = true;
}

void SAshlarSurface::EndStream()
{
	if (bStreaming)
	{
		bStreaming = false;
		bDirty = true;
	}
}

void SAshlarSurface::SetScrollOffset(float Offset)
{
	if (ScrollBox.IsValid())
	{
		ScrollBox->SetScrollOffset(Offset);
	}
}

void SAshlarSurface::Reset()
{
	Program.Reset();
	bStreaming = false;
	CreateRuntime();
}

void SAshlarSurface::SetLibrary(EAshlarLibrary InLibrary)
{
	SetCustomLibrary(AshlarLibraries::Get(InLibrary));
}

void SAshlarSurface::SetCustomLibrary(std::shared_ptr<const ashlar::Library> InLibrary)
{
	if (InLibrary != Library)
	{
		Library = MoveTemp(InLibrary);
		CreateRuntime();
	}
}

void SAshlarSurface::SetToolProvider(TSharedPtr<ashlar::ToolProvider> InTools)
{
	HostTools = MoveTemp(InTools);
	CreateRuntime();
}

void SAshlarSurface::Flush()
{
	if (bDirty && !bRendering)
	{
		Render();
	}
}

void SAshlarSurface::Render()
{
	bDirty = false;
	if (!Runtime)
	{
		return;
	}
	TGuardValue<bool> Guard(bRendering, true);
	const std::string Text = AshlarLang::ToUtf8(Program);
	const double Start = FPlatformTime::Seconds();
	const ashlar::RenderTree& Tree = Runtime->render(Text, bStreaming);
	const double Rendered = FPlatformTime::Seconds();
	Reconciler->Apply(Tree);
	bSettlePending = true;
	LastRuntimeSeconds = Rendered - Start;
	LastReconcileSeconds = FPlatformTime::Seconds() - Rendered;
	UpdateRoot();
	if (!bMounted)
	{
		bMounted = true;
		Runtime->mount();
	}
	else
	{
		Runtime->commit();
	}
}

void SAshlarSurface::UpdateRoot()
{
	const TSharedPtr<SWidget> Root = Reconciler->GetRootWidget();
	if (Root != ShownRoot)
	{
		ShownRoot = Root;
		RootBox->SetContent(Root.IsValid() ? Root.ToSharedRef() : SNullWidget::NullWidget);
		bSettlePending = true;
	}
}

void SAshlarSurface::SettleLayout(const FVector2f& Size, float LayoutScaleMultiplier) const
{
	bSettlePending = false;
	SettledSize = Size;
	if (Size.X < 1.f)
	{
		return;
	}
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(Size), FSlateLayoutTransform());
	const TSharedRef<SWidget> Content = ChildSlot.GetWidget();
	// Widths do not depend on heights in these layouts, so one round settles them; a second
	// arrangement only confirms it (and measures again if a width still moved).
	AshlarLayout::PushWidths(*this, Geometry);
	Content->SlatePrepass(LayoutScaleMultiplier);
	if (AshlarLayout::PushWidths(*this, Geometry))
	{
		Content->SlatePrepass(LayoutScaleMultiplier);
	}
}

FVector2D SAshlarSurface::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	// The content was just measured at last frame's widths; after a render, measure it at the
	// widths it will be arranged at (this surface's width rarely changes between frames).
	if (bSettlePending && SettledSize.X >= 1.f)
	{
		SettleLayout(SettledSize, LayoutScaleMultiplier);
	}
	return SCompoundWidget::ComputeDesiredSize(LayoutScaleMultiplier);
}

int32 SAshlarSurface::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// The first frame, or a new width (a resized window, a panel sliding in): settle at the
	// width actually given before anything paints.
	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	if (bSettlePending || !FMath::IsNearlyEqual(Size.X, SettledSize.X, 0.25f))
	{
		SettleLayout(Size, GetPrepassLayoutScaleMultiplier());
		const_cast<SAshlarSurface*>(this)->Invalidate(EInvalidateWidgetReason::Layout);
	}
	return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
}

bool SAshlarSurface::HandleTicker(float)
{
	if (Runtime && !bRendering)
	{
		const std::optional<std::int64_t> Due = Runtime->nextTimer();
		const std::int64_t Now = static_cast<std::int64_t>(FPlatformTime::Seconds() * 1000.0);
		if (Due && *Due <= Now)
		{
			Runtime->tick(Now);
		}
	}
	Flush();
	return true;
}

void SAshlarSurface::HandleAction(const ashlar::ActionEvent& Event)
{
	FAshlarHostEvent Out;
	Out.Type = AshlarLang::ToFString(Event.type);
	Out.HumanFriendlyMessage = AshlarLang::ToFString(Event.humanFriendlyMessage);
	Out.ParamsJson = AshlarValue::ToJson(ashlar::Value(Event.params));
	Out.FormStateJson = AshlarValue::ToJson(ashlar::Value(Event.formState));
	Out.FormName = OptionalText(Event.formName);
	Out.Json = AshlarValue::ToJson(Event.toJson());

	if (Event.type == "open_url")
	{
		const ashlar::Value* Url = Event.params.find("url");
		OpenUrl(AshlarValue::ToString(Url));
	}
	OnHostEvent.ExecuteIfBound(Out);
}

void SAshlarSurface::HandleErrors(const std::vector<ashlar::Error>& InErrors)
{
	Errors.Reset();
	ashlar::Array Wire;
	for (const ashlar::Error& Error : InErrors)
	{
		Wire.push_back(Error.toJson());
		FAshlarError& Out = Errors.AddDefaulted_GetRef();
		Out.Source = AshlarLang::ToFString(Error.source);
		Out.Code = AshlarLang::ToFString(Error.code);
		Out.Message = AshlarLang::ToFString(Error.message);
		Out.StatementId = OptionalText(Error.statementId);
		Out.Component = OptionalText(Error.component);
		Out.Hint = OptionalText(Error.hint);
		Out.Path = OptionalText(Error.path);
		Out.ToolName = OptionalText(Error.toolName);
		Out.bWarning = Error.warning;
	}
	ErrorsJson = AshlarLang::ToFString(ashlar::json::write(ashlar::Value(std::move(Wire))));
	OnErrors.ExecuteIfBound(Errors);
}

void SAshlarSurface::HandleOverlay(const std::string& Key, const TSharedPtr<SWidget>& Widget)
{
	const FString Id = AshlarLang::ToFString(Key);
	if (const TSharedPtr<SWidget>* Existing = Overlays.Find(Id))
	{
		OverlayLayer->RemoveSlot(Existing->ToSharedRef());
		Overlays.Remove(Id);
	}
	if (Widget.IsValid())
	{
		OverlayLayer->AddSlot()[Widget.ToSharedRef()];
		Overlays.Add(Id, Widget);
	}
}

void SAshlarSurface::OpenUrl(const FString& Url)
{
	if (Url.IsEmpty())
	{
		return;
	}
	if (OnOpenUrl.IsBound() && OnOpenUrl.Execute(Url))
	{
		return;
	}
	if (bAllowLaunchUrl && (Url.StartsWith(TEXT("https://")) || Url.StartsWith(TEXT("http://"))))
	{
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
	}
}
