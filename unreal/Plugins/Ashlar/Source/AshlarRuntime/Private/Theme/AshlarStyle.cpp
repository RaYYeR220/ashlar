#include "Theme/AshlarStyle.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Theme/AshlarStyleSets.h"

namespace AshlarStyle
{
	struct FTextEntry
	{
		const TCHAR* Name;
		const AshlarTokens::FTextToken* Token;
	};

	// Order matches EAshlarText.
	static const FTextEntry TextEntries[] = {
		{ TEXT("BodyXs"), &AshlarTokens::TextBodyXs },
		{ TEXT("BodyXsHeavy"), &AshlarTokens::TextBodyXsHeavy },
		{ TEXT("BodySm"), &AshlarTokens::TextBodySm },
		{ TEXT("BodySmHeavy"), &AshlarTokens::TextBodySmHeavy },
		{ TEXT("Body"), &AshlarTokens::TextBodyDefault },
		{ TEXT("BodyHeavy"), &AshlarTokens::TextBodyDefaultHeavy },
		{ TEXT("BodyLg"), &AshlarTokens::TextBodyLg },
		{ TEXT("BodyLgHeavy"), &AshlarTokens::TextBodyLgHeavy },
		{ TEXT("HeadingXs"), &AshlarTokens::TextHeadingXs },
		{ TEXT("HeadingSm"), &AshlarTokens::TextHeadingSm },
		{ TEXT("HeadingMd"), &AshlarTokens::TextHeadingMd },
		{ TEXT("HeadingLg"), &AshlarTokens::TextHeadingLg },
		{ TEXT("HeadingXl"), &AshlarTokens::TextHeadingXl },
		{ TEXT("LabelXs"), &AshlarTokens::TextLabelXs },
		{ TEXT("LabelXsHeavy"), &AshlarTokens::TextLabelXsHeavy },
		{ TEXT("LabelSm"), &AshlarTokens::TextLabelSm },
		{ TEXT("LabelSmHeavy"), &AshlarTokens::TextLabelSmHeavy },
		{ TEXT("Label"), &AshlarTokens::TextLabelDefault },
		{ TEXT("LabelHeavy"), &AshlarTokens::TextLabelDefaultHeavy },
		{ TEXT("LabelLg"), &AshlarTokens::TextLabelLg },
		{ TEXT("LabelLgHeavy"), &AshlarTokens::TextLabelLgHeavy },
		{ TEXT("NumbersXs"), &AshlarTokens::TextNumbersXs },
		{ TEXT("NumbersSm"), &AshlarTokens::TextNumbersSm },
		{ TEXT("NumbersSmHeavy"), &AshlarTokens::TextNumbersSmHeavy },
		{ TEXT("Numbers"), &AshlarTokens::TextNumbersDefault },
		{ TEXT("NumbersHeadingSm"), &AshlarTokens::TextNumbersHeadingSm },
		{ TEXT("NumbersHeadingMd"), &AshlarTokens::TextNumbersHeadingMd },
		{ TEXT("CodeSm"), &AshlarTokens::TextCodeSm },
		{ TEXT("Code"), &AshlarTokens::TextCodeDefault },
	};
	static_assert(UE_ARRAY_COUNT(TextEntries) == static_cast<int32>(EAshlarText::Count), "TextEntries must mirror EAshlarText");

	// Inter's natural line height (ascender + descender over units per em). CSS line heights
	// are multiples of the font size, Slate's are multiples of the natural line height.
	static constexpr float InterNaturalLineHeight = 1.2102f;

	struct FState
	{
		TSharedPtr<FSlateStyleSet> Sets[2];
		/** Sets replaced by SetSurfaces: widgets may still point at their styles. */
		TArray<TSharedPtr<FSlateStyleSet>> Retired;
		FAshlarPalette Palettes[2];
		EAshlarTheme Theme = EAshlarTheme::Light;
		FSimpleMulticastDelegate OnThemeChanged;
		TSharedPtr<const FCompositeFont> SansFont;
		TSharedPtr<const FCompositeFont> MonoFont;
	};

