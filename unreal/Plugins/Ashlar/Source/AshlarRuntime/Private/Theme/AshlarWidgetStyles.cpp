#include "Theme/AshlarWidgetStyles.h"

namespace AshlarWidgetStyles
{
	static FLinearColor L(const FColor& C) { return FAshlarStyle::ToLinear(C); }
	static const FLinearColor Clear(0.f, 0.f, 0.f, 0.f);

	FAshlarButtonColors ButtonColors(const FAshlarPalette& P, EAshlarButtonVariant Variant, bool bDestructive, EAshlarControlState State)
	{
		using S = EAshlarControlState;
		FAshlarButtonColors C;

		if (!bDestructive)
		{
			switch (Variant)
			{
			case EAshlarButtonVariant::Primary:
				// button.scss .primary
				C.Text = L(P.TextAccentPrimary);
				C.Border = L(P.BorderAccent);
				C.Background = L(State == S::Hovered ? P.InteractiveAccentHover
					: State == S::Pressed ? P.InteractiveAccentPressed
					: State == S::Disabled ? P.InteractiveAccentDisabled
					: P.InteractiveAccentDefault);
				C.bShadow = State == S::Normal || State == S::Pressed;
				break;
			case EAshlarButtonVariant::Secondary:
				C.Text = L(State == S::Disabled ? P.TextNeutralTertiary : P.TextNeutralPrimary);
				C.Border = L(P.BorderInteractive);
				C.Background = (State == S::Hovered || State == S::Pressed) ? L(P.Highlight) : Clear;
				C.bShadow = State == S::Normal || State == S::Pressed;
				break;
			case EAshlarButtonVariant::Tertiary:
				C.Text = L(State == S::Disabled ? P.TextNeutralTertiary : P.TextNeutralPrimary);
				C.Border = State == S::Pressed ? L(P.BorderInteractive) : State == S::Disabled ? L(P.BorderDefault) : Clear;
				C.Background = (State == S::Hovered || State == S::Pressed) ? L(P.Highlight) : Clear;
				break;
			}
			return C;
		}

		switch (Variant)
		{
		case EAshlarButtonVariant::Primary:
			C.Text = L(P.TextDangerInvertedPrimary);
			C.Border = L(P.BorderAccent);
			C.Background = L(State == S::Hovered ? P.InteractiveDestructiveAccentHover
				: State == S::Pressed ? P.InteractiveDestructiveAccentPressed
				: State == S::Disabled ? P.InteractiveDestructiveAccentDisabled
				: P.InteractiveDestructiveAccentDefault);
			break;
		case EAshlarButtonVariant::Secondary:
			C.Text = L(State == S::Disabled ? P.TextDangerTertiary : P.TextDangerPrimary);
			C.Border = L(P.BorderDanger);
			C.Background = L((State == S::Hovered || State == S::Pressed) ? P.InteractiveDestructiveHover
				: State == S::Disabled ? P.InteractiveDestructiveDisabled
				: P.InteractiveDestructiveDefault);
			break;
		case EAshlarButtonVariant::Tertiary:
			C.Text = L(State == S::Disabled ? P.TextDangerTertiary : P.TextDangerPrimary);
			C.Border = State == S::Pressed ? L(P.BorderDanger) : Clear;
			C.Background = (State == S::Hovered || State == S::Pressed) ? L(P.InteractiveDestructiveHover) : Clear;
			break;
		}
		return C;
	}

	FAshlarButtonMetrics ButtonMetrics(EAshlarButtonSize Size)
	{
		using namespace AshlarTokens;
		switch (Size)
		{
		case EAshlarButtonSize::ExtraSmall: return { 28.f, RadiusS, FMargin(SpaceS, 0.f), EAshlarText::LabelSm };
		case EAshlarButtonSize::Small: return { 32.f, RadiusS + 1.f, FMargin(SpaceSM, 0.f), EAshlarText::LabelSm };
		case EAshlarButtonSize::Large: return { 40.f, RadiusL, FMargin(SpaceM, 0.f), EAshlarText::Label };
		default: return { 36.f, RadiusM, FMargin(SpaceSM, 0.f), EAshlarText::Label };
		}
	}

	FName ButtonStyleName(EAshlarButtonVariant Variant, bool bDestructive, EAshlarButtonSize Size)
	{
		static const TCHAR* Variants[] = { TEXT("Primary"), TEXT("Secondary"), TEXT("Tertiary") };
		static const TCHAR* Sizes[] = { TEXT("XS"), TEXT("S"), TEXT("M"), TEXT("L") };
		return FName(*FString::Printf(TEXT("Ashlar.Button.%s%s.%s"), Variants[static_cast<int32>(Variant)],
			bDestructive ? TEXT(".Destructive") : TEXT(""), Sizes[static_cast<int32>(Size)]));
	}

	FAshlarFieldMetrics FieldMetrics(EAshlarControlSize Size)
	{
		using namespace AshlarTokens;
		switch (Size)
		{
		case EAshlarControlSize::Small: return { 32.f, RadiusS + 1.f, FMargin(SpaceS, 0.f) };
		case EAshlarControlSize::Large: return { 40.f, RadiusL, FMargin(SpaceM, 0.f) };
		default: return { 36.f, RadiusM, FMargin(11.f, 0.f) };
		}
	}

	FAshlarToneColors ToneColors(const FAshlarPalette& P, EAshlarTone Tone)
	{
		switch (Tone)
		{
		case EAshlarTone::Info: return { L(P.InfoBackground), L(P.TextInfoPrimary), L(P.BorderInfoEmphasis) };
		case EAshlarTone::Success: return { L(P.SuccessBackground), L(P.TextSuccessPrimary), L(P.BorderSuccessEmphasis) };
		case EAshlarTone::Warning: return { L(P.AlertBackground), L(P.TextAlertPrimary), L(P.BorderAlertEmphasis) };
		case EAshlarTone::Danger: return { L(P.DangerBackground), L(P.TextDangerPrimary), L(P.BorderDangerEmphasis) };
		default: return { L(P.Sunk), L(P.TextNeutralPrimary), L(P.BorderInteractiveSelected) };
		}
	}

	void SurfaceColors(const FAshlarPalette& P, EAshlarSurfaceVariant Variant, FLinearColor& OutFill, FLinearColor& OutBorder)
	{
		switch (Variant)
		{
		case EAshlarSurfaceVariant::Card:
			OutFill = L(P.Foreground);
			OutBorder = L(P.BorderDefault);
			break;
		case EAshlarSurfaceVariant::Sunk:
			OutFill = L(P.HighlightSubtle);
			OutBorder = L(P.BorderDefault);
			break;
		default:
			OutFill = Clear;
			OutBorder = Clear;
			break;
		}
	}
}
