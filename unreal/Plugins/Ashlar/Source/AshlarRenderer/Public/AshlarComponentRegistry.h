// Component name -> view factory. The standard registry covers every component of OpenUI's two
// standard libraries (openui-chat and openui-playground); hosts add their own components (for
// libraries built with ashlar::LibraryBuilder) or replace a standard view.
#pragma once

#include "CoreMinimal.h"
#include "AshlarComponentView.h"

#include <ashlar/library.h>

#include <string>
#include <string_view>

using FAshlarViewFactory = TFunction<TSharedRef<IAshlarComponentView>()>;

struct FAshlarComponentEntry
{
	EAshlarViewKind Kind = EAshlarViewKind::Widget;
	/** Null for data components. */
	FAshlarViewFactory Factory;
};

class ASHLARRENDERER_API FAshlarComponentRegistry
{
public:
	/** An empty registry. */
	FAshlarComponentRegistry() = default;

	/** Every component of openui-chat and openui-playground. */
	static TSharedRef<FAshlarComponentRegistry> CreateStandard();

	/** Registers (or replaces) the view of a component. Names are case-sensitive, as in the language. */
	void Register(const FString& Type, FAshlarViewFactory Factory);

	template <typename TView>
	void Register(const FString& Type)
	{
		Register(Type, [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<TView>()); });
	}

	/** A component with no widget of its own, read by its parent (like Series or SelectItem). */
	void RegisterData(const FString& Type);

	void Unregister(const FString& Type);

	const FAshlarComponentEntry* Find(std::string_view Type) const;
	bool IsData(std::string_view Type) const;
	bool Contains(std::string_view Type) const { return Find(Type) != nullptr; }

	/** Registered names, sorted. */
	TArray<FString> GetTypes() const;

	/** Components of `Library` this registry has no entry for (shown as diagnostic chips). */
	TArray<FString> MissingFrom(const ashlar::Library& Library) const;

private:
	ashlar::StringMap<FAshlarComponentEntry> Entries;
};
