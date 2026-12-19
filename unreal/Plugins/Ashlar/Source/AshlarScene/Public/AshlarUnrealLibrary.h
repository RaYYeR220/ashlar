// openui-chat extended with Unreal-native pieces, authored with LibraryBuilder so the core
// writes their signatures, JSON Schema and prompt lines:
//
//   ModelPreview(src?: string, title?: string)  an interactive 3D view of a GLB/glTF model
//   @PlaceInWorld(src: string, label?: string)  a host event: spawn the model in the level
//
// ModelPreview joins Card's children; PlaceInWorld works in any action slot (Button, ...).
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentView.h"
#include "AshlarLibraryProfile.h"

namespace ashlar
{
	class AuthoredLibrary;
}

namespace AshlarUnrealLibrary
{
	/** The components and actions added to openui-chat. */
	ASHLARSCENE_API const ashlar::AuthoredLibrary& Additions();

	/** openui-chat + ModelPreview + PlaceInWorld, its registry and prompt options. */
	ASHLARSCENE_API FAshlarLibraryProfile MakeProfile();

	/** Registers the ModelPreview view. */
	ASHLARSCENE_API void RegisterViews(FAshlarComponentRegistry& Registry);

	/** The PlaceInWorld event's model URL (params.src), or empty. */
	ASHLARSCENE_API FString PlaceInWorldUrl(const struct FAshlarHostEvent& Event);
}

/** ModelPreview: an SAshlarModelViewport with a title and a status line. */
class ASHLARSCENE_API FAshlarModelPreviewView final : public IAshlarComponentView
{
public:
	virtual TSharedRef<SWidget> Create(const FAshlarNode& Node, FAshlarViewContext& Context) override;
	virtual void Update(const FAshlarNode& Node, FAshlarViewContext& Context) override;

	TSharedPtr<class SAshlarModelViewport> GetViewport() const { return Viewport; }
	const FString& GetSource() const { return Source; }

private:
	void SetStatus(const FText& Text, bool bError);

	TSharedPtr<class SAshlarModelViewport> Viewport;
	TSharedPtr<class STextBlock> Title;
	TSharedPtr<class STextBlock> Status;
	FString Source;
};
