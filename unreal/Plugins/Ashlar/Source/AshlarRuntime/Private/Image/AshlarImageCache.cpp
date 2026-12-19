#include "Image/AshlarImageCache.h"

#include "Async/Async.h"
#include "AshlarRuntimeModule.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HttpModule.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Modules/ModuleManager.h"
#include "TextureResource.h"

namespace AshlarImage
{
	/** Larger images are refused rather than decoded (generated UIs link thumbnails, not posters). */
	static constexpr int32 MaxDimension = 4096;
	static constexpr int32 MaxBytes = 16 * 1024 * 1024;
}

FAshlarImageCache& FAshlarImageCache::Get()
{
	static FAshlarImageCache Instance;
	return Instance;
}

TSharedRef<FAshlarImageResource> FAshlarImageCache::Request(const FString& Url)
{
	if (const TSharedRef<FAshlarImageResource>* Found = Entries.Find(Url))
	{
		return *Found;
	}
	const TSharedRef<FAshlarImageResource> Resource = MakeShared<FAshlarImageResource>(Url);
	Entries.Add(Url, Resource);
	if (Url.StartsWith(TEXT("http://")) || Url.StartsWith(TEXT("https://")))
	{
		Download(Resource);
	}
	else
	{
		Fail(Resource, TEXT("Unsupported image URL."));
	}
	return Resource;
}

void FAshlarImageCache::Clear()
{
	Entries.Reset();
}

void FAshlarImageCache::Download(const TSharedRef<FAshlarImageResource>& Resource)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
	Http->SetVerb(TEXT("GET"));
	Http->SetURL(Resource->Url);
	Http->SetHeader(TEXT("Accept"), TEXT("image/png, image/jpeg, image/webp;q=0.8, image/*;q=0.5"));
	Http->SetTimeout(30.f);

	const TWeakPtr<FAshlarImageResource> Weak = Resource;
	Http->OnProcessRequestComplete().BindLambda([Weak](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		const TSharedPtr<FAshlarImageResource> Pinned = Weak.Pin();
		if (!Pinned)
		{
			return;
		}
		if (!bConnected || !Response.IsValid())
		{
			Fail(Pinned.ToSharedRef(), TEXT("Could not reach the image host."));
			return;
		}
		if (!EHttpResponseCodes::IsOk(Response->GetResponseCode()))
		{
			Fail(Pinned.ToSharedRef(), FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()));
			return;
		}
		if (Response->GetContent().Num() > AshlarImage::MaxBytes)
		{
			Fail(Pinned.ToSharedRef(), TEXT("Image is too large."));
			return;
		}

		// Decode on a worker, upload on the game thread.
		TArray<uint8> Bytes = Response->GetContent();
		Async(EAsyncExecution::ThreadPool, [Weak, Bytes = MoveTemp(Bytes)]()
		{
			TArray<uint8> Bgra;
			FIntPoint Size;
			FString Error;
			const bool bOk = Decode(Bytes, Bgra, Size, Error);
			AsyncTask(ENamedThreads::GameThread, [Weak, bOk, Bgra = MoveTemp(Bgra), Size, Error]()
			{
				if (const TSharedPtr<FAshlarImageResource> Resource = Weak.Pin())
				{
					bOk ? Complete(Resource.ToSharedRef(), Bgra, Size) : Fail(Resource.ToSharedRef(), Error);
				}
			});
		});
	});
	Http->ProcessRequest();
}

bool FAshlarImageCache::Decode(const TArray<uint8>& Bytes, TArray<uint8>& OutBgra, FIntPoint& OutSize, FString& OutError)
{
	if (Bytes.Num() == 0)
	{
		OutError = TEXT("Empty image.");
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const EImageFormat Format = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num());
	if (Format == EImageFormat::Invalid)
	{
		OutError = TEXT("Unknown image format.");
		return false;
	}
	const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(Format);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
	{
		OutError = TEXT("The image could not be decoded.");
		return false;
	}
	OutSize = FIntPoint(Wrapper->GetWidth(), Wrapper->GetHeight());
	if (OutSize.X <= 0 || OutSize.Y <= 0 || OutSize.X > AshlarImage::MaxDimension || OutSize.Y > AshlarImage::MaxDimension)
	{
		OutError = TEXT("Unsupported image size.");
		return false;
	}
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, OutBgra))
	{
		OutError = TEXT("The image could not be decoded.");
		return false;
	}
	return true;
}

