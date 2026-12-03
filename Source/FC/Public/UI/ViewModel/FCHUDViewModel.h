#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Data/Card/FCCardTypes.h"
#include "FCHUDViewModel.generated.h"

class UFCHandViewModel;
class UFCStatusToggleContainerViewModel;
class UFCCardPileViewModel;

/**
 * Client-only HUD presentation payload pushed by AFCPlayerController while aiming a projectile card.
 * Coordinates are in DPI-scaled local widget space (ready for NativePaint and CanvasPanel slots).
 */
USTRUCT(BlueprintType)
struct FC_API FFCCardAimDisplayData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bIsAiming = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bHasLockedTarget = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bIsAligned = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bIsFirstPerson = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bOriginOnScreen = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bForwardEndOnScreen = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bTargetOnScreen = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	FVector2D AimOriginWidgetPos = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	FVector2D ForwardEndWidgetPos = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	FVector2D TargetWidgetPos = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	bool bUseCustomTint = false;

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	FLinearColor PrimaryTint = FLinearColor(1.0f, 0.52f, 0.16f, 0.92f);

	UPROPERTY(BlueprintReadOnly, Category = "FC|HUD|Aim")
	FLinearColor CoreTint = FLinearColor(1.0f, 0.93f, 0.66f, 0.98f);

	/** Resets all fields for reuse without allocating a new struct */
	void ResetForFrame()
	{
		bIsAiming = false;
		bHasLockedTarget = false;
		bIsAligned = false;
		bIsFirstPerson = false;
		bOriginOnScreen = false;
		bForwardEndOnScreen = false;
		bTargetOnScreen = false;
		AimOriginWidgetPos = FVector2D::ZeroVector;
		ForwardEndWidgetPos = FVector2D::ZeroVector;
		TargetWidgetPos = FVector2D::ZeroVector;
		bUseCustomTint = false;
		PrimaryTint = FLinearColor(1.0f, 0.52f, 0.16f, 0.92f);
		CoreTint = FLinearColor(1.0f, 0.93f, 0.66f, 0.98f);
	}
};

/**
 * UFCHUDViewModel
 * 
 * Top-level HUD presentation ViewModel holding player stats (Health, Mana),
 * pile counters, and child HandViewModel.
 */
UCLASS(BlueprintType)
class FC_API UFCHUDViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	// --- Player Attributes ---
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 CurrentHealth = 100;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 MaxHealth = 100;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 CurrentMana = 3;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 MaxMana = 3;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 CurrentShield = 0;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Player")
	int32 MaxShield = 100;

	// --- Deck / Combat State ---
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Deck")
	int32 DrawPileCount = 0;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Deck")
	int32 DiscardPileCount = 0;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Deck")
	int32 ExhaustPileCount = 0;

	// --- Turn Cycle State ---
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Cycle")
	float CycleInterval = 30.0f;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Cycle")
	float CycleRemainingTime = 30.0f;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Cycle")
	float CycleProgress = 0.0f;

	// --- Projectile Card Aim State ---
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Aim")
	bool bIsAimingProjectileCard = false;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Aim")
	bool bHasLockedAimTarget = false;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Aim")
	bool bIsAimAligned = false;

	// --- Sub-ViewModel ---
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Hand")
	TObjectPtr<UFCHandViewModel> HandViewModel;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Status")
	TObjectPtr<UFCStatusToggleContainerViewModel> StatusContainerViewModel;

	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "FC|HUD|Pile")
	TObjectPtr<UFCCardPileViewModel> PileViewerViewModel;

public:
	UFCHandViewModel* GetOrCreateHandViewModel();
	UFCStatusToggleContainerViewModel* GetOrCreateStatusContainerViewModel();
	UFCCardPileViewModel* GetOrCreatePileViewerViewModel();

	UFUNCTION(BlueprintCallable, Category = "FC|HUD|Pile")
	void TogglePileViewer(EFCCardZone InZone);

	UFUNCTION(BlueprintCallable, Category = "FC|HUD|Pile")
	void ClosePileViewer();

	UFUNCTION(BlueprintPure, Category = "FC|HUD|Pile")
	bool IsPileViewerOpen() const;

	// Setters utilizing UE_MVVM_SET_PROPERTY_VALUE
	void SetCurrentHealth(int32 InHealth);
	void SetMaxHealth(int32 InMaxHealth);
	void SetCurrentMana(int32 InMana);
	void SetMaxMana(int32 InMaxMana);
	void SetCurrentShield(int32 InShield);
	void SetMaxShield(int32 InMaxShield);

	void SetDrawPileCount(int32 InCount) { UE_MVVM_SET_PROPERTY_VALUE(DrawPileCount, InCount); }
	void SetDiscardPileCount(int32 InCount) { UE_MVVM_SET_PROPERTY_VALUE(DiscardPileCount, InCount); }
	void SetExhaustPileCount(int32 InCount) { UE_MVVM_SET_PROPERTY_VALUE(ExhaustPileCount, InCount); }

	void SetCycleInterval(float InInterval) { UE_MVVM_SET_PROPERTY_VALUE(CycleInterval, InInterval); }
	void SetCycleRemainingTime(float InRemainingTime);
	void SetCycleProgress(float InProgress) { UE_MVVM_SET_PROPERTY_VALUE(CycleProgress, InProgress); }

	void SetCardAimState(bool bInAiming, bool bInLockedTarget, bool bInAligned)
	{
		UE_MVVM_SET_PROPERTY_VALUE(bIsAimingProjectileCard, bInAiming);
		UE_MVVM_SET_PROPERTY_VALUE(bHasLockedAimTarget, bInLockedTarget);
		UE_MVVM_SET_PROPERTY_VALUE(bIsAimAligned, bInAligned);
	}

	// --- Computed FieldNotify Getters ---
	UFUNCTION(BlueprintPure, FieldNotify)
	float GetHealthPercent() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	float GetManaPercent() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	float GetShieldPercent() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	FText GetHealthDisplayText() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	FText GetManaDisplayText() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	FText GetShieldDisplayText() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	bool HasShield() const;

	UFUNCTION(BlueprintPure, FieldNotify)
	FText GetCycleRemainingDisplayText() const;
};
