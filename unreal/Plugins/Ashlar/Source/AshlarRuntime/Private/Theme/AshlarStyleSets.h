// Brushes and widget styles for one theme. Split from AshlarStyle.cpp so the mapping from
// react-ui SCSS to Slate structs reads as one table per component.
#pragma once

#include "Theme/AshlarStyle.h"

class FSlateStyleSet;

namespace AshlarStyleSets
{
	void RegisterBrushes(FSlateStyleSet& Set, const FAshlarPalette& P);
	void RegisterWidgetStyles(FSlateStyleSet& Set, const FAshlarPalette& P);
}