	static TUniquePtr<FState> StyleState;

	static FName WeightName(EAshlarWeight Weight)
	{
		switch (Weight)
		{
		case EAshlarWeight::Medium: return TEXT("Medium");
		case EAshlarWeight::SemiBold: return TEXT("SemiBold");
		case EAshlarWeight::Bold: return TEXT("Bold");
		default: return TEXT("Regular");
		}
	}

	/** CSS font weight to the nearest shipped face. OpenUI's "medium" is 560. */
	static EAshlarWeight WeightFromCss(int32 CssWeight)
	{
		if (CssWeight >= 700) return EAshlarWeight::Bold;
		if (CssWeight >= 600) return EAshlarWeight::SemiBold;
		if (CssWeight >= 500) return EAshlarWeight::Medium;
		return EAshlarWeight::Regular;
	}

	static void LoadFonts(FState& S)
	{
		const FString Dir = FAshlarStyle::ResourcePath(TEXT("Fonts"));
		const EFontHinting Hinting = EFontHinting::Default;
		const EFontLoadingPolicy Loading = EFontLoadingPolicy::LazyLoad;

		TSharedRef<FStandaloneCompositeFont> Sans = MakeShared<FStandaloneCompositeFont>();
		Sans->DefaultTypeface
			.AppendFont(TEXT("Regular"), Dir / TEXT("Inter-Regular.ttf"), Hinting, Loading)
			.AppendFont(TEXT("Italic"), Dir / TEXT("Inter-Italic.ttf"), Hinting, Loading)
			.AppendFont(TEXT("Medium"), Dir / TEXT("Inter-Medium.ttf"), Hinting, Loading)
			.AppendFont(TEXT("SemiBold"), Dir / TEXT("Inter-SemiBold.ttf"), Hinting, Loading)
			.AppendFont(TEXT("Bold"), Dir / TEXT("Inter-Bold.ttf"), Hinting, Loading);
		S.SansFont = Sans;

		TSharedRef<FStandaloneCompositeFont> Mono = MakeShared<FStandaloneCompositeFont>();
		const FString MonoFile = Dir / TEXT("JetBrainsMono-Regular.ttf");
		Mono->DefaultTypeface
			.AppendFont(TEXT("Regular"), MonoFile, Hinting, Loading)
			.AppendFont(TEXT("Medium"), MonoFile, Hinting, Loading)
			.AppendFont(TEXT("SemiBold"), MonoFile, Hinting, Loading)
			.AppendFont(TEXT("Bold"), MonoFile, Hinting, Loading);
		S.MonoFont = Mono;
	}
}

using namespace AshlarStyle;

void FAshlarStyle::Initialize()
{
	if (StyleState)
	{
		return;
	}

	StyleState = MakeUnique<FState>();
	StyleState->Palettes[static_cast<int32>(EAshlarTheme::Light)] = AshlarTokens::MakeLight();
	StyleState->Palettes[static_cast<int32>(EAshlarTheme::Dark)] = AshlarTokens::MakeDark();
	LoadFonts(*StyleState);

	for (EAshlarTheme Theme : { EAshlarTheme::Light, EAshlarTheme::Dark })
	{
		TSharedRef<FSlateStyleSet> Set = Create(Theme);
		FSlateStyleRegistry::RegisterSlateStyle(*Set);
		StyleState->Sets[static_cast<int32>(Theme)] = Set;
	}
}

void FAshlarStyle::Shutdown()
{
	if (!StyleState)
	{
		return;
	}
	for (TSharedPtr<FSlateStyleSet>& Set : StyleState->Sets)
	{
		if (Set.IsValid())
		{
			FSlateStyleRegistry::UnRegisterSlateStyle(*Set);
			Set.Reset();
		}
	}
	StyleState->Retired.Reset();
	StyleState.Reset();
}

