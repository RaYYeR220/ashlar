// Markdown subset used by OpenUI text content: headings, paragraphs, bullet and numbered
// lists (nested by indentation), fenced code, block quotes and rules; inline bold, italic,
// code spans and links. The parser is tolerant of streaming: an unfinished emphasis or link
// at the end of the text stays literal until its closing marker arrives.
#pragma once

#include "CoreMinimal.h"

enum class EAshlarMdBlockType : uint8
{
	Paragraph,
	Heading,
	ListItem,
	Code,
	Quote,
	Rule,
};

struct FAshlarMdBlock
{
	EAshlarMdBlockType Type = EAshlarMdBlockType::Paragraph;
	/** Heading level (1-6), or list nesting depth (0-based). */
	int32 Level = 0;
	bool bOrdered = false;
	/** Number shown for ordered list items. */
	int32 Number = 1;
	/** Inline markdown (paragraph, heading, list item, quote) or raw code. */
	FString Text;
	/** Fence info string for code blocks ("ts", "json"). */
	FString Language;
	/** Code fence not closed yet (still streaming). */
	bool bOpen = false;

	bool operator==(const FAshlarMdBlock& Other) const
	{
		return Type == Other.Type && Level == Other.Level && bOrdered == Other.bOrdered && Number == Other.Number
			&& Text == Other.Text && Language == Other.Language && bOpen == Other.bOpen;
	}
};

namespace AshlarMarkdown
{
	ASHLARRUNTIME_API TArray<FAshlarMdBlock> Parse(const FString& Markdown);

	/**
	 * Inline markdown to Slate rich text markup for the styles registered by FAshlarStyle:
	 * <Ashlar.Markdown.b>, <Ashlar.Markdown.i>, <code> (widget run), <a id="a" href="...">.
	 * Literal '<', '>', '&' and '"' are escaped.
	 */
	ASHLARRUNTIME_API FString ToRichText(const FString& Inline);

	/** Plain text with markers removed (accessibility, copy, tests). */
	ASHLARRUNTIME_API FString ToPlainText(const FString& Inline);
}
