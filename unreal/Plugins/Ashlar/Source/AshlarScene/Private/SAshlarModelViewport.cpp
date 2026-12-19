#include "SAshlarModelViewport.h"

#include "AshlarModelLoader.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureCube.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "PreviewScene.h"
#include "ProceduralMeshComponent.h"
#include "Rendering/DrawElements.h"
#include "Theme/AshlarPaint.h"
#include "Theme/AshlarStyle.h"

namespace
{
	/** A triangle facing `Facing`: Unreal's front faces are wound clockwise, so the reversed cross product points out of the front. */
	void AddFacingTriangle(TArray<int32>& Indices, const TArray<FVector>& Points, int32 A, int32 B, int32 C, const FVector& Facing)
	{
		const FVector Front = FVector::CrossProduct(Points[C] - Points[A], Points[B] - Points[A]);
		if (FVector::DotProduct(Front, Facing) >= 0.0)
		{
			Indices.Append({ A, B, C });
		}
		else
		{
			Indices.Append({ A, C, B });
		}
	}

	/** A sphere seen from inside: the studio backdrop. */
	void BuildDome(UProceduralMeshComponent* Mesh, float Radius)
	{
		constexpr int32 Rings = 16;
		constexpr int32 Segments = 32;
		TArray<FVector> Points;
		TArray<FVector> Normals;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const double Theta = PI * Ring / Rings;
			for (int32 Segment = 0; Segment <= Segments; ++Segment)
			{
				const double Phi = 2.0 * PI * Segment / Segments;
				const FVector Direction(FMath::Sin(Theta) * FMath::Cos(Phi), FMath::Sin(Theta) * FMath::Sin(Phi), FMath::Cos(Theta));
				Points.Add(Direction * Radius);
				Normals.Add(-Direction);
			}
		}
		TArray<int32> Indices;
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Segment = 0; Segment < Segments; ++Segment)
			{
				const int32 A = Ring * (Segments + 1) + Segment;
				const int32 B = A + Segments + 1;
				const FVector Inward = -(Points[A] + Points[B + 1]).GetSafeNormal();
				AddFacingTriangle(Indices, Points, A, B, A + 1, Inward);
				AddFacingTriangle(Indices, Points, A + 1, B, B + 1, Inward);
			}
		}
		Mesh->CreateMeshSection(0, Points, Indices, Normals, TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}

	/** A round floor disc facing up. */
	void BuildFloor(UProceduralMeshComponent* Mesh, float Radius)
	{
		constexpr int32 Segments = 48;
		TArray<FVector> Points = { FVector::ZeroVector };
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const double Phi = 2.0 * PI * Segment / Segments;
			Points.Add(FVector(FMath::Cos(Phi), FMath::Sin(Phi), 0.0) * Radius);
		}
		TArray<FVector> Normals;
		Normals.Init(FVector::UpVector, Points.Num());
		TArray<int32> Indices;
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			AddFacingTriangle(Indices, Points, 0, 1 + Segment, 1 + (Segment + 1) % Segments, FVector::UpVector);
		}
		Mesh->CreateMeshSection(0, Points, Indices, Normals, TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}
}

SAshlarModelViewport::SAshlarModelViewport() = default;

SAshlarModelViewport::~SAshlarModelViewport()
{
	Scene.Reset();
}

void SAshlarModelViewport::Construct(const FArguments& InArgs)
{
	Height = InArgs._Height;
	bAutoRotate = InArgs._AutoRotate;
	CornerRadius = InArgs._Radius;
	SetCanTick(true);
	CreateScene();
}

