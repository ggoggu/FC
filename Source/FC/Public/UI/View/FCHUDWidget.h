#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/ViewModel/FCHUDViewModel.h"
#include "FCHUDWidget.generated.h"

class UFCHUDViewModel;
class UFCHandWidget;
class UFCStatusToggleContainerWidget;
class UFCCardPileWidget;
class UButton;

/**
 * UFCHUDWidget
 * 
 * Top-level UMG HUD Widget container.
 * Binds to UFCHUDViewModel and coordinates child widgets (HandWidget, HealthBar, ManaOrb, Deck counters).
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class FC_API UFCHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFCHUDWidget(const FObjectInitializer& ObjectInitializer);

	/** Assigns the HUD presentation ViewModel */
	UFUNCTION(BlueprintCallable, Category = "HUD|ViewModel")
	virtual void SetHUDViewModel(UFCHUDViewModel* InViewModel);

	/** Gets the active HUD presentation ViewModel */
	UFUNCTION(BlueprintPure, Category = "HUD|ViewModel")
	UFCHUDViewModel* GetHUDViewModel() const { return HUDViewModel; }

	/** Gets the child hand widget */
	UFUNCTION(BlueprintPure, Category = "HUD|Widgets")
	UFCHandWidget* GetHandWidget() const { return HandWidget; }

	/** Sets the child hand widget */
	UFUNCTION(BlueprintCallable, Category = "HUD|Widgets")
	void SetHandWidget(UFCHandWidget* InHandWidget) { HandWidget = InHandWidget; }

	/** Gets the child status toggle container widget */
	UFUNCTION(BlueprintPure, Category = "HUD|Widgets")
	UFCStatusToggleContainerWidget* GetStatusToggleContainerWidget() const { return StatusToggleContainerWidget; }

	/** Sets the child status toggle container widget */
	UFUNCTION(BlueprintCallable, Category = "HUD|Widgets")
	void SetStatusToggleContainerWidget(UFCStatusToggleContainerWidget* InWidget) { StatusToggleContainerWidget = InWidget; }

	/** Gets the child pile viewer widget */
	UFUNCTION(BlueprintPure, Category = "HUD|Widgets")
	UFCCardPileWidget* GetCardPileWidget() const { return CardPileWidget; }

	/** Returns true if the Deck/Discard pile viewer modal is currently open */
	UFUNCTION(BlueprintPure, Category = "HUD|Widgets")
	bool IsPileViewerOpen() const;

	/** Updates HUD projectile card aiming overlay coordinates and state (pushed from AFCPlayerController) */
	UFUNCTION(BlueprintCallable, Category = "HUD|CardAim")
	void UpdateCardAimDisplay(const FFCCardAimDisplayData& InAimData);

	/** Clears HUD projectile card aiming overlay immediately */
	UFUNCTION(BlueprintCallable, Category = "HUD|CardAim")
	void ClearCardAimDisplay();

	/** Returns current HUD projectile card aiming display snapshot */
	UFUNCTION(BlueprintPure, Category = "HUD|CardAim")
	const FFCCardAimDisplayData& GetCardAimDisplayData() const { return CardAimDisplayData; }

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

	/** Optional child hand widget (named HandWidget in Blueprint) automatically linked to HUDViewModel's HandViewModel */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|Widgets")
	TObjectPtr<UFCHandWidget> HandWidget;

	/** Optional child status toggle container widget (placed in PlayerInfoContainer in Blueprint) */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|Widgets")
	TObjectPtr<UFCStatusToggleContainerWidget> StatusToggleContainerWidget;

	/** Optional child pile viewer modal widget (named CardPileWidget in Blueprint) */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|Widgets")
	TObjectPtr<UFCCardPileWidget> CardPileWidget;

	/** Optional clickable button wrapping DrawPileContainer (named Btn_DrawPile in Blueprint) */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|Widgets")
	TObjectPtr<UButton> Btn_DrawPile;

	/** Optional clickable button wrapping DiscardPileContainer (named Btn_DiscardPile in Blueprint) */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|Widgets")
	TObjectPtr<UButton> Btn_DiscardPile;

	UFUNCTION()
	void HandleDrawPileButtonClicked();

	UFUNCTION()
	void HandleDiscardPileButtonClicked();

	/** Blueprint hook triggered whenever a new ViewModel is bound */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|Events")
	void OnHUDViewModelAssigned(UFCHUDViewModel* NewViewModel);

	/** Optional custom Blueprint reticle widget (named AimReticleWidget in WBP_HUD) positioned automatically at target */
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional), Category = "HUD|CardAim")
	TObjectPtr<UWidget> AimReticleWidget;

	/** Whether to draw the built-in procedural Slate aiming trajectory line and reticle */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	bool bDrawProceduralAimLines = true;

	/** Aim line/reticle color while character is still rotating toward target */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	FLinearColor AimLineColor = FLinearColor(0.95f, 0.76f, 0.36f, 0.84f);

	/** Aim line/reticle color once character facing is aligned with target direction */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	FLinearColor AimAlignedColor = FLinearColor(1.0f, 0.48f, 0.14f, 0.94f);

	/** Reticle/line highlight color when an attackable enemy target is locked */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	FLinearColor AimLockedColor = FLinearColor(1.0f, 0.20f, 0.08f, 0.96f);

	/** Incandescent gilded core color for arcane trajectory runes and spearhead spine */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	FLinearColor AimCoreColor = FLinearColor(1.0f, 0.93f, 0.66f, 0.98f);

	/** Dark midnight-navy ink outline color matching the dark-fantasy card art contrast */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style")
	FLinearColor AimShadowColor = FLinearColor(0.025f, 0.035f, 0.075f, 0.74f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style", meta = (ClampMin = "1.0"))
	float AimLineThickness = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style", meta = (ClampMin = "4.0"))
	float AimDashLength = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style", meta = (ClampMin = "2.0"))
	float AimDashGap = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style", meta = (ClampMin = "6.0"))
	float AimReticleRadius = 16.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|CardAim|Style", meta = (ClampMin = "8.0"))
	float AimLockBracketSize = 22.0f;

	/** Blueprint hook triggered when projectile card aiming state, lock-on, or alignment changes */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD|CardAim")
	void OnCardAimStateChanged(bool bIsAiming, bool bHasLockedTarget, bool bIsAligned);

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HUD|CardAim")
	FFCCardAimDisplayData CardAimDisplayData;

	UPROPERTY(BlueprintReadOnly, Category = "HUD|ViewModel")
	TObjectPtr<UFCHUDViewModel> HUDViewModel;
};
