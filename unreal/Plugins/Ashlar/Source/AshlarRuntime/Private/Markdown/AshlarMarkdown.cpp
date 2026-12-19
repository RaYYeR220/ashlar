#include "Markdown/AshlarMarkdown.h"

namespace AshlarMarkdownImpl
{
	static int32 LeadingSpaces(const FString& Line)
	{
		int32 Count = 0;
		for (const TCHAR Ch : Line)
		{
			if (Ch == TEXT(' ')) ++Count;
			else if (Ch == TEXT('\t')) Count += 4;
			else break;
		}
		return Count;
	}

	static bool IsRule(const FString& Trimmed)
	{
		if (Trimmed.Len() < 3)
		{
			return false;
		}
		const TCHAR Mark = Trimmed[0];
		if (Mark != TEXT('-') && Mark != TEXT('*') && Mark != TEXT('_'))
		{
			return false;
		}
		int32 Marks = 0;
		for (const TCHAR Ch : Trimmed)
		{
			if (Ch == Mark) ++Marks;
			else if (Ch != TEXT(' ')) return false;
		}
		return Marks >= 3;
	}

	/** "- item", "* item", "+ item" or "12. item" / "3) item". */
	static bool ParseListMarker(const FString& Trimmed, bool& bOrdered, int32& Number, FString& Rest)
	{
		if (Trimmed.Len() >= 2 && (Trimmed[0] == TEXT('-') || Trimmed[0] == TEXT('*') || Trimmed[0] == TEXT('+')) && Trimmed[1] == TEXT(' '))
		{
			bOrdered = false;
			Rest = Trimmed.Mid(2).TrimStart();
			return true;
		}
		int32 Digits = 0;
		while (Digits < Trimmed.Len() && Digits < 9 && FChar::IsDigit(Trimmed[Digits]))
		{
			++Digits;
		}
		if (Digits > 0 && Digits + 1 < Trimmed.Len() && (Trimmed[Digits] == TEXT('.') || Trimmed[Digits] == TEXT(')')) && Trimmed[Digits + 1] == TEXT(' '))
		{
			bOrdered = true;
			Number = FCString::Atoi(*Trimmed.Left(Digits));
			Rest = Trimmed.Mid(Digits + 2).TrimStart();
			return true;
		}
		return false;
	}

	static void Escape(FString& Out, TCHAR Ch)
	{
		switch (Ch)
		{
		case TEXT('<'): Out += TEXT("&lt;"); break;
		case TEXT('>'): Out += TEXT("&gt;"); break;
		case TEXT('&'): Out += TEXT("&amp;"); break;
		case TEXT('"'): Out += TEXT("&quot;"); break;
		default: Out.AppendChar(Ch); break;
		}
	}

	static void EscapeAll(FString& Out, const FString& Text)
	{
		for (const TCHAR Ch : Text)
		{
			Escape(Out, Ch);
		}
	}

