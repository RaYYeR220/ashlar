#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

/** Every Ashlar primitive with realistic sample data, one page per family. */
class SAshlarGallery : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarGallery) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
