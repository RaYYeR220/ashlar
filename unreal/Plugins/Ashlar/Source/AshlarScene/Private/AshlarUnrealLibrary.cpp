#include "AshlarUnrealLibrary.h"

#include "AshlarLang.h"
#include "AshlarModelLoader.h"
#include "AshlarTypes.h"
#include "Dom/JsonObject.h"
#include "SAshlarModelViewport.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <ashlar/authoring.h>

#define LOCTEXT_NAMESPACE "AshlarUnrealLibrary"

namespace AshlarUnrealLibrary
{
	const ashlar::AuthoredLibrary& Additions()
	{
		static const ashlar::AuthoredLibrary::Result Built = []
		{
			using ashlar::Schema;
			return ashlar::LibraryBuilder()
				.component("ModelPreview",
					"Interactive 3D view of a GLB or glTF model inside the game (drag to orbit, scroll to zoom). src is the model's URL, "
					"for example a generated model's modelUrl; while src is empty it shows a placeholder.",
					{ { "src", Schema::string().optional() }, { "title", Schema::string().optional() } }, "Unreal")
				.action("PlaceInWorld", "Places a GLB or glTF model in the game level, in front of the player (or in the editor's level).",
					{ { "src", Schema::string() }, { "label", Schema::string().optional() } })
				.groupNotes("Unreal", {
					"- Put ModelPreview directly in the Card to show a 3D model, e.g. ModelPreview(gen.data.modelUrl, \"Lantern\").",
					"- Pair it with Button(\"Place in level\", @PlaceInWorld(gen.data.modelUrl)) so the player can drop the model into the game." })
				.root("ModelPreview")
				.build();
		}();
		check(Built.ok());
		return *Built.library;
	}

	FAshlarLibraryProfile MakeProfile()
	{
		FAshlarLibraryProfile Profile = FAshlarLibraryProfile::Standard(EAshlarLibrary::Chat);
		FString Error;
		const ashlar::Value Spec = AshlarSpec::Extend(Profile.Spec, Additions(), { { TEXT("Card"), TEXT("children") } }, &Error);
		const ashlar::Library::LoadResult Loaded = Spec.isObject() ? ashlar::Library::fromSpec(Spec) : ashlar::Library::LoadResult{};
		if (!Loaded.library)
		{
			UE_LOG(LogTemp, Error, TEXT("Ashlar: the Unreal library could not be built: %s %s"), *Error, *AshlarLang::ToFString(Loaded.error));
			return Profile;
		}
		Profile.Id = TEXT("ashlar-unreal");
		// After tool calls, models like to explain what they found; a chat answer here is only the program.
		Profile.ExtraRules.Add(TEXT("Reply with the openui-lang program only, starting with `root = Card(`: no explanation before or after it, also after tool calls."));
		Profile.Spec = Spec;
		Profile.Library = Loaded.library;
		const TSharedRef<FAshlarComponentRegistry> Registry = FAshlarComponentRegistry::CreateStandard();
		RegisterViews(*Registry);
		Profile.Registry = Registry;
		return Profile;
	}

	void RegisterViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register<FAshlarModelPreviewView>(TEXT("ModelPreview"));
	}

	FString PlaceInWorldUrl(const FAshlarHostEvent& Event)
	{
		TSharedPtr<FJsonObject> Params;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Event.ParamsJson);
		FString Url;
		if (Event.Type == TEXT("PlaceInWorld") && FJsonSerializer::Deserialize(Reader, Params) && Params.IsValid())
		{
			Params->TryGetStringField(TEXT("src"), Url);
		}
		return Url;
	}
}

TSharedRef<SWidget> FAshlarModelPreviewView::Create(const FAshlarNode& Node, FAshlarViewContext& Context)
{
	const FSlateColor Light(FLinearColor(0.92f, 0.93f, 0.96f));
	const FSlateColor Dim(FLinearColor(0.62f, 0.64f, 0.7f));
	TSharedRef<SWidget> Widget = SNew(SBox)
		.HeightOverride(320.f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SAssignNew(Viewport, SAshlarModelViewport)
				.Height(320.f)
				.Radius(AshlarTokens::RadiusXl)
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			.Padding(AshlarTokens::SpaceM)
			[
				SAssignNew(Title, STextBlock)
				.Font(FAshlarStyle::Font(EAshlarText::LabelHeavy))
				.ColorAndOpacity(Light)
				.Visibility(EVisibility::HitTestInvisible)
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(AshlarTokens::SpaceM)
			[
				SAssignNew(Status, STextBlock)
				.Font(FAshlarStyle::Font(EAshlarText::LabelXs))
				.ColorAndOpacity(Dim)
				.Visibility(EVisibility::HitTestInvisible)
			]
		];
	Update(Node, Context);
	return Widget;
}

void FAshlarModelPreviewView::SetStatus(const FText& Text, bool bError)
{
	Status->SetText(Text);
	Status->SetColorAndOpacity(bError ? FSlateColor(FLinearColor(1.f, 0.55f, 0.5f)) : FSlateColor(FLinearColor(0.62f, 0.64f, 0.7f)));
}

void FAshlarModelPreviewView::Update(const FAshlarNode& Node, FAshlarViewContext& Context)
{
	const FAshlarProps& Props = Node.Props();
	Title->SetText(Props.Text("title"));
	// A URL is used once its statement is complete (a streaming one may be cut short).
	const FString Src = Props.IsPartial() ? Source : Props.String("src");
	if (Src == Source && (Viewport->HasModel() || !Src.IsEmpty()))
	{
		return;
	}
	Source = Src;
	if (Source.IsEmpty())
	{
		Viewport->ClearModel();
		SetStatus(LOCTEXT("Empty", "The model appears here once it is generated."), false);
		return;
	}

	SetStatus(LOCTEXT("Loading", "Loading model\u2026"), false);
	const TWeakPtr<SAshlarModelViewport> WeakViewport = Viewport;
	const TWeakPtr<STextBlock> WeakStatus = Status;
	const FString Requested = Source;
	const TWeakPtr<IAshlarComponentView> WeakView = AsShared();
	FAshlarModelLoader::Load(Source, [WeakViewport, WeakStatus, WeakView, Requested](TSharedPtr<const FAshlarGltfModel> Model, const FString& Error)
	{
		const TSharedPtr<IAshlarComponentView> View = WeakView.Pin();
		const TSharedPtr<SAshlarModelViewport> PinnedViewport = WeakViewport.Pin();
		const TSharedPtr<STextBlock> PinnedStatus = WeakStatus.Pin();
		if (!View.IsValid() || !PinnedViewport.IsValid() || !PinnedStatus.IsValid()
			|| static_cast<FAshlarModelPreviewView*>(View.Get())->GetSource() != Requested)
		{
			return;
		}
		FAshlarModelPreviewView* Self = static_cast<FAshlarModelPreviewView*>(View.Get());
		if (!Model.IsValid())
		{
			Self->SetStatus(FText::FromString(Error), true);
			return;
		}
		PinnedViewport->SetModel(Model);
		Self->SetStatus(FText::Format(LOCTEXT("Loaded", "{0} triangles  \u00B7  drag to orbit, scroll to zoom"), FText::AsNumber(Model->TriangleCount)), false);
	});
}

#undef LOCTEXT_NAMESPACE
