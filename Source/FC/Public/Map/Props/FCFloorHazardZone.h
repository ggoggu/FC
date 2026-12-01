#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "FCFloorHazardZone.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class USoundBase;
class UNiagaraSystem;

UENUM(BlueprintType)
enum class EFCFloorHazardPhase : uint8
{
	Idle		UMETA(DisplayName = "Idle / Safe"),
	Telegraph	UMETA(DisplayName = "Telegraph / Warning"),
	Active		UMETA(DisplayName = "Active / Damaging")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFCFloorHazardPhaseChanged, class AFCFloorHazardZone*, HazardZone, EFCFloorHazardPhase, NewPhase);

/**
 * AFCFloorHazardZone
 *
 * Server-authoritative periodic or persistent floor hazard (spikes / elemental pit).
 * Cycles Idle -> Telegraph -> Active (or stays permanently Active), applying GAS damage
 * and optional Element.* tags to grounded players and mobs inside the zone.
 */
UCLASS(BlueprintType, Blueprintable)
class FC_API AFCFloorHazardZone : public AActor
{
	GENERATED_BODY()

public:
	AFCFloorHazardZone();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "FC|Prop|FloorHazard")
	EFCFloorHazardPhase GetCurrentPhase() const { return CurrentPhase; }

	UFUNCTION(BlueprintPure, Category = "FC|Prop|FloorHazard")
	bool IsHazardActive() const { return CurrentPhase == EFCFloorHazardPhase::Active; }

	/** Enables or hibernates hazard timers and overlap ticks (used by AFCRoomBase to pause empty rooms). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|FloorHazard")
	void SetSimulationEnabled(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "FC|Prop|FloorHazard")
	bool IsSimulationEnabled() const { return bSimulationEnabled; }

	/** Forces a specific hazard phase on the authoritative server (useful for scripted triggers and tests). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|FloorHazard")
	void SetHazardPhase(EFCFloorHazardPhase NewPhase);

	/** Applies hazard damage/element to a specific actor on the server. Returns true if damage was applied. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|FloorHazard")
	bool ApplyHazardToActor(AActor* TargetActor);

	UStaticMeshComponent* GetHazardMeshComponent() const { return HazardMesh; }
	UBoxComponent* GetHazardTriggerComponent() const { return HazardTrigger; }

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Prop|FloorHazard")
	FOnFCFloorHazardPhaseChanged OnHazardPhaseChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnHazardTriggerBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void AdvanceHazardPhase();

	UFUNCTION()
	void HandleDamageTick();

	UFUNCTION()
	virtual void OnRep_CurrentPhase();

	UFUNCTION(BlueprintNativeEvent, Category = "FC|Prop|Cosmetic")
	void OnPlayPhaseCosmetics(EFCFloorHazardPhase NewPhase);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UStaticMeshComponent> HazardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UBoxComponent> HazardTrigger;

	/** If true, skips cycling and remains Active permanently. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard")
	bool bAlwaysActive = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.1"))
	float IdleDuration = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.1"))
	float TelegraphDuration = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.1"))
	float ActiveDuration = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.0"))
	float InitialPhaseDelay = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.0"))
	float DamagePerTick = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard", meta = (ClampMin = "0.1"))
	float DamageTickInterval = 0.5f;

	/** Optional Element.* tag applied on each hazard hit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard")
	FGameplayTag HazardElementTag;

	/** If true, AI mobs walking into the active zone take damage as well. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|FloorHazard")
	bool bAffectMobs = true;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|Audio")
	TObjectPtr<USoundBase> ActivateSound;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|VFX")
	TObjectPtr<UNiagaraSystem> ActivateVFX;

private:
	UPROPERTY(ReplicatedUsing = OnRep_CurrentPhase, BlueprintReadOnly, Category = "FC|Prop|FloorHazard", meta = (AllowPrivateAccess = "true"))
	EFCFloorHazardPhase CurrentPhase = EFCFloorHazardPhase::Idle;

	FTimerHandle PhaseTimerHandle;
	FTimerHandle DamageTickTimerHandle;
	TMap<TWeakObjectPtr<AActor>, double> LastDamageTimeByActor;
	bool bSimulationEnabled = true;
};
