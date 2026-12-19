#include "SAshlarGallery.h"

#include "Theme/AshlarStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

void SAshlarGallery::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAshlarStyle::BrushAttr("Ashlar.Surface.Background"))
		.Padding(AshlarTokens::SpaceXl)
		[
			SNew(STextBlock)
			.Font(FAshlarStyle::Font(EAshlarText::HeadingLg))
			.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralPrimary))
			.Text(INVTEXT("Ashlar"))
		]
	];
}
