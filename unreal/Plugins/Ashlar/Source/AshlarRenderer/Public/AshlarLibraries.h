// The standard component libraries, read once from Plugins/Ashlar/Resources/Libraries (copies of
// the repository's spec/libraries, staged with packaged builds).
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"

#include <ashlar/library.h>

#include <memory>

namespace AshlarLibraries
{
	/** The library, loaded and cached on first use; null if its spec could not be read. */
	ASHLARRENDERER_API std::shared_ptr<const ashlar::Library> Get(EAshlarLibrary Library);

	/** Path of the library's LibrarySpec JSON. */
	ASHLARRENDERER_API FString SpecPath(EAshlarLibrary Library);

	/** A library from LibrarySpec JSON text (for custom libraries); null on error. */
	ASHLARRENDERER_API std::shared_ptr<const ashlar::Library> FromSpecJson(const FString& Json, FString* OutError = nullptr);
}
