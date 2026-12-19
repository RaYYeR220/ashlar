// Markdown text (react-ui MarkDownRenderer / TextContent) as native rich text.
//
// SetMarkdown() is built for streaming: blocks that did not change keep their widgets, a
// block whose text grew is updated in place, and only the tail is rebuilt when the block
// structure changes. Links are clickable and reported through OnLinkClicked.
#pragma once

#include "CoreMinimal.h"
#include "Markdown/AshlarMarkdown.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;

DECLARE_DELEGATE_OneParam(FOnAshlarLinkClicked, const FString& /*Url*/);

class ASHLARRUNTIME_API SAshlarMarkdown : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarMarkdown) : _BodyStyle(EAshlarText::Body) {}
		SLATE_ARGUMENT(FString, Markdown)
		/** Type style of paragraphs and list items (TextContent sizes: body-sm, body-lg, heavy). */
		SLATE_ARGUMENT(EAshlarText, BodyStyle)
		SLATE_EVENT(FOnAshlarLinkClicked, OnLinkClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMarkdown(const FString& InMarkdown);
	/** Rebuilds the blocks only when the style changes. */
	void SetBodyStyle(EAshlarText InStyle);
	const FString& GetMarkdown() const { return Markdown; }
	const TArray<FAshlarMdBlock>& GetBlocks() const { return Blocks; }
	/** Widgets created since construction; stays flat while text streams into existing blocks. */
	int32 GetBlockWidgetsCreated() const { return BlockWidgetsCreated; }

private:
	struct FBlockWidget
	{
		FAshlarMdBlock Block;
		TSharedPtr<SWidget> Widget;
		TFunction<void(const FAshlarMdBlock&)> Update;
	};

	FBlockWidget MakeBlock(const FAshlarMdBlock& Block);
	/** Rich text markup for inline markdown, with runs sized to the body style. */
	FString RunMarkup(const FString& Inline) const;
	void Rebuild(int32 FirstChanged);
	void HandleLink(const TMap<FString, FString>& LinkData);
	void RefreshTheme();

	static float GapBefore(const FAshlarMdBlock* Previous, const FAshlarMdBlock& Block);

	FString Markdown;
	TArray<FAshlarMdBlock> Blocks;
	TArray<FBlockWidget> BlockWidgets;
	TSharedPtr<SVerticalBox> Container;
	FOnAshlarLinkClicked OnLinkClicked;
	EAshlarText BodyStyle = EAshlarText::Body;
	int32 BlockWidgetsCreated = 0;
};
