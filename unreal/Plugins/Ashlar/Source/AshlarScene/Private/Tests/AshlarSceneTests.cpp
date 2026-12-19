// GLB loading, the Unreal library extension (ModelPreview, @PlaceInWorld) and its prompt.

#include "AshlarGltf.h"
#include "AshlarLang.h"
#include "AshlarMonidTools.h"
#include "AshlarModelLoader.h"
#include "AshlarToolSet.h"
#include "AshlarUnrealLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "ProceduralMeshComponent.h"
#include "SAshlarModelViewport.h"
#include "SAshlarSurface.h"
#include "Tests/AutomationCommon.h"

#include <ashlar/authoring.h>
#include <algorithm>
#include <ashlar/parser.h>
#include <ashlar/prompt.h>
#include <ashlar/runtime.h>

namespace AshlarSceneTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	static TArray<uint8> LanternBytes()
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *FAshlarModelLoader::ResolveLocalPath(TEXT("ashlar-sample://lantern.glb")));
		return Bytes;
	}
}

using namespace AshlarSceneTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSceneGltfTest, "Ashlar.Scene.Gltf.Lantern", TestFlags)
bool FAshlarSceneGltfTest::RunTest(const FString&)
{
	const TArray<uint8> Bytes = LanternBytes();
	if (!TestTrue(TEXT("sample model on disk"), Bytes.Num() > 1000))
	{
		return false;
	}
	FString Error;
	const TSharedPtr<FAshlarGltfModel> Model = AshlarGltf::Parse(Bytes, &Error);
	if (!TestTrue(FString::Printf(TEXT("parsed (%s)"), *Error), Model.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("two primitives"), Model->Sections.Num(), 2);
	TestEqual(TEXT("vertices"), Model->VertexCount, 300);
	TestEqual(TEXT("triangles"), Model->TriangleCount, 148);
	TestEqual(TEXT("materials"), Model->Materials.Num(), 2);
	if (TestEqual(TEXT("one image"), Model->Images.Num(), 1))
	{
		TestTrue(TEXT("PNG decoded to 64x64 BGRA"), Model->Images[0].Width == 64 && Model->Images[0].Height == 64 && Model->Images[0].Pixels.Num() == 64 * 64 * 4);
	}
	if (Model->Materials.Num() == 2)
	{
		TestEqual(TEXT("brass uses the texture"), Model->Materials[0].BaseColorImage, 0);
		TestTrue(TEXT("brass is metallic"), FMath::IsNearlyEqual(Model->Materials[0].Metallic, 0.85f));
		TestTrue(TEXT("glass glows"), Model->Materials[1].Emissive.R > 0.9f && Model->Materials[1].Emissive.G > 0.5f);
	}
	// glTF metres, Y up -> centimetres, Z up: the lantern is 0.64 m wide and 1.32 m tall.
	TestTrue(TEXT("height on Z in cm"), FMath::IsNearlyEqual(Model->Bounds.Max.Z, 132.0, 0.5) && FMath::IsNearlyEqual(Model->Bounds.Min.Z, 0.0, 0.5));
	TestTrue(TEXT("width in cm"), FMath::IsNearlyEqual(Model->Bounds.GetSize().X, 64.0, 0.5) && FMath::IsNearlyEqual(Model->Bounds.GetSize().Y, 64.0, 0.5));
	bool bNormals = true;
	bool bUvs = true;
	for (const FAshlarGltfSection& Section : Model->Sections)
	{
		bNormals &= Section.Normals.Num() == Section.Positions.Num();
		bUvs &= Section.UV0.Num() == Section.Positions.Num();
	}
	TestTrue(TEXT("normals per vertex"), bNormals);
	TestTrue(TEXT("uvs per vertex"), bUvs);

	// The base plate's top face points up in Unreal space.
	const FAshlarGltfSection& Metal = Model->Sections[0];
	int32 Up = 0;
	for (const FVector& Normal : Metal.Normals)
	{
		Up += Normal.Z > 0.99 ? 1 : 0;
	}
	TestTrue(TEXT("up-facing normals on Z"), Up >= 8);

	// Broken input fails with a reason.
	TArray<uint8> Garbage = { 'n', 'o', 't', ' ', 'g', 'l', 'b' };
	TestFalse(TEXT("garbage rejected"), AshlarGltf::Parse(Garbage, &Error).IsValid());
	TestFalse(TEXT("with a reason"), Error.IsEmpty());
	TArray<uint8> Truncated(Bytes.GetData(), Bytes.Num() / 2);
	TestFalse(TEXT("truncated GLB rejected"), AshlarGltf::Parse(Truncated, &Error).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSceneMeshTest, "Ashlar.Scene.Gltf.ProceduralMesh", TestFlags)
bool FAshlarSceneMeshTest::RunTest(const FString&)
{
	const TSharedPtr<FAshlarGltfModel> Model = AshlarGltf::Parse(LanternBytes());
	if (!TestTrue(TEXT("parsed"), Model.IsValid()))
	{
		return false;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(GetTransientPackage());
	TArray<UObject*> Created;
	AshlarModelMesh::Build(Mesh, *Model, Created);
	TestEqual(TEXT("sections"), Mesh->GetNumSections(), 2);
	TestEqual(TEXT("section 0 vertices"), Mesh->GetProcMeshSection(0)->ProcVertexBuffer.Num(), Model->Sections[0].Positions.Num());
	TestEqual(TEXT("section 1 indices"), Mesh->GetProcMeshSection(1)->ProcIndexBuffer.Num(), Model->Sections[1].Indices.Num());
	TestNotNull(TEXT("material on section 0"), Mesh->GetMaterial(0));
	TestTrue(TEXT("texture + two material instances"), Created.Num() == 3);
	TestTrue(TEXT("model material loaded"), AshlarModelMesh::BaseMaterial() && AshlarModelMesh::BaseMaterial()->GetPathName().Contains(TEXT("M_AshlarModel")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarSceneLibraryTest, "Ashlar.Scene.Library.Extension", TestFlags)
bool FAshlarSceneLibraryTest::RunTest(const FString&)
{
	// The signature patch matches what the core's own extend writes.
	TestEqual(TEXT("union in array"), AshlarSpec::AddToSignatureUnion(TEXT("Card(children: (A | B)[], sources?: {url?: string, title: string}[])"), TEXT("children"), TEXT("Z")),
		TEXT("Card(children: (A | B | Z)[], sources?: {url?: string, title: string}[])"));
	TestEqual(TEXT("single type array"), AshlarSpec::AddToSignatureUnion(TEXT("Stack(children: A[])"), TEXT("children"), TEXT("Z")), TEXT("Stack(children: (A | Z)[])"));
	TestEqual(TEXT("optional union"), AshlarSpec::AddToSignatureUnion(TEXT("Row(lead?: A | B, title: string)"), TEXT("lead"), TEXT("Z")), TEXT("Row(lead?: A | B | Z, title: string)"));
	TestEqual(TEXT("unknown prop unchanged"), AshlarSpec::AddToSignatureUnion(TEXT("X(a: A[])"), TEXT("b"), TEXT("Z")), TEXT("X(a: A[])"));
	{
		using ashlar::Schema;
		const auto Base = ashlar::LibraryBuilder()
			.component("Card", "c", { { "children", Schema::array(Schema::unionOf({ Schema::component("Text"), Schema::component("Image") })) }, { "title", Schema::string().optional() } })
			.component("Text", "t", { { "text", Schema::string() } })
			.component("Image", "i", { { "src", Schema::string() } })
			.root("Card").build();
		ashlar::LibraryExtension Extension;
		Extension.add.push_back({ { "Viewport", "v", { { "src", Schema::string().optional() } } }, std::vector<std::string>{ "Card.children" } });
		const auto Core = Base.library->extend(Extension);
		const auto Mini = ashlar::LibraryBuilder().component("Viewport", "v", { { "src", Schema::string().optional() } }).root("Viewport").build();
		const ashlar::Value Ours = AshlarSpec::Extend(Base.library->toSpec(), *Mini.library, { { TEXT("Card"), TEXT("children") } });
		const ashlar::Value* OurCard = Ours.find("components") ? Ours.find("components")->find("Card") : nullptr;
		TestEqual(TEXT("same Card signature as the core's extend"),
			AshlarLang::ToFString(OurCard && OurCard->find("signature") ? OurCard->find("signature")->asStringOr() : std::string()),
			AshlarLang::ToFString(Core.library->signature("Card")));
	}

	const FAshlarLibraryProfile Profile = AshlarUnrealLibrary::MakeProfile();
	if (!TestTrue(TEXT("profile built"), Profile.IsValid() && Profile.Id == TEXT("ashlar-unreal")))
	{
		return false;
	}
	TestNotNull(TEXT("ModelPreview in the library"), Profile.Library->component("ModelPreview"));
	const std::vector<std::string>& Actions = Profile.Library->actionNames();
	TestTrue(TEXT("PlaceInWorld is an action"), std::find(Actions.begin(), Actions.end(), "PlaceInWorld") != Actions.end());
	TestTrue(TEXT("registry has the view"), Profile.Registry->Contains("ModelPreview") && Profile.Registry->MissingFrom(*Profile.Library).Num() == 0);

	const FString Prompt = AshlarLang::ToFString(ashlar::generateSystemPrompt(Profile.Spec, Profile.BaseOptions));
	TestTrue(TEXT("prompt lists ModelPreview"), Prompt.Contains(TEXT("ModelPreview(src?: string, title?: string)")));
	TestTrue(TEXT("Card accepts it"), Prompt.Contains(TEXT("| Carousel | ModelPreview)[]")));
	TestTrue(TEXT("prompt lists PlaceInWorld"), Prompt.Contains(TEXT("PlaceInWorld(src: string, label?: string)")));
	TestTrue(TEXT("group notes"), Prompt.Contains(TEXT("@PlaceInWorld(gen.data.modelUrl)")));

	// With Monid's tools: the prompt teaches monid_run for Query and Mutation.
	const TSharedRef<FAshlarToolHub> Hub = MakeShared<FAshlarToolHub>();
	FAshlarMonidToolsConfig MonidConfig;
	Hub->Add(FAshlarMonidTools::Create(MonidConfig));
	const FString WithTools = AshlarPrompt::SystemPrompt(Profile, &Hub.Get());
	TestTrue(TEXT("tool listed"), WithTools.Contains(TEXT("monid_run")));
	TestTrue(TEXT("query taught"), WithTools.Contains(TEXT("Query(")));
	TestTrue(TEXT("monid rules"), WithTools.Contains(TEXT("monid_discover")));

	// A program using both parses with no errors and fires the host event.
	const char* Program =
		"root = Card([title, preview, place])\n"
		"title = CardHeader(\"Lantern\")\n"
		"preview = ModelPreview(\"ashlar-sample://lantern.glb\", \"Brass lantern\")\n"
		"place = Buttons([Button(\"Place in level\", @PlaceInWorld(\"ashlar-sample://lantern.glb\", \"Lantern\"))])\n";
	const ashlar::ParseResult Parsed = ashlar::parse(Program, *Profile.Library);
	TestEqual(TEXT("no parse errors"), static_cast<int32>(Parsed.meta.errors.size()), 0);

	TArray<FAshlarHostEvent> Events;
	const TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).CustomLibrary(Profile.Library).Registry(Profile.Registry)
		.OnHostEvent_Lambda([&Events](const FAshlarHostEvent& Event) { Events.Add(Event); });
	Surface->SetProgram(AshlarLang::ToFString(Program), false);
	Surface->Flush();
	int32 Errors = 0;
	for (const FAshlarError& Error : Surface->GetErrors())
	{
		Errors += Error.bWarning ? 0 : 1;
	}
	TestEqual(TEXT("rendered with no errors"), Errors, 0);
	ashlar::Runtime* Runtime = Surface->GetRuntime();
	for (const ashlar::RenderNode& Node : Runtime->tree().nodes)
	{
		if (Node.element && Node.element->typeName == "Button")
		{
			const ashlar::Value* Action = Node.element->props.find("action");
			Runtime->triggerAction("Place in level", std::nullopt, Action ? *Action : ashlar::Value());
		}
	}
	if (TestEqual(TEXT("one host event"), Events.Num(), 1))
	{
		TestEqual(TEXT("custom action type"), Events[0].Type, TEXT("PlaceInWorld"));
		TestEqual(TEXT("model URL"), AshlarUnrealLibrary::PlaceInWorldUrl(Events[0]), TEXT("ashlar-sample://lantern.glb"));
	}
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_THREE_PARAMETER(FAshlarWaitForPreview, TSharedPtr<SAshlarSurface>, Surface, FAutomationTestBase*, Test, double, StartSeconds);
bool FAshlarWaitForPreview::Update()
{
	Surface->Flush();
	TSharedPtr<SWidget> Found;
	TFunction<void(const TSharedRef<SWidget>&)> Visit = [&Found, &Visit](const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("SAshlarModelViewport"))
		{
			Found = Widget;
			return;
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num() && !Found.IsValid(); ++Index)
		{
			Visit(Children->GetChildAt(Index));
		}
	};
	Visit(Surface.ToSharedRef());
	const bool bLoaded = Found.IsValid() && StaticCastSharedPtr<SAshlarModelViewport>(Found)->HasModel();
	if (!bLoaded && FPlatformTime::Seconds() - StartSeconds < 20.0)
	{
		return false;
	}
	Test->TestTrue(TEXT("ModelPreview widget built"), Found.IsValid());
	Test->TestTrue(TEXT("model loaded into the viewport"), bLoaded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAshlarScenePreviewTest, "Ashlar.Scene.ModelPreview.Loads", TestFlags)
bool FAshlarScenePreviewTest::RunTest(const FString&)
{
	const FAshlarLibraryProfile Profile = AshlarUnrealLibrary::MakeProfile();
	const TSharedRef<SAshlarSurface> Surface = SNew(SAshlarSurface).CustomLibrary(Profile.Library).Registry(Profile.Registry);
	FAshlarModelLoader::ClearCache();
	Surface->SetProgram(TEXT("root = Card([p])\np = ModelPreview(\"ashlar-sample://lantern.glb\", \"Lantern\")"), false);
	ADD_LATENT_AUTOMATION_COMMAND(FAshlarWaitForPreview(Surface, this, FPlatformTime::Seconds()));
	return true;
}
