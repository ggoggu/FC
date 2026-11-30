#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FCLaunchPad.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class USoundBase;
class UNiagaraSystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFCLaunchPadTriggered, class AFCLaunchPad*, LaunchPad, AActor*, LaunchedActor);

/**
 * AFCLaunchPad
 *
 * Server-authoritative directional jump pad enabling instant verticality and tactical
 * repositioning onto elevated platforms or out of encirclements in compact 3D TPS rooms.
 */
UCLASS(BlueprintType, Blueprintable)
class FC_API AFCLaunchPad : public AActor
{
	GENERATED_BODY()

public:
	AFCLaunchPad();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Computes world-space launch velocity based on LaunchVelocity and bLaunchInLocalSpace. */
	UFUNCTION(BlueprintPure, Category = "FC|Prop|LaunchPad")
	FVector GetWorldLaunchVelocity() const;

	UFUNCTION(BlueprintPure, Category = "FC|Prop|LaunchPad")
	bool IsReady() const { return bIsReady; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|LaunchPad")
	void SetLaunchVelocity(const FVector& NewVelocity)
	{
		if (!HasAuthority())
		{
			return;
		}
		LaunchVelocity = NewVelocity;
	}

	/** Attempts to launch TargetActor immediately (Server authoritative). Returns true if launched. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Prop|LaunchPad")
	bool TryLaunchActor(AActor* TargetActor);

	UStaticMeshComponent* GetPadMeshComponent() const { return PadMesh; }
	UBoxComponent* GetLaunchTriggerComponent() const { return LaunchTrigger; }

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Prop|LaunchPad")
	FOnFCLaunchPadTriggered OnLaunchPadTriggered;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnLaunchTriggerBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleCooldownComplete();

	UFUNCTION()
	virtual void OnRep_IsReady();

	UFUNCTION(BlueprintNativeEvent, Category = "FC|Prop|Cosmetic")
	void OnPlayLaunchCosmetics(bool bNewReady);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UStaticMeshComponent> PadMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UBoxComponent> LaunchTrigger;

	/** Launch impulse velocity (cm/s). Default launches forward 450 cm/s and upward 820 cm/s to clear 200 cm ledges. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|LaunchPad")
	FVector LaunchVelocity = FVector(450.0f, 0.0f, 820.0f);

	/** If true, LaunchVelocity is rotated by the pad's actor rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|LaunchPad")
	bool bLaunchInLocalSpace = true;

	/** If true, AI mobs stepping on the pad are launched too. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|LaunchPad")
	bool bAffectMobs = true;

	/** Cooldown in seconds before the pad can launch again. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Prop|LaunchPad", meta = (ClampMin = "0.1"))
	float CooldownDuration = 1.2f;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|Audio")
	TObjectPtr<USoundBase> LaunchSound;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Prop|VFX")
	TObjectPtr<UNiagaraSystem> LaunchVFX;

private:
	UPROPERTY(ReplicatedUsing = OnRep_IsReady, BlueprintReadOnly, Category = "FC|Prop|LaunchPad", meta = (AllowPrivateAccess = "true"))
	bool bIsReady = true;

	FTimerHandle CooldownTimerHandle;
};
