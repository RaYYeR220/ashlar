// Remote images for generated UI: async HTTP download, decode off the game thread with
// IImageWrapper, upload to a transient texture, expose as an FSlateBrush. One download per
// URL; every widget showing the same URL shares the texture.
#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

enum class EAshlarImageState : uint8
{
	Loading,
	Ready,
	Failed,
};

class ASHLARRUNTIME_API FAshlarImageResource : public TSharedFromThis<FAshlarImageResource>
{
public:
	explicit FAshlarImageResource(FString InUrl) : Url(MoveTemp(InUrl)) {}

	const FString& GetUrl() const { return Url; }
	EAshlarImageState GetState() const { return State; }
	const FString& GetError() const { return Error; }
	FIntPoint GetSize() const { return Size; }
	UTexture2D* GetTexture() const { return Texture.Get(); }
	/** Plain image brush; valid once Ready. */
	const FSlateBrush* GetBrush() const { return State == EAshlarImageState::Ready ? &Brush : nullptr; }
	/** Seconds (FSlateApplication time) when it became ready, for fade-ins. */
	double GetReadyTime() const { return ReadyTime; }

	/** Fires on the game thread when the state changes. */
	FSimpleMulticastDelegate OnChanged;

private:
	friend class FAshlarImageCache;

	FString Url;
	EAshlarImageState State = EAshlarImageState::Loading;
	FString Error;
	FIntPoint Size = FIntPoint::ZeroValue;
	TStrongObjectPtr<UTexture2D> Texture;
	FSlateBrush Brush;
	double ReadyTime = 0.0;
};

class ASHLARRUNTIME_API FAshlarImageCache
{
public:
	static FAshlarImageCache& Get();

	/** Returns the shared resource for the URL, starting the download on first request. */
	TSharedRef<FAshlarImageResource> Request(const FString& Url);

	/** Drops every cached image (textures are released when no widget holds them). */
	void Clear();

	int32 Num() const { return Entries.Num(); }

	/** Decodes PNG/JPEG/BMP/... bytes to BGRA8. Thread safe; used by the cache and by tests. */
	static bool Decode(const TArray<uint8>& Bytes, TArray<uint8>& OutBgra, FIntPoint& OutSize, FString& OutError);

	/** Creates a transient texture from BGRA8 pixels. Game thread. */
	static UTexture2D* CreateTexture(const TArray<uint8>& Bgra, const FIntPoint& Size);

	/** Marks a resource ready with already decoded pixels (also used by tests). */
	static void Complete(const TSharedRef<FAshlarImageResource>& Resource, const TArray<uint8>& Bgra, const FIntPoint& Size);
	static void Fail(const TSharedRef<FAshlarImageResource>& Resource, const FString& Error);

private:
	void Download(const TSharedRef<FAshlarImageResource>& Resource);

	TMap<FString, TSharedRef<FAshlarImageResource>> Entries;
};
