// UAshlarWidget: the surface for UMG and Blueprints. Drop it into a widget blueprint, feed it
// the model's text with AppendChunk/EndStream (or SetProgram), and handle OnHostEvent.
#pragma once

#include "CoreMinimal.h"
#include "AshlarTypes.h"
#include "Components/Widget.h"
#include "AshlarWidget.generated.h"

class SAshlarSurface;

UENUM(BlueprintType)
enum class EAshlarWidgetTheme : uint8
{
	Light,
	Dark,
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAshlarHostEventDynamic, const FAshlarHostEvent&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAshlarErrorsDynamic, const TArray<FAshlarError>&, Errors);

UCLASS(meta = (DisplayName = "Ashlar OpenUI Surface"))
class ASHLARRENDERER_API UAshlarWidget : public UWidget
{
	GENERATED_BODY()

public:
	UAshlarWidget(const FObjectInitializer& ObjectInitializer);

	/** Component library the program is written for. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	EAshlarLibrary Library = EAshlarLibrary::Chat;

	/** The Ashlar theme (global: every Ashlar widget follows it). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	EAshlarWidgetTheme Theme = EAshlarWidgetTheme::Light;

	/** Open http(s) links (Markdown links, @OpenUrl) in the system browser. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	bool bAllowLaunchUrl = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	bool bScrollable = true;

	/** Caps the content width (centered); 0 for none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar")
	float MaxContentWidth = 0.f;

	/** A program shown at design time and on construction (optional). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ashlar", meta = (MultiLine = true))
	FString InitialProgram;

	/** An action reached the host: continue_conversation, open_url, or a custom action. */
	UPROPERTY(BlueprintAssignable, Category = "Ashlar")
	FOnAshlarHostEventDynamic OnHostEvent;

	/** The error list changed (empty when errors clear). */
	UPROPERTY(BlueprintAssignable, Category = "Ashlar")
	FOnAshlarErrorsDynamic OnErrors;

	/** The whole response so far; bIsStreaming false finishes it. */
	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void SetProgram(const FString& Text, bool bIsStreaming);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void AppendChunk(const FString& Chunk);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void EndStream();

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void Reset();

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void SetLibrary(EAshlarLibrary InLibrary);

	UFUNCTION(BlueprintCallable, Category = "Ashlar")
	void SetTheme(EAshlarWidgetTheme InTheme);

	UFUNCTION(BlueprintPure, Category = "Ashlar")
	FString GetProgram() const;

	UFUNCTION(BlueprintPure, Category = "Ashlar")
	bool IsStreaming() const;

	/** The Slate surface (null before the widget is built). */
	TSharedPtr<SAshlarSurface> GetSurface() const { return Surface; }

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void ForwardHostEvent(const FAshlarHostEvent& Event);
	void ForwardErrors(const TArray<FAshlarError>& Errors);

	TSharedPtr<SAshlarSurface> Surface;
	/** Text set before the Slate widget exists. */
	FString PendingProgram;
	bool bPendingStreaming = false;
};