UTexture2D* FAshlarImageCache::CreateTexture(const TArray<uint8>& Bgra, const FIntPoint& Size)
{
	check(IsInGameThread());
	if (Bgra.Num() != Size.X * Size.Y * 4)
	{
		return nullptr;
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(Size.X, Size.Y, PF_B8G8R8A8, NAME_None, Bgra);
	if (Texture)
	{
		// Box-filtered mip chain: thumbnails are drawn far below their source size.
		FTexturePlatformData* Platform = Texture->GetPlatformData();
		TArray<uint8> Level = Bgra;
		FIntPoint LevelSize = Size;
		while (Platform && (LevelSize.X > 1 || LevelSize.Y > 1))
		{
			const FIntPoint Next(FMath::Max(1, LevelSize.X / 2), FMath::Max(1, LevelSize.Y / 2));
			TArray<uint8> Down;
			Down.SetNumUninitialized(Next.X * Next.Y * 4);
			for (int32 Y = 0; Y < Next.Y; ++Y)
			{
				for (int32 X = 0; X < Next.X; ++X)
				{
					const int32 X0 = FMath::Min(X * 2, LevelSize.X - 1), X1 = FMath::Min(X * 2 + 1, LevelSize.X - 1);
					const int32 Y0 = FMath::Min(Y * 2, LevelSize.Y - 1), Y1 = FMath::Min(Y * 2 + 1, LevelSize.Y - 1);
					for (int32 C = 0; C < 4; ++C)
					{
						const int32 Sum = Level[(Y0 * LevelSize.X + X0) * 4 + C] + Level[(Y0 * LevelSize.X + X1) * 4 + C]
							+ Level[(Y1 * LevelSize.X + X0) * 4 + C] + Level[(Y1 * LevelSize.X + X1) * 4 + C];
						Down[(Y * Next.X + X) * 4 + C] = static_cast<uint8>((Sum + 2) / 4);
					}
				}
			}
			FTexture2DMipMap* Mip = new FTexture2DMipMap(Next.X, Next.Y, 1);
			Platform->Mips.Add(Mip);
			Mip->BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Mip->BulkData.Realloc(Down.Num()), Down.GetData(), Down.Num());
			Mip->BulkData.Unlock();
			Level = MoveTemp(Down);
			LevelSize = Next;
		}

		Texture->SRGB = true;
		Texture->Filter = TF_Trilinear;
		Texture->UpdateResource();
	}
	return Texture;
}

void FAshlarImageCache::Complete(const TSharedRef<FAshlarImageResource>& Resource, const TArray<uint8>& Bgra, const FIntPoint& Size)
{
	UTexture2D* Texture = CreateTexture(Bgra, Size);
	if (!Texture)
	{
		Fail(Resource, TEXT("The texture could not be created."));
		return;
	}
	Resource->Texture.Reset(Texture);
	Resource->Size = Size;
	Resource->Brush = FSlateBrush();
	Resource->Brush.SetResourceObject(Texture);
	Resource->Brush.ImageSize = FVector2D(Size);
	Resource->Brush.DrawAs = ESlateBrushDrawType::Image;
	Resource->State = EAshlarImageState::Ready;
	Resource->ReadyTime = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
	Resource->OnChanged.Broadcast();
}

void FAshlarImageCache::Fail(const TSharedRef<FAshlarImageResource>& Resource, const FString& Error)
{
	UE_LOG(LogAshlar, Verbose, TEXT("Image %s failed: %s"), *Resource->Url, *Error);
	Resource->State = EAshlarImageState::Failed;
	Resource->Error = Error;
	Resource->OnChanged.Broadcast();
}