void SAshlarModelViewport::CreateScene()
{
	FPreviewScene::ConstructionValues Values;
	Values.SetEditor(false);
	Values.SetCreatePhysicsScene(false);
	Values.SetCreateDefaultLighting(true);
	Values.SetLightRotation(FRotator(-42.f, -58.f, 0.f));
	Values.SetLightBrightness(3.2f);
	Values.SetSkyBrightness(1.1f);
	Values.ShouldSimulatePhysics(false);
	Values.AllowAudioPlayback(false);
	Scene = MakeUnique<FPreviewScene>(Values);
	if (UTextureCube* Sky = LoadObject<UTextureCube>(nullptr, TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Scene->SetSkyCubemap(Sky);
	}

	UPackage* Transient = GetTransientPackage();
	Backdrop = NewObject<UProceduralMeshComponent>(Transient, NAME_None, RF_Transient);
	Backdrop->CastShadow = false;
	BuildDome(Backdrop, 20000.f);
	UMaterialInstanceDynamic* BackdropMaterial = AshlarModelMesh::MakeColorMaterial(Transient, FLinearColor::Black, FLinearColor(0.009f, 0.010f, 0.013f), 1.f);
	Backdrop->SetMaterial(0, BackdropMaterial);
	Owned.Add(BackdropMaterial);
	Scene->AddComponent(Backdrop, FTransform::Identity);

	Floor = NewObject<UProceduralMeshComponent>(Transient, NAME_None, RF_Transient);
	Floor->CastShadow = false;
	BuildFloor(Floor, 1.f);
	UMaterialInstanceDynamic* FloorMaterial = AshlarModelMesh::MakeColorMaterial(Transient, FLinearColor(0.05f, 0.052f, 0.06f), FLinearColor::Black, 0.9f);
	Floor->SetMaterial(0, FloorMaterial);
	Owned.Add(FloorMaterial);
	Scene->AddComponent(Floor, FTransform::Identity);

	Mesh = NewObject<UProceduralMeshComponent>(Transient, NAME_None, RF_Transient);
	Mesh->CastShadow = true;
	Scene->AddComponent(Mesh, FTransform::Identity);

	CaptureComponent = NewObject<USceneCaptureComponent2D>(Transient, NAME_None, RF_Transient);
	CaptureComponent->bCaptureEveryFrame = false;
	CaptureComponent->bCaptureOnMovement = false;
	CaptureComponent->bAlwaysPersistRenderingState = true;
	CaptureComponent->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	CaptureComponent->FOVAngle = 32.f;
	CaptureComponent->ShowFlags.SetFog(false);
	CaptureComponent->ShowFlags.SetAtmosphere(false);
	CaptureComponent->ShowFlags.SetMotionBlur(false);
	CaptureComponent->ShowFlags.SetTemporalAA(false);
	FPostProcessSettings& Post = CaptureComponent->PostProcessSettings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Post.AutoExposureApplyPhysicalCameraExposure = false;
	Post.bOverride_AutoExposureBias = true;
	Post.AutoExposureBias = 0.4f;
	Post.bOverride_DynamicGlobalIlluminationMethod = true;
	Post.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
	Post.bOverride_ReflectionMethod = true;
	Post.ReflectionMethod = EReflectionMethod::None;
	Post.bOverride_VignetteIntensity = true;
	Post.VignetteIntensity = 0.25f;
	Post.bOverride_BloomIntensity = true;
	Post.BloomIntensity = 0.35f;
	Scene->AddComponent(CaptureComponent, FTransform::Identity);
	Scene->UpdateCaptureContents();
	UpdateCamera();
}

void SAshlarModelViewport::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Mesh);
	Collector.AddReferencedObject(Backdrop);
	Collector.AddReferencedObject(Floor);
	Collector.AddReferencedObject(CaptureComponent);
	Collector.AddReferencedObject(Target);
	Collector.AddReferencedObjects(Owned);
}

void SAshlarModelViewport::SetModel(const TSharedPtr<const FAshlarGltfModel>& InModel)
{
	if (InModel == Model)
	{
		return;
	}
	Model = InModel;
	TArray<UObject*> Created;
	if (Model.IsValid())
	{
		AshlarModelMesh::Build(Mesh, *Model, Created);
		const FBox Bounds = Model->Bounds.IsValid ? Model->Bounds : FBox(FVector(-50.0), FVector(50.0));
		Focus = Bounds.GetCenter();
		ModelRadius = FMath::Max(1.f, static_cast<float>(Bounds.GetExtent().Size()));
		Floor->SetWorldLocation(FVector(Focus.X, Focus.Y, Bounds.Min.Z - 0.5));
		Floor->SetWorldScale3D(FVector(ModelRadius * 2.2f));
	}
	else
	{
		Mesh->ClearAllMeshSections();
	}
	Owned.RemoveAll([this](const TObjectPtr<UObject>& Object) { return Object && Object->GetOuter() == Mesh; });
	for (UObject* Object : Created)
	{
		Owned.Add(Object);
	}
	Zoom = 1.f;
	UpdateCamera();
}

void SAshlarModelViewport::ClearModel()
{
	SetModel(nullptr);
}

void SAshlarModelViewport::SetView(float InYaw, float InPitch)
{
	Yaw = InYaw;
	Pitch = FMath::Clamp(InPitch, -80.f, 10.f);
	LastInteraction = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
	UpdateCamera();
}

void SAshlarModelViewport::UpdateCamera()
{
	if (!CaptureComponent)
	{
		return;
	}
	// FOVAngle is horizontal: fit the model inside the narrower (vertical) half-angle.
	const float Aspect = WantedSize.Y > 0 ? static_cast<float>(WantedSize.X) / WantedSize.Y : 16.f / 9.f;
	const float HalfHorizontal = FMath::DegreesToRadians(CaptureComponent->FOVAngle * 0.5f);
	const float HalfVertical = FMath::Atan(FMath::Tan(HalfHorizontal) / FMath::Max(Aspect, 0.1f));
	const float Distance = (ModelRadius / FMath::Sin(FMath::Min(HalfHorizontal, HalfVertical))) * 1.12f * Zoom;
	const FVector Direction = FRotator(Pitch, Yaw, 0.f).Vector();
	const FVector Location = Focus - Direction * Distance;
	CaptureComponent->SetWorldLocationAndRotation(Location, Direction.Rotation());
	bDirty = true;
}

