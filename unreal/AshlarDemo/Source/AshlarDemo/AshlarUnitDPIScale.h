#pragma once

#include "CoreMinimal.h"
#include "Engine/DPICustomScalingRule.h"
#include "AshlarUnitDPIScale.generated.h"

/** 1 Slate unit = 1 CSS px at 900 px tall, growing with the window so recordings at 1080p stay proportional. */
UCLASS()
class UAshlarUnitDPIScale : public UDPICustomScalingRule
{
	GENERATED_BODY()

public:
	virtual float GetDPIScaleBasedOnSize(FIntPoint Size) const override
	{
		return FMath::Max(1.f, static_cast<float>(Size.Y) / 900.f);
	}
};
