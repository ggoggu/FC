#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Map/FCBombDamageable.h"
#include "Combat/Interfaces/FCCombatTargetInterface.h"
#include "Data/FCGameplayTags.h"
#include "FCDestructibleWall.generated.h"

class UStaticMeshComponent;
class USoundBase;
class UNiagaraSystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnFCWallDestroyed, class AFCDestructibleWall*, Wall);

UCLASS()
class FC_API AFCDestructibleWall : public AActor, public IFCBombDamageable, public IFCCombatTargetInterface
{
	GENERATED_BODY()

public:
	AFCDestructibleWall();

	// --- IFCCombatTargetInterface ---
	virtual FGameplayTag GetCombatTeamTag() const override { return FCGameplayTags::Combat_Target_Destructible; }
	virtual bool IsCombatTargetAlive() const override { return !bIsDestroyed; }
	virtual bool CanBeTargetedBy(const AActor* SourceActor) const override { return !bIsDestroyed && SourceActor != this; }
	virtual FVector GetCombatAimLocation() const override { return GetActorLocation(); }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	// IFCBombDamageable Interface Implementation (Server authoritative)
	virtual bool ReceiveBombDamage_Implementation(float DamageAmount, const FVector& HitLocation, AActor* DamageCauser) override;

	/** Applies authoritative combat damage when bDestructibleByCombatDamage is enabled. Returns true if damage was applied. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Wall")
	bool ApplyCombatDamage(float DamageAmount, AActor* DamageCauser = nullptr);

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	bool IsDestructibleByCombatDamage() const { return bDestructibleByCombatDamage; }

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	float GetMaxHealth() const { return MaxHealth; }

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	float GetCurrentHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintCallable, Category = "FC|Wall")
	void SetLinkedSecretRoomCoord(const FIntPoint& InCoord) { LinkedSecretRoomCoord = InCoord; }

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	const FIntPoint& GetLinkedSecretRoomCoord() const { return LinkedSecretRoomCoord; }

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	bool IsWallDestroyed() const { return bIsDestroyed; }

	/** Sets exact passage wall dimensions (X=GapDepth, Y=SpanLength, Z=TotalHeight in cm) and floor slab height. Server authoritative. */
	UFUNCTION(BlueprintCallable, Category = "FC|Wall")
	void SetWallDimensions(const FVector& InDimensions, float InFloorThickness = 100.0f);

	UFUNCTION(BlueprintPure, Category = "FC|Wall")
	FVector GetWallDimensions() const { return WallDimensions; }

	UFUNCTION(BlueprintCallable, Category = "FC|Wall")
	void ApplyWallDimensions();

	UStaticMeshComponent* GetIntactWallMeshComponent() const { return IntactWallMesh; }
	UStaticMeshComponent* GetPassageFloorMeshComponent() const { return PassageFloorMesh; }

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Wall|Events")
	FOnFCWallDestroyed OnWallDestroyed;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// Cosmetic Blueprint override for Chaos physics destruction / particle bursts
	UFUNCTION(BlueprintNativeEvent, Category = "FC|Wall|Cosmetic")
	void OnPlayDestructionCosmetics();

	// Cosmetic Blueprint override when cover takes non-lethal combat damage
	UFUNCTION(BlueprintNativeEvent, Category = "FC|Wall|Cosmetic")
	void OnPlayDamagedCosmetics(float RemainingHealthRatio);

	UFUNCTION()
	virtual void OnRep_IsDestroyed();

	UFUNCTION()
	virtual void OnRep_WallDimensions();

	UFUNCTION()
	virtual void OnRep_CurrentHealth();

	void ExecuteWallDestruction();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UStaticMeshComponent> IntactWallMesh;

	/** Permanent passage bridge floor underneath the destructible wall so players can walk into the secret room after destruction. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UStaticMeshComponent> PassageFloorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Wall")
	FIntPoint LinkedSecretRoomCoord = FIntPoint::ZeroValue;

	/** Desired wall dimensions in cm (X=GapDepth, Y=SpanLength, Z=TotalHeight). Zero preserves Blueprint default scale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Wall", ReplicatedUsing = OnRep_WallDimensions)
	FVector WallDimensions = FVector::ZeroVector;

	/** Height of the permanent PassageFloorMesh slab in cm (Z in [0, FloorThickness]); IntactWallMesh sits above it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Wall", ReplicatedUsing = OnRep_WallDimensions, meta = (ClampMin = "0.0"))
	float FloorThickness = 100.0f;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Wall|Audio")
	TObjectPtr<USoundBase> DestructionSound;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Wall|VFX")
	TObjectPtr<UNiagaraSystem> DestructionVFX;

	/** If true, regular combat attacks/projectiles can chip away MaxHealth to destroy this cover (false = bomb-only secret wall). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Wall|Combat")
	bool bDestructibleByCombatDamage = false;

	/** Hit points when bDestructibleByCombatDamage is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Wall|Combat", meta = (ClampMin = "1.0", EditCondition = "bDestructibleByCombatDamage"))
	float MaxHealth = 30.0f;

	/** Bomb damage at or above this threshold immediately shatters combat-destructible cover. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Wall|Combat", meta = (ClampMin = "1.0", EditCondition = "bDestructibleByCombatDamage"))
	float BombInstantDestroyThreshold = 50.0f;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentHealth, BlueprintReadOnly, Category = "FC|Wall|Combat")
	float CurrentHealth = 30.0f;

private:
	UPROPERTY(ReplicatedUsing = OnRep_IsDestroyed, BlueprintReadOnly, Category = "FC|Wall", meta = (AllowPrivateAccess = "true"))
	bool bIsDestroyed = false;
};
