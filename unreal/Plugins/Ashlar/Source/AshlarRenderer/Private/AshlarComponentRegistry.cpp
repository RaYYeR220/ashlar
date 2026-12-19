#include "AshlarComponentRegistry.h"

#include "AshlarLang.h"
#include "Views/AshlarStandardViews.h"

TSharedRef<FAshlarComponentRegistry> FAshlarComponentRegistry::CreateStandard()
{
	TSharedRef<FAshlarComponentRegistry> Registry = MakeShared<FAshlarComponentRegistry>();
	AshlarViews::RegisterLayoutViews(*Registry);
	AshlarViews::RegisterContentViews(*Registry);
	AshlarViews::RegisterMediaViews(*Registry);
	AshlarViews::RegisterChartViews(*Registry);
	AshlarViews::RegisterTableViews(*Registry);
	AshlarViews::RegisterFormViews(*Registry);
	AshlarViews::RegisterActionViews(*Registry);
	AshlarViews::RegisterDisclosureViews(*Registry);
	AshlarViews::RegisterBlockViews(*Registry);
	AshlarViews::RegisterCardBlockViews(*Registry);
	AshlarViews::RegisterSelectionViews(*Registry);
	return Registry;
}

void FAshlarComponentRegistry::Register(const FString& Type, FAshlarViewFactory Factory)
{
	FAshlarComponentEntry& Entry = Entries[AshlarLang::ToUtf8(Type)];
	Entry.Kind = EAshlarViewKind::Widget;
	Entry.Factory = MoveTemp(Factory);
}

void FAshlarComponentRegistry::RegisterData(const FString& Type)
{
	FAshlarComponentEntry& Entry = Entries[AshlarLang::ToUtf8(Type)];
	Entry.Kind = EAshlarViewKind::Data;
	Entry.Factory = nullptr;
}

void FAshlarComponentRegistry::Unregister(const FString& Type)
{
	Entries.erase(AshlarLang::ToUtf8(Type));
}

const FAshlarComponentEntry* FAshlarComponentRegistry::Find(std::string_view Type) const
{
	const auto It = Entries.find(Type);
	return It == Entries.end() ? nullptr : &It->second;
}

bool FAshlarComponentRegistry::IsData(std::string_view Type) const
{
	const FAshlarComponentEntry* Entry = Find(Type);
	return Entry && Entry->Kind == EAshlarViewKind::Data;
}

TArray<FString> FAshlarComponentRegistry::GetTypes() const
{
	TArray<FString> Types;
	Types.Reserve(static_cast<int32>(Entries.size()));
	for (const auto& [Name, Entry] : Entries)
	{
		Types.Add(AshlarLang::ToFString(Name));
	}
	Types.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	return Types;
}

TArray<FString> FAshlarComponentRegistry::MissingFrom(const ashlar::Library& Library) const
{
	TArray<FString> Missing;
	for (const ashlar::ComponentDef& Component : Library.components())
	{
		if (!Find(Component.name))
		{
			Missing.Add(AshlarLang::ToFString(Component.name));
		}
	}
	return Missing;
}
