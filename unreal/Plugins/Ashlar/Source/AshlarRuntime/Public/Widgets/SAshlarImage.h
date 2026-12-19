// Image (image.scss): rounded, hairline-bordered picture with cover/contain fit. While the
// download runs it shows a skeleton pulse with a soft sweep; on failure, a quiet error state.
#pragma once

#include "CoreMinimal.h"
#include "Image/AshlarImageCache.h"
#include "Widgets/SLeafWidget.h"

enum class EAshlarImageFit : uint8
{
	Cover,
	Contain,
};

class ASHLARRUNTIME_API SAshlarImage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshlarImage)
		: _AspectRatio(1.5f)
		, _Fit(EAshlarImageFit::Cover)
		, _Radius(8.f)
		, _DesiredWidth(320.f)
	{}
		/** Empty: stays in the loading state (a stream that has not delivered the URL yet). */
		SLATE_ARGUMENT(FString, Url)
		/** Width / height; react-ui default 3:2. */
		SLATE_ARGUMENT(float, AspectRatio)
		SLATE_ARGUMENT(EAshlarImageFit, Fit)
		SLATE_ARGUMENT(float, Radius)
		SLATE_ARGUMENT(float, DesiredWidth)
		SLATE_ARGUMENT(FText, AltText)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SAshlarImage() override;

	/** No-op when the URL is unchanged, so streamed updates never restart the download. */
	void SetUrl(const FString& InUrl);
	void SetFit(EAshlarImageFit InFit) { Fit = InFit; }
	void SetAspectRatio(float InAspectRatio);
	EAshlarImageState GetState() const;

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void Unbind();

	FString Url;
	TSharedPtr<FAshlarImageResource> Resource;
	FDelegateHandle ChangedHandle;
	float AspectRatio = 1.5f;
	EAshlarImageFit Fit = EAshlarImageFit::Cover;
	float Radius = 8.f;
	float DesiredWidth = 320.f;
	FText AltText;
};