bool FAshlarStyle::IsInitialized()
{
	return StyleState.IsValid();
}

const ISlateStyle& FAshlarStyle::Get()
{
	return Get(GetTheme());
}

const ISlateStyle& FAshlarStyle::Get(EAshlarTheme Theme)
{
	check(StyleState.IsValid());
	return *StyleState->Sets[static_cast<int32>(Theme)];
}

FName FAshlarStyle::GetStyleSetName()
{
	return Get().GetStyleSetName();
}

EAshlarTheme FAshlarStyle::GetTheme()
{
	return StyleState ? StyleState->Theme : EAshlarTheme::Light;
}

void FAshlarStyle::SetTheme(EAshlarTheme Theme)
{
	if (!StyleState || StyleState->Theme == Theme)
	{
		return;
	}
	StyleState->Theme = Theme;
	StyleState->OnThemeChanged.Broadcast();

	if (FSlateApplication::IsInitialized())
	{
		// Colors are pulled through attributes; cached layouts and invalidation roots still need a nudge.
		FSlateApplication::Get().InvalidateAllWidgets(false);
	}
}

void FAshlarStyle::ToggleTheme()
{
	SetTheme(GetTheme() == EAshlarTheme::Light ? EAshlarTheme::Dark : EAshlarTheme::Light);
}

void FAshlarStyle::SetSurfaces(EAshlarTheme Theme, const TOptional<FAshlarSurfaces>& Surfaces)
{
	if (!StyleState)
	{
		return;
	}
	const int32 Index = static_cast<int32>(Theme);
	FAshlarPalette Palette = Theme == EAshlarTheme::Dark ? AshlarTokens::MakeDark() : AshlarTokens::MakeLight();
	if (Surfaces.IsSet())
	{
		Palette.Background = Surfaces->Background;
		Palette.Foreground = Surfaces->Foreground;
		Palette.PopoverBackground = Surfaces->Popover;
	}
	if (FMemory::Memcmp(&Palette, &StyleState->Palettes[Index], sizeof(FAshlarPalette)) == 0)
	{
		return;
	}
	StyleState->Palettes[Index] = Palette;

	// The set is rebuilt under the same name; the old one is kept alive for the styles it handed out.
	TSharedPtr<FSlateStyleSet>& Set = StyleState->Sets[Index];
	FSlateStyleRegistry::UnRegisterSlateStyle(*Set);
	StyleState->Retired.Add(Set);
	Set = Create(Theme);
	FSlateStyleRegistry::RegisterSlateStyle(*Set);

	if (StyleState->Theme == Theme)
	{
		StyleState->OnThemeChanged.Broadcast();
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().InvalidateAllWidgets(false);
		}
	}
}

FSimpleMulticastDelegate& FAshlarStyle::OnThemeChanged()
{
	check(StyleState.IsValid());
	return StyleState->OnThemeChanged;
}

const FAshlarPalette& FAshlarStyle::Palette()
{
	return Palette(GetTheme());
}

const FAshlarPalette& FAshlarStyle::Palette(EAshlarTheme Theme)
{
	check(StyleState.IsValid());
	return StyleState->Palettes[static_cast<int32>(Theme)];
}

FLinearColor FAshlarStyle::ToLinear(const FColor& Token)
{
	return FLinearColor(Token);
}

FLinearColor FAshlarStyle::Color(FAshlarColorToken Token)
{
	return ToLinear(Palette().*Token);
}

TAttribute<FSlateColor> FAshlarStyle::ColorAttr(FAshlarColorToken Token)
{
	return TAttribute<FSlateColor>::CreateLambda([Token]() { return FSlateColor(FAshlarStyle::Color(Token)); });
}

TAttribute<FLinearColor> FAshlarStyle::LinearColorAttr(FAshlarColorToken Token)
{
	return TAttribute<FLinearColor>::CreateLambda([Token]() { return FAshlarStyle::Color(Token); });
}

