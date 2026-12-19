#include "Theme/AshlarStyleSets.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateTypes.h"

namespace AshlarStyleSets
{
	static FLinearColor L(const FColor& C) { return FAshlarStyle::ToLinear(C); }

	void RegisterBrushes(FSlateStyleSet& Set, const FAshlarPalette& P)
	{
		Set.Set("Ashlar.Surface.Background", new FSlateColorBrush(L(P.Background)));
		Set.Set("Ashlar.Surface.Foreground", new FSlateColorBrush(L(P.Foreground)));
	}

	void RegisterWidgetStyles(FSlateStyleSet& Set, const FAshlarPalette& P)
	{
	}
}
