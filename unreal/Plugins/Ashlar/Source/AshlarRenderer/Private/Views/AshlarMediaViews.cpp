// Image, ImageBlock and ImageGallery. Images download through FAshlarImageCache; SetUrl is a
// no-op for an unchanged URL, so streamed updates never restart a download.

#include "Views/AshlarStandardViews.h"
#include "Views/AshlarViewBase.h"

#include "Views/SAshlarPressable.h"
#include "Theme/AshlarStyle.h"
#include "Widgets/AshlarText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SAshlarButton.h"
#include "Widgets/SAshlarImage.h"
#include "Widgets/SAshlarLayout.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	class FAshlarImageView : public FAshlarView
	{
	public:
		/** Image: inline picture. ImageBlock: full-width block, hidden until it has a source. */
		explicit FAshlarImageView(bool bInBlock) : bBlock(bInBlock) {}

	protected:
		virtual TSharedRef<SWidget> Build(FAshlarViewContext&) override
		{
			return SAssignNew(Box, SBox)
				.HAlign(bBlock ? HAlign_Fill : HAlign_Left)
				[
					SAssignNew(Image, SAshlarImage)
					.AspectRatio(bBlock ? 16.f / 9.f : 1.5f)
					.DesiredWidth(bBlock ? 640.f : 320.f)
					.Radius(AshlarTokens::RadiusXl)
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			const FString Source = Props().String("src");
			Image->SetUrl(AshlarViewUtil::StableUrl(Props()));
			Box->SetToolTipText(Props().Text("alt"));
			if (bBlock)
			{
				Box->SetVisibility(Source.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
			}
		}

	private:
		bool bBlock = false;
		TSharedPtr<SBox> Box;
		TSharedPtr<SAshlarImage> Image;
	};

	/**
	 * ImageGallery: a large first image over a row of thumbnails (five shown, "Show all" for the
	 * rest). A click opens the picture with its details on the surface's overlay layer.
	 */
	class FAshlarImageGalleryView : public FAshlarView
	{
	public:
		static constexpr int32 Collapsed = 5;

		virtual void OnRemoved(FAshlarViewContext& Context) override
		{
			Context.SetOverlay(OverlayId, nullptr);
		}

		virtual void GetDetachedWidgets(TArray<TSharedRef<SWidget>>& OutWidgets) const override
		{
			OutWidgets.Add(Preview.ToSharedRef());
		}

	protected:
		struct FPicture
		{
			FString Src;
			FString Alt;
			FString Details;
		};

		virtual TSharedRef<SWidget> Build(FAshlarViewContext& Context) override
		{
			OverlayId = Node.Key() + "#preview";
			SAssignNew(Preview, SAshlarModal)
			.Open(false)
			.Size(EAshlarModalSize::Large)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(PreviewImage, SAshlarImage).AspectRatio(16.f / 10.f).DesiredWidth(720.f).Radius(AshlarTokens::RadiusXl)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, AshlarTokens::SpaceM, 0.f, 0.f)
				[
					SAssignNew(PreviewDetails, SAshlarWrapTextBlock)
					.Font(FAshlarStyle::Font(EAshlarText::BodySm))
					.ColorAndOpacity(FAshlarStyle::ColorAttr(&FAshlarPalette::TextNeutralSecondary))
					.AutoWrapText(true)
				]
			];
			Context.SetOverlay(OverlayId, Preview);

			return SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(Main, SBox)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
				[
					SAssignNew(Thumbs, SAshlarFlex).Direction(EAshlarFlexDirection::Row).Wrap(true).Gap(AshlarTokens::SpaceS)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Left)
				.Padding(0.f, AshlarTokens::SpaceS, 0.f, 0.f)
				[
					SAssignNew(ShowAll, SAshlarButton)
					.Variant(EAshlarButtonVariant::Primary)
					.Size(EAshlarButtonSize::Small)
					.Text(NSLOCTEXT("Ashlar", "ShowAllImages", "Show All"))
					.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarImageGalleryView::ToggleAll))
				];
		}

		virtual void Apply(FAshlarViewContext&) override
		{
			Pictures.Reset();
			int32 Index = 0;
			for (const FAshlarProps& Item : Props().Items("images"))
			{
				++Index;
				Pictures.Add({ Props().IsPartial() ? FString() : Item.String("src"), Item.String("alt", FString::Printf(TEXT("Gallery image %d"), Index)), Item.String("details") });
			}
			Layout();
		}

	private:
		TSharedRef<SAshlarImage> ImageAt(int32 Index, float Aspect)
		{
			while (Images.Num() <= Index)
			{
				Images.Add(SNew(SAshlarImage).Radius(AshlarTokens::RadiusL).DesiredWidth(Images.Num() == 0 ? 640.f : 120.f));
				Tiles.Add(SNew(SAshlarPressable)
					.Radius(AshlarTokens::RadiusL)
					.OnClicked(FSimpleDelegate::CreateSP(this, &FAshlarImageGalleryView::Open, Images.Num() - 1))
					[
						Images.Last()
					]);
			}
			Images[Index]->SetAspectRatio(Aspect);
			Images[Index]->SetUrl(Pictures[Index].Src);
			Images[Index]->SetToolTipText(FText::FromString(Pictures[Index].Alt));
			return Images[Index];
		}

		void Layout()
		{
			const int32 Count = Pictures.Num();
			if (Count == 0)
			{
				Main->SetContent(SNullWidget::NullWidget);
				bMainPlaced = false;
				Thumbs->SetItems({});
				ShowAll->SetVisibility(EVisibility::Collapsed);
				return;
			}
			ImageAt(0, 2.4f);
			if (!bMainPlaced)
			{
				Main->SetContent(Tiles[0]);
				bMainPlaced = true;
			}
			const int32 Shown = bShowAll ? Count : FMath::Min(Count, Collapsed);
			TArray<FAshlarFlexItem> Items;
			for (int32 Index = 1; Index < Shown; ++Index)
			{
				ImageAt(Index, 1.f);
				Items.Add({ SNew(SBox).WidthOverride(120.f)[Tiles[Index]], 0.f });
			}
			Thumbs->SetItems(Items);
			ShowAll->SetVisibility(Count > Collapsed ? EVisibility::Visible : EVisibility::Collapsed);
			ShowAll->SetText(bShowAll ? NSLOCTEXT("Ashlar", "ShowFewerImages", "Show Fewer") : NSLOCTEXT("Ashlar", "ShowAllImages", "Show All"));
		}

		void ToggleAll()
		{
			bShowAll = !bShowAll;
			Layout();
		}

		void Open(int32 Index)
		{
			if (!Pictures.IsValidIndex(Index))
			{
				return;
			}
			PreviewImage->SetUrl(Pictures[Index].Src);
			Preview->SetTitle(FText::FromString(Pictures[Index].Alt));
			PreviewDetails->SetText(FText::FromString(Pictures[Index].Details));
			PreviewDetails->SetVisibility(Pictures[Index].Details.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
			Preview->SetOpen(true);
		}

		std::string OverlayId;
		TArray<FPicture> Pictures;
		TArray<TSharedRef<SAshlarImage>> Images;
		TArray<TSharedRef<SAshlarPressable>> Tiles;
		TSharedPtr<SBox> Main;
		TSharedPtr<SAshlarFlex> Thumbs;
		TSharedPtr<SAshlarButton> ShowAll;
		TSharedPtr<SAshlarModal> Preview;
		TSharedPtr<SAshlarImage> PreviewImage;
		TSharedPtr<STextBlock> PreviewDetails;
		bool bShowAll = false;
		bool bMainPlaced = false;
	};
}

namespace AshlarViews
{
	void RegisterMediaViews(FAshlarComponentRegistry& Registry)
	{
		Registry.Register(TEXT("Image"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarImageView>(false)); });
		Registry.Register(TEXT("ImageBlock"), [] { return StaticCastSharedRef<IAshlarComponentView>(MakeShared<FAshlarImageView>(true)); });
		Registry.Register<FAshlarImageGalleryView>(TEXT("ImageGallery"));
	}
}
