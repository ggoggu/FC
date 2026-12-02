#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/Card/FCCardTypes.h"
#include "FCCardTargetingComponent.generated.h"

class UFCCardDataAsset;
class UFCCameraComponent;
class APawn;
class UWorld;
struct FHitResult;

/**
 * UFCCardTargetingComponent
 *
 * Modular client-side card targeting component attached to AFCPlayerController.
 * Performs screen-to-world raycasts and delegates strategy resolution to each card's
 * polymorphic TInstancedStruct TargetPolicy (FFCCardTargetPolicyBase).
 */
UCLASS(ClassGroup = (Card), meta = (BlueprintSpawnableComponent))
class FC_API UFCCardTargetingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFCCardTargetingComponent();

	/** Resolves targeting info under the owning controller's current mouse cursor */
	UFUNCTION(BlueprintCallable, Category = "Card|Targeting")
	FFCCardTargetInfo ResolveCardTargetUnderCursor(const UFCCardDataAsset* CardAsset = nullptr) const;

	/** Resolves targeting info at a specific 2D viewport screen coordinate */
	UFUNCTION(BlueprintCallable, Category = "Card|Targeting")
	FFCCardTargetInfo ResolveCardTargetAtScreenPosition(const FVector2D& ScreenPos, const UFCCardDataAsset* CardAsset = nullptr) const;

	/** Synchronizes targeting tuning parameters from owning controller defaults */
	void ConfigureTargetingParams(bool bInAutoTarget, float InMaxRange, float InHalfAngleDegrees, float InProximityRadius);

	/**
	 * Performs a visibility raycast from WorldOrigin along WorldDirection, piercing visually hidden/faded walls
	 * and (in third-person shoulder view) non-attackable vertical obstacles between the camera and the caster pawn.
	 */
	static bool TraceCardTargetRay(
		const UWorld* World,
		const APawn* CasterPawn,
		const UFCCameraComponent* CameraComp,
		const FVector& WorldOrigin,
		const FVector& WorldDirection,
		const FVector& CameraForward,
		float TraceDistance,
		bool bIsThirdPersonShoulder,
		FHitResult& OutHitResult);

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Card|Targeting")
	bool bAutoTargetAttackablesOnProjectileCards = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Card|Targeting", meta = (ClampMin = "100.0"))
	float ProjectileTargetMaxRange = 3000.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Card|Targeting", meta = (ClampMin = "5.0", ClampMax = "89.0"))
	float ProjectileTargetHalfAngleDegrees = 30.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Card|Targeting", meta = (ClampMin = "50.0"))
	float ProjectileTargetProximityRadius = 350.0f;
};
