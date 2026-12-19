#include "AshlarRegexEngine.h"

#include "AshlarLang.h"
#include "Internationalization/Regex.h"

bool FAshlarRegexEngine::search(std::string_view Pattern, std::string_view Text, bool& bOk)
{
	const FString PatternText = AshlarLang::ToFString(Pattern);

	// FRegexPattern does not report compile errors. A valid pattern P makes "(?:P)|" match the
	// empty string, an invalid one never matches anything: that tells the two apart.
	{
		FRegexMatcher Probe(FRegexPattern(FString::Printf(TEXT("(?:%s)|"), *PatternText)), FString());
		bOk = Probe.FindNext();
	}
	if (!bOk)
	{
		return false;
	}

	FRegexMatcher Matcher(FRegexPattern(PatternText), AshlarLang::ToFString(Text));
	return Matcher.FindNext();
}
