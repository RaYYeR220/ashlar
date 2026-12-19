#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/GameModeBase.h"
#include "AshlarGalleryGameMode.generated.h"

class SAshlarGallery;

/**
 * Fills the viewport with the primitives gallery (the level behind it is not rendered).
 *
 * With -AshlarShots=<dir> it captures every page in both themes and quits:
 *   -AshlarShots=C:/out [-AshlarPages=charts,forms] [-AshlarThemes=light,dark]
 */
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
	struct FShot
	{
		FString Page;
		FString Theme;
	};

	void StartShotSequence(const FString& Directory);
	bool TickShots(float DeltaTime);

	TSharedPtr<SAshlarGallery> Gallery;
	TArray<FShot> Shots;
	FString ShotDirectory;
	int32 ShotIndex = 0;
	float ShotClock = 0.f;
	bool bShotRequested = false;
	FTSTicker::FDelegateHandle ShotTicker;
};
