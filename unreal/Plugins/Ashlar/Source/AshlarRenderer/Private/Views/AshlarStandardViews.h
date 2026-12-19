// The views of OpenUI's standard components, one file per family. Each Register* function adds
// its family to a registry; AshlarComponentRegistry.cpp calls them all.
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentRegistry.h"

namespace AshlarViews
{
	/** Card, CardHeader, Stack, Separator, Buttons. */
	void RegisterLayoutViews(FAshlarComponentRegistry& Registry);
	/** TextContent, MarkDownRenderer, Label, Callout, TextCallout, CodeBlock, Tag, TagBlock, Steps. */
	void RegisterContentViews(FAshlarComponentRegistry& Registry);
	/** Image, ImageBlock, ImageGallery. */
	void RegisterMediaViews(FAshlarComponentRegistry& Registry);
	/** The nine charts and their data (Series, Slice, ScatterSeries, Point). */
	void RegisterChartViews(FAshlarComponentRegistry& Registry);
	/** Table and Col. */
	void RegisterTableViews(FAshlarComponentRegistry& Registry);
	/** Form, FormControl and the field components with their items. */
	void RegisterFormViews(FAshlarComponentRegistry& Registry);
	/** Button, ListBlock, FollowUpBlock and their items. */
	void RegisterActionViews(FAshlarComponentRegistry& Registry);
	/** Tabs, Accordion, SectionBlock, Carousel, Modal and their items. */
	void RegisterDisclosureViews(FAshlarComponentRegistry& Registry);
	/** Text, BoldText, Icon, IconButton, IconText, ImageText(Large), InlineHeader, metric indicators, EntityList. */
	void RegisterBlockViews(FAshlarComponentRegistry& Registry);
	/** The five card blocks and their items. */
	void RegisterCardBlockViews(FAshlarComponentRegistry& Registry);
	/** Chips, OptionCards and EditableTable. */
	void RegisterSelectionViews(FAshlarComponentRegistry& Registry);

	/** The view for a component the registry does not know: a diagnostic chip. */
	TSharedRef<IAshlarComponentView> MakeUnknownView();
}