	/** Index of the closing delimiter at or after From, or INDEX_NONE. Emphasis cannot be empty. */
	static int32 FindClosing(const FString& Text, int32 From, const FString& Delimiter)
	{
		const int32 Found = Text.Find(Delimiter, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
		return Found > From ? Found : INDEX_NONE;
	}

	enum class EMode { Rich, Plain };

	static FString Convert(const FString& Text, EMode Mode)
	{
		FString Out;
		Out.Reserve(Text.Len() + 16);
		int32 I = 0;
		const int32 Len = Text.Len();
		while (I < Len)
		{
			const TCHAR Ch = Text[I];

			// Backslash escapes.
			if (Ch == TEXT('\\') && I + 1 < Len && FCString::Strchr(TEXT("\\`*_[]()#+-.!<>"), Text[I + 1]))
			{
				Mode == EMode::Rich ? Escape(Out, Text[I + 1]) : (void)Out.AppendChar(Text[I + 1]);
				I += 2;
				continue;
			}

			// Code span.
			if (Ch == TEXT('`'))
			{
				const int32 Close = FindClosing(Text, I + 1, TEXT("`"));
				if (Close != INDEX_NONE)
				{
					const FString Code = Text.Mid(I + 1, Close - I - 1);
					if (Mode == EMode::Rich)
					{
						Out += TEXT("<code>");
						EscapeAll(Out, Code);
						Out += TEXT("</>");
					}
					else
					{
						Out += Code;
					}
					I = Close + 1;
					continue;
				}
			}

			// Bold: **text** or __text__.
			if ((Ch == TEXT('*') || Ch == TEXT('_')) && I + 1 < Len && Text[I + 1] == Ch)
			{
				const FString Delimiter = FString::ChrN(2, Ch);
				const int32 Close = FindClosing(Text, I + 2, Delimiter);
				if (Close != INDEX_NONE)
				{
					// Nested emphasis inside bold is flattened to plain bold text.
					const FString Inner = Convert(Text.Mid(I + 2, Close - I - 2), EMode::Plain);
					if (Mode == EMode::Rich)
					{
						Out += TEXT("<Ashlar.Markdown.b>");
						EscapeAll(Out, Inner);
						Out += TEXT("</>");
					}
					else
					{
						Out += Inner;
					}
					I = Close + 2;
					continue;
				}
			}

			// Italic: *text* or _text_ (underscore only at word boundaries).
			if ((Ch == TEXT('*') || Ch == TEXT('_')) && I + 1 < Len && !FChar::IsWhitespace(Text[I + 1]))
			{
				const bool bWordStart = Ch == TEXT('*') || I == 0 || !FChar::IsAlnum(Text[I - 1]);
				const int32 Close = bWordStart ? FindClosing(Text, I + 1, FString::ChrN(1, Ch)) : INDEX_NONE;
				if (Close != INDEX_NONE && !FChar::IsWhitespace(Text[Close - 1]))
				{
					const FString Inner = Convert(Text.Mid(I + 1, Close - I - 1), EMode::Plain);
					if (Mode == EMode::Rich)
					{
						Out += TEXT("<Ashlar.Markdown.i>");
						EscapeAll(Out, Inner);
						Out += TEXT("</>");
					}
					else
					{
						Out += Inner;
					}
					I = Close + 1;
					continue;
				}
			}

			// Link: [label](url)
			if (Ch == TEXT('['))
			{
				const int32 LabelEnd = FindClosing(Text, I + 1, TEXT("]"));
				if (LabelEnd != INDEX_NONE && LabelEnd + 1 < Len && Text[LabelEnd + 1] == TEXT('('))
				{
					const int32 UrlEnd = Text.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, LabelEnd + 2);
					if (UrlEnd != INDEX_NONE)
					{
						const FString Label = Convert(Text.Mid(I + 1, LabelEnd - I - 1), EMode::Plain);
						const FString Url = Text.Mid(LabelEnd + 2, UrlEnd - LabelEnd - 2).TrimStartAndEnd();
						if (Mode == EMode::Rich)
						{
							Out += TEXT("<a id=\"a\" style=\"Ashlar.Markdown.Hyperlink\" href=\"");
							EscapeAll(Out, Url);
							Out += TEXT("\">");
							EscapeAll(Out, Label);
							Out += TEXT("</>");
						}
						else
						{
							Out += Label;
						}
						I = UrlEnd + 1;
						continue;
					}
				}
			}

			Mode == EMode::Rich ? Escape(Out, Ch) : (void)Out.AppendChar(Ch);
			++I;
		}
		return Out;
	}
}

namespace AshlarMarkdown
{
	using namespace AshlarMarkdownImpl;