void SAshlarModelViewport::EnsureTarget(const FIntPoint& Size)
{
	const FIntPoint Clamped(FMath::Clamp(Size.X, 64, 2048), FMath::Clamp(Size.Y, 64, 2048));
	if (Target && Target->SizeX == Clamped.X && Target->SizeY == Clamped.Y)
	{
		return;
	}
	if (!Target)
	{
		Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
		Target->ClearColor = FLinearColor::Black;
	}
	Target->InitCustomFormat(Clamped.X, Clamped.Y, PF_B8G8R8A8, false);
	Target->UpdateResourceImmediate(true);
	CaptureComponent->TextureTarget = Target;
	Brush.SetResourceObject(Target);
	Brush.ImageSize = FVector2D(Clamped.X, Clamped.Y);
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.OutlineSettings.CornerRadii = FVector4(CornerRadius, CornerRadius, CornerRadius, CornerRadius);
	Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	Brush.OutlineSettings.Width = 0.f;
	Brush.TintColor = FSlateColor(FLinearColor::White);
	bDirty = true;
}

void SAshlarModelViewport::Capture()
{
	if (CaptureComponent && Target && FApp::CanEverRender())
	{
		CaptureComponent->CaptureScene();
		bCapturedOnce = true;
	}
	bDirty = false;
}

void SAshlarModelViewport::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	// Supersampled: the texture is drawn smaller than it renders, which smooths edges.
	const FVector2f Local = FVector2f(Geometry.GetLocalSize());
	const float Scale = Geometry.Scale * 1.5f;
	WantedSize = FIntPoint(FMath::RoundToInt(Local.X * Scale), FMath::RoundToInt(Local.Y * Scale));
	if (Local.X > 1.f && Local.Y > 1.f)
	{
		const bool bResized = !Target || Target->SizeX != FMath::Clamp(WantedSize.X, 64, 2048) || Target->SizeY != FMath::Clamp(WantedSize.Y, 64, 2048);
		EnsureTarget(WantedSize);
		if (bResized)
		{
			UpdateCamera();
		}
	}
	if (bAutoRotate && Model.IsValid() && !bDragging && CurrentTime - LastInteraction > 4.0)
	{
		Yaw = FMath::Fmod(Yaw + DeltaTime * 14.f, 360.f);
		UpdateCamera();
	}
	if (bDirty && Target)
	{
		Capture();
	}
}

FVector2D SAshlarModelViewport::ComputeDesiredSize(float) const
{
	return FVector2D(Height * 16.f / 9.f, Height);
}

int32 SAshlarModelViewport::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
	int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(Geometry.GetLocalSize());
	if (Target && bCapturedOnce)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(), &Brush, ESlateDrawEffect::None, FLinearColor::White);
	}
	else
	{
		AshlarPaint::RoundedBox(Out, Layer, Geometry, FVector2f::ZeroVector, Size, FLinearColor(0.018f, 0.019f, 0.024f), CornerRadius);
	}
	return Layer + 1;
}

FReply SAshlarModelViewport::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton || Event.GetEffectingButton() == EKeys::RightMouseButton)
	{
		bDragging = true;
		LastInteraction = FSlateApplication::Get().GetCurrentTime();
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SAshlarModelViewport::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDragging)
	{
		bDragging = false;
		LastInteraction = FSlateApplication::Get().GetCurrentTime();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SAshlarModelViewport::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}
	const FVector2D Delta = Event.GetCursorDelta();
	Yaw += static_cast<float>(Delta.X) * 0.4f;
	Pitch = FMath::Clamp(Pitch - static_cast<float>(Delta.Y) * 0.3f, -80.f, 10.f);
	LastInteraction = FSlateApplication::Get().GetCurrentTime();
	UpdateCamera();
	return FReply::Handled();
}

FReply SAshlarModelViewport::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Zoom = FMath::Clamp(Zoom * (Event.GetWheelDelta() > 0.f ? 0.9f : 1.1f), 0.4f, 3.f);
	LastInteraction = FSlateApplication::Get().GetCurrentTime();
	UpdateCamera();
	return FReply::Handled();
}

FCursorReply SAshlarModelViewport::OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	return FCursorReply::Cursor(bDragging ? EMouseCursor::GrabHandClosed : EMouseCursor::GrabHand);
}
