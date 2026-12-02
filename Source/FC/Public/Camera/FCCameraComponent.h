#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FCCameraComponent.generated.h"

class USpringArmComponent;
class UCameraComponent;
class ACharacter;
class UFCCameraModeDataAsset;
class AFCRoomBase;
class UPrimitiveComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * FFCCameraModeStackEntry
 * 
 * Represents an active camera mode in the priority stack (e.g. Base Shoulder View -> ADS -> Cutscene).
 */
USTRUCT(BlueprintType)
struct FFCCameraModeStackEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UFCCameraModeDataAsset> ModeAsset = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Camera")
	int32 Priority = 0;

	bool operator<(const FFCCameraModeStackEntry& Other) const
	{
		return Priority < Other.Priority;
	}
};

/**
 * UFCCameraComponent
 * 
 * Manages player perspective modes (1st Person, Shoulder View, ADS, Cutscene)
 * via UFCCameraModeDataAsset with smooth runtime blending, priority stacking,
 * and character controller/mesh visibility synchronization.
 */
UCLASS(ClassGroup = (Camera), meta = (BlueprintSpawnableComponent))
class FC_API UFCCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UFCCameraComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Binds this camera manager to the target spring arm and camera components */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void InitializeCamera(USpringArmComponent* InSpringArm, UCameraComponent* InCamera);

	/** Switches between the default shoulder mode and first-person mode */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void ToggleCameraMode();

	/** Sets the base active camera mode, starting a smooth transition if BlendTime > 0 */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetCameraMode(UFCCameraModeDataAsset* NewMode, bool bImmediate = false);

	/** Pushes a temporary overlay camera mode onto the priority stack (e.g., ADS, knockdown, cutscene) */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void PushCameraMode(UFCCameraModeDataAsset* ModeAsset, int32 Priority = 1);

	/** Pops an overlay camera mode from the priority stack */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void PopCameraMode(UFCCameraModeDataAsset* ModeAsset);

	/** Returns true if the currently active camera mode represents first person */
	UFUNCTION(BlueprintPure, Category = "Camera")
	bool IsFirstPerson() const;

	/** Returns true if the currently active camera mode represents room-bounded top-down */
	UFUNCTION(BlueprintPure, Category = "Camera")
	bool IsTopDown() const;

	/** Returns currently active camera mode data asset */
	UFUNCTION(BlueprintPure, Category = "Camera")
	UFCCameraModeDataAsset* GetCurrentCameraMode() const { return CurrentCameraMode; }

	/** Returns the highest priority effective camera mode currently active or blending */
	UFUNCTION(BlueprintPure, Category = "Camera")
	UFCCameraModeDataAsset* GetEffectiveCameraMode() const { return ResolveEffectiveCameraMode(); }

	/** Computes the full outer room half-extent (DoorOffset + WallThickness) and WallHeight for top-down framing and masking */
	static FVector ComputeTopDownRoomOuterExtent(const AFCRoomBase* Room);

	/** Computes spring arm length so the full room extent (including perimeter walls and doorways) stays inside the viewport */
	float ComputeClampedTopDownArmLength(const UFCCameraModeDataAsset* ModeAsset, const FVector& RoomExtent, float AspectRatioOverride = 0.0f) const;

	/** Computes which cardinal walls (EFCDungeonDoor bitmask) of Room lie between CameraWorldLoc and TargetWorldLoc */
	static uint8 ComputeOccludingWallMask(const AFCRoomBase* Room, const FVector& CameraWorldLoc, const FVector& TargetWorldLoc, float NearWallMargin = 40.0f);

	/** Returns true if the given primitive component is currently faded transparent by interior camera occlusion fade */
	bool IsInteriorComponentFaded(const UPrimitiveComponent* Component, float OpacityThreshold = 0.5f) const;

	/** Default shoulder view mode asset */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Camera|Defaults")
	TObjectPtr<UFCCameraModeDataAsset> DefaultShoulderMode;

	/** Default first-person view mode asset */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Camera|Defaults")
	TObjectPtr<UFCCameraModeDataAsset> DefaultFirstPersonMode;

	/** Default top-down view mode asset */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Camera|Defaults")
	TObjectPtr<UFCCameraModeDataAsset> DefaultTopDownMode;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Resolves the highest priority camera mode currently in stack or base */
	UFCCameraModeDataAsset* ResolveEffectiveCameraMode() const;

	/** Updates character rotation orientation, mesh visibility, and spring arm collision */
	void ApplyDiscreteModeSettings(UFCCameraModeDataAsset* ModeAsset);

	/** Toggles OwnerNoSee across the character mesh, all child primitives (e.g. MetaHuman face/grooms), and attached actors */
	void ApplyOwnerMeshVisibility(bool bHideMesh);

	/** Begins blending from current camera values to target mode values */
	void StartBlendToMode(UFCCameraModeDataAsset* TargetMode, float Duration);

	/** Updates top-down room tracking, ceiling hiding, clamped arm length, and outer black mask */
	void UpdateTopDownRoomState(bool bImmediate, float DeltaTime);

	/** Ensures the 4 outer-room mask planes exist and updates their visibility/transform */
	void UpdateOuterMaskPlanes(bool bShow, const FVector& RoomCenter = FVector::ZeroVector, const FVector& RoomExtent = FVector::ZeroVector, float MaskZ = 0.0f);

	/** Restores ceiling visibility on the currently tracked top-down room */
	void ClearTopDownRoomState();

	/** Updates client-local transparency on room perimeter walls and interior occluding cover between camera and player */
	void UpdateWallOcclusionFade(float DeltaTime);

	/** Restores all faded room walls and interior occluders back to opaque (1.0) */
	void ClearWallOcclusionFade();

private:
	UPROPERTY(Transient)
	TObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<UFCCameraModeDataAsset> BaseCameraMode;

	UPROPERTY(Transient)
	TObjectPtr<UFCCameraModeDataAsset> CurrentCameraMode;

	UPROPERTY(Transient)
	TObjectPtr<UFCCameraModeDataAsset> TargetCameraMode;

	UPROPERTY(Transient)
	TArray<FFCCameraModeStackEntry> ModeStack;

	// Blending runtime state
	bool bIsBlending = false;
	float BlendElapsed = 0.0f;
	float BlendDuration = 0.3f;

	float StartArmLength = 400.0f;
	FVector StartSocketOffset = FVector::ZeroVector;
	FVector StartTargetOffset = FVector::ZeroVector;
	float StartFOV = 90.0f;

	float TargetArmLength = 400.0f;
	FVector TargetSocketOffset = FVector::ZeroVector;
	FVector TargetTargetOffset = FVector::ZeroVector;
	float TargetFOV = 90.0f;

	UPROPERTY(Transient)
	TWeakObjectPtr<AFCRoomBase> ActiveTopDownRoom;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> OuterMaskPlanes;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DefaultBlackMaskMaterial;

	UPROPERTY(Transient)
	TWeakObjectPtr<AFCRoomBase> ActiveWallFadeRoom;

	/** Current smoothed opacity per room wall direction [0:North, 1:South, 2:East, 3:West] */
	float CurrentWallDirectionOpacities[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

	/** Interior wall/cover components currently faded via camera-to-player sweep trace -> current opacity */
	TMap<TWeakObjectPtr<UStaticMeshComponent>, float> FadedInteriorMeshes;
};
