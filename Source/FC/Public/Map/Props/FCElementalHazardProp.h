#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Map/FCBombDamageable.h"
#include "Combat/Interfaces/FCCombatTargetInterface.h"
#include "Data/FCGameplayTags.h"
#include "FCElementalHazardProp.generated.h"

class UStaticMeshComponent;
class USoundBase;
class UNiagaraSystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFCElementalPropDetonated, class AFCElementalHazardProp*, Prop, AActor*, InstigatorActor);

/**
 * AFCElementalHazardProp
 *
 * Server-authoritative interactive room prop (explosive elemental barrel / crystal).
 * Detonates when damaged by combat attacks, projectiles, or bombs, dealing radial GAS damage,
 * applying an Element.* tag stack to nearby targets, and chaining explosions to adjacent
 * IFCBombDamageable covers and props.
 */
UCLASS(BlueprintType, Blueprintable)
class FC_API AFCElementalHazardProp : public AActor, public IFCBombDamageable, public IFCCombatTargetInterface
{
	GENERATED_BODY()

public:
	AFCElementalHazardProp();

	// --- IFCCombatTargetInterface ---
	virtual FGameplayTag GetCombatTeamTag() const override { return FCGameplayTags::Combat_Target_Destructible; }
	virtual bool IsCombatTargetAlive() const override { return !bIsDetonated; }
	virtual bool CanBeTargetedBy(const AActor* SourceActor) const override { return !bIsDetonated && SourceActor != this; }
	virtual FVector GetCombatAimLocation() const override { return GetActorLocation(); }

	// --- IFCBombDamageable ---
	virtual bool ReceiveBombDamage_Implementation(float DamageAmount, const FVector& HitLocation, AActor* DamageCauser) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	/** Immediately detonates this prop on the authoritative server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|Hazard")
	void Detonate(AActor* InstigatorActor = nullptr);

	/** Schedules a short delayed detonation for domino chain reactions. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|Hazard")
	void ScheduleChainDetonation(AActor* InstigatorActor, float DelaySeconds = -1.0f);

	UFUNCTION(BlueprintPure, Category = "FC|Prop|Hazard")
	bool IsDetonated() const { return bIsDetonated; }

	UFUNCTION(BlueprintPure, Category = "FC|Prop|Hazard")
	float GetCurrentHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category = "FC|Prop|Hazard")
	float GetExplosionRadius() const { return ExplosionRadius; }

	UFUNCTION(BlueprintPure, Category = "FC|Prop|Hazard")
	FGameplayTag GetElementTag() const { return ElementTag; }

	UStaticMeshComponent* GetPropMeshComponent() const { return PropMesh; }

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Prop|Hazard")
	FOnFCElementalPropDetonated OnPropDetonated;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintNativeEvent, Category = "FC|Prop|Cosmetic")
	void OnPlayExplosionCosmetics();

	UFUNCTION()
	virtual void OnRep_IsDetonated();

	UFUNCTION()
	virtual void OnRep_CurrentHealth();

	UFUNCTION()
	void HandleChainDetonationTimer();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UStaticMeshComponent> PropMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "1.0"))
	float MaxHealth = 10.0f;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentHealth, BlueprintReadOnly, Category = "FC|Prop|Hazard")
	float CurrentHealth = 10.0f;

	/** Radial blast radius in cm (tuned for 2400x2400 cm rooms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "50.0"))
	float ExplosionRadius = 420.0f;

	/** GAS damage applied to characters within ExplosionRadius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "0.0"))
	float ExplosionDamage = 35.0f;

	/** Bomb damage forwarded to adjacent IFCBombDamageable covers and props. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "0.0"))
	float BombChainDamage = 100.0f;

	/** Element tag applied to targets within ExplosionRadius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard")
	FGameplayTag ElementTag;

	/** Number of element stacks applied per target on detonation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "0"))
	int32 ElementStackCount = 2;

	/** Delay in seconds for chained detonations on neighboring barrels. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|Hazard", meta = (ClampMin = "0.0"))
	float ChainDetonateDelay = 0.12f;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|Audio")
	TObjectPtr<USoundBase> ExplosionSound;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|VFX")
	TObjectPtr<UNiagaraSystem> ExplosionVFX;

private:
	UPROPERTY(ReplicatedUsing = OnRep_IsDetonated, BlueprintReadOnly, Category = "FC|Prop|Hazard", meta = (AllowPrivateAccess = "true"))
	bool bIsDetonated = false;

	FTimerHandle ChainDetonationTimerHandle;
	TWeakObjectPtr<AActor> PendingChainInstigator;
};
