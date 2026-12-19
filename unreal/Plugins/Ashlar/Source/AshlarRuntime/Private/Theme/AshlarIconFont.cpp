#include "Theme/AshlarIconFont.h"

#include "Dom/JsonObject.h"
#include "Fonts/CompositeFont.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Theme/AshlarStyle.h"
#include "Algo/Sort.h"

#include <algorithm>

namespace
{
	struct FIconFontData
	{
		TMap<FString, uint32> CodePoints;
		TSharedPtr<const FCompositeFont> Font;
	};

	const FIconFontData& Data()
	{
		static FIconFontData Loaded = []
		{
			FIconFontData Out;
			const FString Dir = FAshlarStyle::ResourcePath(TEXT("Fonts"));
			FString Json;
			if (FFileHelper::LoadFileToString(Json, *(Dir / TEXT("Lucide-codepoints.json"))))
			{
				TSharedPtr<FJsonObject> Object;
				if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) && Object.IsValid())
				{
					for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Object->Values)
					{
						Out.CodePoints.Add(Entry.Key, static_cast<uint32>(Entry.Value->AsNumber()));
					}
				}
			}
			TSharedRef<FStandaloneCompositeFont> Font = MakeShared<FStandaloneCompositeFont>();
			Font->DefaultTypeface.AppendFont(TEXT("Regular"), Dir / TEXT("Lucide.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
			Out.Font = Font;
			return Out;
		}();
		return Loaded;
	}
}

namespace AshlarIconFont
{
	FString Normalize(const FString& Name)
	{
		FString Out;
		Out.Reserve(Name.Len() + 4);
		for (int32 Index = 0; Index < Name.Len(); ++Index)
		{
			const TCHAR C = Name[Index];
			if (C == TEXT('_') || C == TEXT(' ') || C == TEXT('-'))
			{
				if (!Out.IsEmpty() && !Out.EndsWith(TEXT("-")))
				{
					Out.AppendChar(TEXT('-'));
				}
				continue;
			}
			const bool bUpper = FChar::IsUpper(C);
			const bool bDigit = FChar::IsDigit(C);
			const TCHAR Previous = Index > 0 ? Name[Index - 1] : TEXT('\0');
			const bool bBoundary = Index > 0 && !Out.EndsWith(TEXT("-"))
				&& ((bUpper && (FChar::IsLower(Previous) || FChar::IsDigit(Previous)))
					|| (bDigit && FChar::IsAlpha(Previous)));
			if (bBoundary)
			{
				Out.AppendChar(TEXT('-'));
			}
			Out.AppendChar(FChar::ToLower(C));
		}
		return Out;
	}

	TOptional<uint32> Find(const FString& Name)
	{
		const TMap<FString, uint32>& CodePoints = Data().CodePoints;
		if (const uint32* Exact = CodePoints.Find(Name))
		{
			return *Exact;
		}
		if (const uint32* Normalized = CodePoints.Find(Normalize(Name)))
		{
			return *Normalized;
		}
		return {};
	}

	FString Resolve(const FString& Name, const FString& Category)
	{
		const TMap<FString, uint32>& CodePoints = Data().CodePoints;
		if (CodePoints.Contains(Name))
		{
			return Name;
		}
		const FString Kebab = Normalize(Name);
		if (CodePoints.Contains(Kebab))
		{
			return Kebab;
		}
		TArray<FString> Words;
		Kebab.ParseIntoArray(Words, TEXT("-"));
		if (Words.Num() >= 2 && Words.Num() <= 4)
		{
			// Another order of the same words.
			Words.Sort();
			do
			{
				const FString Candidate = FString::Join(Words, TEXT("-"));
				if (CodePoints.Contains(Candidate))
				{
					return Candidate;
				}
			}
			while (std::next_permutation(Words.GetData(), Words.GetData() + Words.Num()));
			Kebab.ParseIntoArray(Words, TEXT("-"));
		}
		for (int32 Count = Words.Num() - 1; Count >= 1; --Count)
		{
			const FString Prefix = FString::Join(TArrayView<const FString>(Words.GetData(), Count), TEXT("-"));
			if (CodePoints.Contains(Prefix))
			{
				return Prefix;
			}
		}
		static const TMap<FString, FString> CategoryFallbacks = {
			{ TEXT("finance"), TEXT("dollar-sign") }, { TEXT("charts"), TEXT("chart-line") }, { TEXT("security"), TEXT("shield") },
			{ TEXT("travel"), TEXT("plane") }, { TEXT("people"), TEXT("users") }, { TEXT("time"), TEXT("clock") },
			{ TEXT("account"), TEXT("user") }, { TEXT("arrows"), TEXT("arrow-right") }, { TEXT("files"), TEXT("file") },
			{ TEXT("mail"), TEXT("mail") }, { TEXT("weather"), TEXT("cloud") }, { TEXT("shopping"), TEXT("shopping-cart") },
			{ TEXT("tools"), TEXT("wrench") }, { TEXT("home"), TEXT("house") }, { TEXT("development"), TEXT("code") },
			{ TEXT("communication"), TEXT("message-square") }, { TEXT("notifications"), TEXT("bell") },
			{ TEXT("navigation"), TEXT("map-pin") }, { TEXT("medical"), TEXT("heart-pulse") }, { TEXT("sports"), TEXT("trophy") },
			{ TEXT("transportation"), TEXT("car") } };
		if (const FString* Fallback = CategoryFallbacks.Find(Category.TrimStartAndEnd().ToLower()))
		{
			return *Fallback;
		}
		return TEXT("circle-dot");
	}

	FString Glyph(const FString& Name)
	{
		TOptional<uint32> CodePoint = Find(Resolve(Name));
		if (!CodePoint.IsSet())
		{
			CodePoint = Find(TEXT("circle-dot"));
		}
		if (!CodePoint.IsSet())
		{
			return FString();
		}
		FString Out;
		Out.AppendChar(static_cast<TCHAR>(CodePoint.GetValue()));
		return Out;
	}

	FSlateFontInfo Font(float SizePx)
	{
		return FSlateFontInfo(Data().Font, FAshlarStyle::PxToFontSize(SizePx), TEXT("Regular"));
	}

	int32 Num()
	{
		return Data().CodePoints.Num();
	}
}