	TArray<FAshlarMdBlock> Parse(const FString& Markdown)
	{
		TArray<FAshlarMdBlock> Blocks;
		TArray<FString> Lines;
		Markdown.Replace(TEXT("\r\n"), TEXT("\n")).ParseIntoArray(Lines, TEXT("\n"), false);

		// Index of the block that the next line may continue (indices survive reallocation).
		int32 Open = INDEX_NONE;
		int32 CodeLines = 0;
		TArray<int32> ListIndents;

		auto Add = [&Blocks, &Open](EAshlarMdBlockType Type, bool bKeepOpen) -> FAshlarMdBlock&
		{
			const int32 Index = Blocks.AddDefaulted();
			Blocks[Index].Type = Type;
			Open = bKeepOpen ? Index : INDEX_NONE;
			return Blocks[Index];
		};

		for (const FString& Line : Lines)
		{
			const FString Trimmed = Line.TrimStartAndEnd();
			FAshlarMdBlock* Current = Blocks.IsValidIndex(Open) ? &Blocks[Open] : nullptr;

			// Inside a fenced code block everything is literal until the closing fence.
			if (Current && Current->Type == EAshlarMdBlockType::Code)
			{
				if (Trimmed.StartsWith(TEXT("```")))
				{
					Current->bOpen = false;
					Open = INDEX_NONE;
				}
				else
				{
					if (CodeLines++ > 0)
					{
						Current->Text += TEXT("\n");
					}
					Current->Text += Line;
				}
				continue;
			}

			if (Trimmed.IsEmpty())
			{
				Open = INDEX_NONE;
				continue;
			}

			if (Trimmed.StartsWith(TEXT("```")))
			{
				FAshlarMdBlock& Code = Add(EAshlarMdBlockType::Code, true);
				Code.Language = Trimmed.Mid(3).TrimStartAndEnd();
				Code.bOpen = true;
				CodeLines = 0;
				continue;
			}

			if (IsRule(Trimmed))
			{
				Add(EAshlarMdBlockType::Rule, false);
				ListIndents.Reset();
				continue;
			}

			if (Trimmed.StartsWith(TEXT("#")))
			{
				int32 Level = 0;
				while (Level < Trimmed.Len() && Trimmed[Level] == TEXT('#'))
				{
					++Level;
				}
				if (Level <= 6 && (Level == Trimmed.Len() || Trimmed[Level] == TEXT(' ')))
				{
					FAshlarMdBlock& Heading = Add(EAshlarMdBlockType::Heading, false);
					Heading.Level = Level;
					Heading.Text = Trimmed.Mid(Level).TrimStartAndEnd();
					ListIndents.Reset();
					continue;
				}
			}

			if (Trimmed.StartsWith(TEXT(">")))
			{
				const FString Quote = Trimmed.Mid(1).TrimStart();
				if (Current && Current->Type == EAshlarMdBlockType::Quote)
				{
					Current->Text += TEXT(" ") + Quote;
				}
				else
				{
					Add(EAshlarMdBlockType::Quote, true).Text = Quote;
				}
				continue;
			}

			bool bOrdered = false;
			int32 Number = 1;
			FString Rest;
			if (ParseListMarker(Trimmed, bOrdered, Number, Rest))
			{
				// Depth from indentation relative to the enclosing items.
				const int32 Indent = LeadingSpaces(Line);
				while (ListIndents.Num() > 0 && Indent < ListIndents.Last())
				{
					ListIndents.Pop();
				}
				if (ListIndents.Num() == 0 || Indent > ListIndents.Last() + 1)
				{
					ListIndents.Add(Indent);
				}
				FAshlarMdBlock& Item = Add(EAshlarMdBlockType::ListItem, true);
				Item.bOrdered = bOrdered;
				Item.Number = Number;
				Item.Level = ListIndents.Num() - 1;
				Item.Text = Rest;
				continue;
			}

			// Lazy continuation of the open paragraph, list item or quote.
			if (Current && (Current->Type == EAshlarMdBlockType::Paragraph || Current->Type == EAshlarMdBlockType::ListItem || Current->Type == EAshlarMdBlockType::Quote))
			{
				Current->Text += TEXT(" ") + Trimmed;
				continue;
			}

			ListIndents.Reset();
			Add(EAshlarMdBlockType::Paragraph, true).Text = Trimmed;
		}
		return Blocks;
	}

	FString ToRichText(const FString& Inline)
	{
		return Convert(Inline, EMode::Rich);
	}

	FString ToPlainText(const FString& Inline)
	{
		return Convert(Inline, EMode::Plain);
	}
}