const AshlarTokens::FTextToken& FAshlarStyle::TextToken(EAshlarText Style)
{
	const int32 Index = FMath::Clamp(static_cast<int32>(Style), 0, static_cast<int32>(EAshlarText::Count) - 1);
	return *TextEntries[Index].Token;
}

FSlateFontInfo FAshlarStyle::Font(EAshlarWeight Weight, float SizePx, bool bMonospace)
{
	check(StyleState.IsValid());
	FSlateFontInfo Info(bMonospace ? StyleState->MonoFont : StyleState->SansFont, PxToFontSize(SizePx), WeightName(Weight));
	return Info;
}

FSlateFontInfo FAshlarStyle::Font(EAshlarText Style)
{
	const AshlarTokens::FTextToken& Token = TextToken(Style);
	FSlateFontInfo Info = Font(WeightFromCss(Token.Weight), Token.SizePx, Token.bMonospace);
	Info.LetterSpacing = FMath::RoundToInt(Token.LetterSpacingEm * 1000.f);
	return Info;
}

float FAshlarStyle::LineHeightPercentage(EAshlarText Style)
{
	const AshlarTokens::FTextToken& Token = TextToken(Style);
	return Token.bMonospace ? Token.LineHeight / 1.32f : Token.LineHeight / InterNaturalLineHeight;
}

FName FAshlarStyle::TextStyleName(EAshlarText Style)
{
	const int32 Index = FMath::Clamp(static_cast<int32>(Style), 0, static_cast<int32>(EAshlarText::Count) - 1);
	return FName(*FString::Printf(TEXT("Ashlar.Text.%s"), TextEntries[Index].Name));
}

const FTextBlockStyle& FAshlarStyle::Text(EAshlarText Style)
{
	return Get().GetWidgetStyle<FTextBlockStyle>(TextStyleName(Style));
}

const FSlateBrush* FAshlarStyle::Brush(FName Name)
{
	return Get().GetBrush(Name);
}

TAttribute<const FSlateBrush*> FAshlarStyle::BrushAttr(FName Name)
{
	return TAttribute<const FSlateBrush*>::CreateLambda([Name]() { return FAshlarStyle::Brush(Name); });
}

FString FAshlarStyle::ResourcePath(const FString& RelativePath)
{
	static FString ResourcesDir;
	if (ResourcesDir.IsEmpty())
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Ashlar"));
		ResourcesDir = Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Resources") : FPaths::ProjectPluginsDir() / TEXT("Ashlar/Resources");
	}
	return ResourcesDir / RelativePath;
}

TSharedRef<FSlateStyleSet> FAshlarStyle::Create(EAshlarTheme Theme)
{
	const FName SetName = Theme == EAshlarTheme::Light ? TEXT("AshlarLight") : TEXT("AshlarDark");
	TSharedRef<FSlateStyleSet> Set = MakeShared<FSlateStyleSet>(SetName);
	Set->SetContentRoot(ResourcePath(TEXT("")));

	const FAshlarPalette& P = Palette(Theme);

	for (int32 Index = 0; Index < static_cast<int32>(EAshlarText::Count); ++Index)
	{
		const EAshlarText Style = static_cast<EAshlarText>(Index);
		const FTextBlockStyle TextStyle = FTextBlockStyle()
			.SetFont(Font(Style))
			.SetColorAndOpacity(ToLinear(P.TextNeutralPrimary))
			.SetSelectedBackgroundColor(ToLinear(P.HighlightStrong))
			.SetHighlightColor(ToLinear(P.TextNeutralPrimary));
		Set->Set(TextStyleName(Style), TextStyle);
	}

	AshlarStyleSets::RegisterBrushes(*Set, P);
	AshlarStyleSets::RegisterWidgetStyles(*Set, P);
	return Set;
}
