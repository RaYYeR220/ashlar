#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AshlarGalleryGameMode.generated.h"

class SAshlarGallery;

/** Fills the viewport with the primitives gallery. The level behind it is not rendered. */
UCLASS()
class AAshlarGalleryGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAshlarGalleryGameMode();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	TSharedPtr<SAshlarGallery> Gallery;
};
