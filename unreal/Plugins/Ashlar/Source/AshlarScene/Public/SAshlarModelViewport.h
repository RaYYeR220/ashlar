// A 3D model in a Slate widget: its own preview world (studio backdrop, floor, key light and
// sky light), a procedural mesh built from the model, and a scene capture rendered into a
// texture the widget paints with rounded corners. Drag to orbit, scroll to zoom; it turns
// slowly on its own until touched. Captures only when something changed.
#pragma once

#include "CoreMinimal.h"
#include "AshlarGltf.h"
#include "Styling/SlateBrush.h"
#include "UObject/GCObject.h"
#include "Widgets/SLeafWidget.h"

class FPreviewScene;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

class ASHLARSCENE_API SAshlarModelViewport : public SLeafWidget, public FGCObject
{
public:
	SLATE_BEGIN_ARGS(SAshlarModelViewport)
		: _Height(320.f)
		, _AutoRotate(true)
		, _Radius(12.f)
	{}
		SLATE_ARGUMENT(float, Height)
		SLATE_ARGUMENT(bool, AutoRotate)
		SLATE_ARGUMENT(float, Radius)
	SLATE_END_ARGS()

	SAshlarModelViewport();
	virtual ~SAshlarModelViewport() override;
	void Construct(const FArguments& InArgs);

	void SetModel(const TSharedPtr<const FAshlarGltfModel>& Model);
	void ClearModel();
	bool HasModel() const { return Model.IsValid(); }
	/** Yaw and pitch in degrees (tests and screenshots). */
	void SetView(float InYaw, float InPitch);
	/** Renders the view now (also done on its own when something changed). */
	void Capture();

	// SWidget
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("SAshlarModelViewport"); }

private:
	void CreateScene();
	void UpdateCamera();
	void EnsureTarget(const FIntPoint& Size);

	TUniquePtr<FPreviewScene> Scene;
	TObjectPtr<UProceduralMeshComponent> Mesh;
	TObjectPtr<UProceduralMeshComponent> Backdrop;
	TObjectPtr<UProceduralMeshComponent> Floor;
	TObjectPtr<USceneCaptureComponent2D> CaptureComponent;
	TObjectPtr<UTextureRenderTarget2D> Target;
	TArray<TObjectPtr<UObject>> Owned;
	FSlateBrush Brush;

	TSharedPtr<const FAshlarGltfModel> Model;
	FVector Focus = FVector::ZeroVector;
	float ModelRadius = 50.f;
	float Yaw = 35.f;
	float Pitch = -16.f;
	float Zoom = 1.f;
	float Height = 320.f;
	float CornerRadius = 12.f;
	bool bAutoRotate = true;
	bool bDragging = false;
	bool bDirty = true;
	bool bCapturedOnce = false;
	double LastInteraction = -100.0;
	FIntPoint WantedSize = FIntPoint(640, 360);
};
