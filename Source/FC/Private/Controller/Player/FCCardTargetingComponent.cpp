#include "Controller/Player/FCCardTargetingComponent.h"
#include "Camera/FCCameraComponent.h"
#include "Card/FCCardExecutionContext.h"
#include "Card/Policies/FCCardTargetPolicyBase.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Combat/FCCombatUtils.h"
#include "Data/Card/FCCardDataAsset.h"
#include "Map/FCRoomBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "CollisionQueryParams.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"

namespace
{
	/**
	 * Resolves the live cursor position in viewport pixel coordinates.
	 * Uses Slate's live cursor position mapped through the game viewport geometry so aiming
	 * continues tracking accurately even while a UMG card widget holds Slate mouse capture.
	 */
	bool ResolveLiveViewportCursorPosition(const APlayerController* PC, FVector2D& OutScreenPos)
	{
		if (!PC)
		{
			return false;
		}

		if (FSlateApplication::IsInitialized())
		{
			if (const UWorld* World = PC->GetWorld())
			{
				if (const UGameViewportClient* ViewportClient = World->GetGameViewport())
				{
					if (const TSharedPtr<SViewport> ViewportWidget = ViewportClient->GetGameViewportWidget())
					{
						const FGeometry& ViewportGeometry = ViewportWidget->GetCachedGeometry();
						const FVector2D LocalSize = ViewportGeometry.GetLocalSize();
						if (LocalSize.X > 0.0f && LocalSize.Y > 0.0f)
						{
							const FVector2D AbsCursorPos = FSlateApplication::Get().GetCursorPos();
							const FVector2D LocalPos = ViewportGeometry.AbsoluteToLocal(AbsCursorPos);

							FVector2D ViewportPixelSize = FVector2D::ZeroVector;
							ViewportClient->GetViewportSize(ViewportPixelSize);
							if (ViewportPixelSize.X > 0.0f && ViewportPixelSize.Y > 0.0f)
							{
								OutScreenPos = FVector2D(
									(LocalPos.X / LocalSize.X) * ViewportPixelSize.X,
									(LocalPos.Y / LocalSize.Y) * ViewportPixelSize.Y);
								return true;
							}

							OutScreenPos = LocalPos * ViewportGeometry.Scale;
							return true;
						}
					}
				}
			}
		}

		float MouseX = 0.0f;
		float MouseY = 0.0f;
		if (PC->GetMousePosition(MouseX, MouseY))
		{
			OutScreenPos = FVector2D(MouseX, MouseY);
			return true;
		}

		return false;
	}

	bool ShouldSkipTargetingHit(
		const FHitResult& HitResult,
		const APawn* CasterPawn,
		const UFCCameraComponent* CameraComp,
		const FVector& WorldOrigin,
		const FVector& CameraForward,
		float PawnDepthAlongCam,
		bool bIsThirdPersonShoulder)
	{
		const AActor* HitActor = HitResult.GetActor();
		const UPrimitiveComponent* HitComp = HitResult.GetComponent();
		if (!HitActor || !HitComp)
		{
			return false;
		}

		// 1. Skip visually hidden actors or components (hidden adjacent rooms, top-down ceilings, fully faded walls/doors)
		if (HitActor->IsHidden() || HitComp->bHiddenInGame)
		{
			return true;
		}

		// 2. Skip faded room perimeter walls, corner pillars, and door lintels (ISM instances)
		if (const AFCRoomBase* Room = Cast<AFCRoomBase>(HitActor))
		{
			if (Room->IsWallComponentInstanceFaded(HitComp, HitResult.Item))
			{
				return true;
			}
		}

		// 3. Skip interior walls/cover currently mid-fade by camera occlusion
		if (CameraComp && CameraComp->IsInteriorComponentFaded(HitComp))
		{
			return true;
		}

		// 4. Third-person shoulder view guard: skip non-attackable vertical walls/obstacles between camera and player
		if (bIsThirdPersonShoulder)
		{
			if (HitResult.bStartPenetrating)
			{
				return true;
			}

			if (!UFCCombatUtils::IsAttackableTarget(CasterPawn, HitActor))
			{
				const float HitDepthAlongCam = static_cast<float>(FVector::DotProduct(HitResult.ImpactPoint - WorldOrigin, CameraForward));
				constexpr float BackWallDepthTolerance = 20.0f;
				const bool bBetweenCameraAndPawn = HitDepthAlongCam < (PawnDepthAlongCam - BackWallDepthTolerance);
				const bool bIsWalkableFloor = HitResult.ImpactNormal.Z >= 0.5f;
				if (bBetweenCameraAndPawn && !bIsWalkableFloor)
				{
					return true;
				}
			}
		}

		return false;
	}

	bool ComputeISMInstanceExitDistance(
		const UInstancedStaticMeshComponent* ISMComp,
		int32 InstanceIndex,
		const FVector& RayOrigin,
		const FVector& RayDirection,
		float& OutExitDistance)
	{
		if (!ISMComp || InstanceIndex == INDEX_NONE)
		{
			return false;
		}

		const UStaticMesh* StaticMesh = ISMComp->GetStaticMesh();
		if (!StaticMesh)
		{
			return false;
		}

		FTransform InstanceWorldTransform;
		if (!ISMComp->GetInstanceTransform(InstanceIndex, InstanceWorldTransform, true))
		{
			return false;
		}

		const FBox LocalBox = StaticMesh->GetBoundingBox();
		if (!LocalBox.IsValid)
		{
			return false;
		}

		const FVector LocalOrigin = InstanceWorldTransform.InverseTransformPosition(RayOrigin);
		const FVector LocalDir = InstanceWorldTransform.InverseTransformVector(RayDirection);

		double TMin = -DBL_MAX;
		double TMax = DBL_MAX;

		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double OriginAxis = LocalOrigin[Axis];
			const double DirAxis = LocalDir[Axis];
			const double MinAxis = LocalBox.Min[Axis];
			const double MaxAxis = LocalBox.Max[Axis];

			if (FMath::Abs(DirAxis) < KINDA_SMALL_NUMBER)
			{
				if (OriginAxis < MinAxis || OriginAxis > MaxAxis)
				{
					return false;
				}
			}
			else
			{
				double T1 = (MinAxis - OriginAxis) / DirAxis;
				double T2 = (MaxAxis - OriginAxis) / DirAxis;
				if (T1 > T2)
				{
					Swap(T1, T2);
				}
				TMin = FMath::Max(TMin, T1);
				TMax = FMath::Min(TMax, T2);
				if (TMin > TMax)
				{
					return false;
				}
			}
		}

		if (TMax > 0.0)
		{
			OutExitDistance = static_cast<float>(TMax);
			return true;
		}

		return false;
	}
}

UFCCardTargetingComponent::UFCCardTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UFCCardTargetingComponent::ConfigureTargetingParams(bool bInAutoTarget, float InMaxRange, float InHalfAngleDegrees, float InProximityRadius)
{
	bAutoTargetAttackablesOnProjectileCards = bInAutoTarget;
	ProjectileTargetMaxRange = FMath::Max(100.0f, InMaxRange);
	ProjectileTargetHalfAngleDegrees = FMath::Clamp(InHalfAngleDegrees, 5.0f, 89.0f);
	ProjectileTargetProximityRadius = FMath::Max(50.0f, InProximityRadius);
}

FFCCardTargetInfo UFCCardTargetingComponent::ResolveCardTargetUnderCursor(const UFCCardDataAsset* CardAsset) const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC)
	{
		return FFCCardTargetInfo();
	}

	FVector2D ScreenPos = FVector2D::ZeroVector;
	if (ResolveLiveViewportCursorPosition(PC, ScreenPos))
	{
		return ResolveCardTargetAtScreenPosition(ScreenPos, CardAsset);
	}

	if (const APawn* MyPawn = PC->GetPawn())
	{
		FFCCardTargetInfo FallbackInfo;
		FallbackInfo.TargetLocation = MyPawn->GetActorLocation() + MyPawn->GetActorForwardVector() * 1000.0f;
		return FallbackInfo;
	}

	return FFCCardTargetInfo();
}

bool UFCCardTargetingComponent::TraceCardTargetRay(
	const UWorld* World,
	const APawn* CasterPawn,
	const UFCCameraComponent* CameraComp,
	const FVector& WorldOrigin,
	const FVector& WorldDirection,
	const FVector& CameraForward,
	float TraceDistance,
	bool bIsThirdPersonShoulder,
	FHitResult& OutHitResult)
{
	OutHitResult = FHitResult();
	if (!World || TraceDistance <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const FVector SafeRayDir = WorldDirection.GetSafeNormal();
	if (SafeRayDir.IsNearlyZero())
	{
		return false;
	}

	const FVector SafeCamForward = CameraForward.IsNearlyZero() ? SafeRayDir : CameraForward.GetSafeNormal();
	const float PawnDepthAlongCam = CasterPawn
		? static_cast<float>(FVector::DotProduct(CasterPawn->GetActorLocation() - WorldOrigin, SafeCamForward))
		: 0.0f;

	const FVector TraceEnd = WorldOrigin + SafeRayDir * TraceDistance;
	FVector CurrentStart = WorldOrigin;

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CardTargetDeprojectTrace), true);
	if (CasterPawn)
	{
		TraceParams.AddIgnoredActor(CasterPawn);
	}

	constexpr int32 MaxSkipIterations = 8;
	for (int32 Iter = 0; Iter < MaxSkipIterations; ++Iter)
	{
		const float RemainingDist = static_cast<float>(FVector::DotProduct(TraceEnd - CurrentStart, SafeRayDir));
		if (RemainingDist <= 1.0f)
		{
			return false;
		}

		FHitResult CandidateHit;
		const bool bHit = World->LineTraceSingleByChannel(
			CandidateHit,
			CurrentStart,
			TraceEnd,
			ECC_Visibility,
			TraceParams
		);

		if (!bHit || !CandidateHit.bBlockingHit)
		{
			return false;
		}

		if (!ShouldSkipTargetingHit(
			CandidateHit,
			CasterPawn,
			CameraComp,
			WorldOrigin,
			SafeCamForward,
			PawnDepthAlongCam,
			bIsThirdPersonShoulder))
		{
			OutHitResult = CandidateHit;
			return true;
		}

		UPrimitiveComponent* HitComp = CandidateHit.GetComponent();
		if (HitComp && CandidateHit.Item == INDEX_NONE)
		{
			TraceParams.AddIgnoredComponent(HitComp);
			continue;
		}

		// ISM hit (e.g. AFCRoomBase::WallInstancedMesh): advance ray past only this specific instance's OBB
		// so opposite opaque walls in the same ISM component remain hittable.
		float AdvanceDist = CandidateHit.bStartPenetrating ? 50.0f : (CandidateHit.Distance + 50.0f);
		if (const UInstancedStaticMeshComponent* ISMComp = Cast<UInstancedStaticMeshComponent>(HitComp))
		{
			float OBBExitDist = 0.0f;
			if (ComputeISMInstanceExitDistance(ISMComp, CandidateHit.Item, CurrentStart, SafeRayDir, OBBExitDist))
			{
				AdvanceDist = FMath::Max(OBBExitDist + 2.0f, 2.0f);
			}
		}

		CurrentStart += SafeRayDir * AdvanceDist;
	}

	return false;
}

FFCCardTargetInfo UFCCardTargetingComponent::ResolveCardTargetAtScreenPosition(const FVector2D& ScreenPos, const UFCCardDataAsset* CardAsset) const
{
	FFCCardTargetInfo TargetInfo;

	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	APawn* MyPawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !MyPawn)
	{
		return TargetInfo;
	}

	const FVector PawnLocation = MyPawn->GetActorLocation();

	// 1. Deproject Screen Position to 3D World Ray
	FVector WorldOrigin = FVector::ZeroVector;
	FVector WorldDirection = MyPawn->GetActorForwardVector();

	if (!PC->DeprojectScreenPositionToWorld(ScreenPos.X, ScreenPos.Y, WorldOrigin, WorldDirection))
	{
		if (PC->PlayerCameraManager)
		{
			WorldOrigin = PC->PlayerCameraManager->GetCameraLocation();
			WorldDirection = PC->PlayerCameraManager->GetCameraRotation().Vector();
		}
	}

	// 2. Line trace along WorldDirection to find 3D Impact / Drop Location (piercing faded/hidden/back-occluding walls)
	const float TraceDistance = 15000.0f;
	const FVector TraceEnd = WorldOrigin + WorldDirection * TraceDistance;
	const FVector CameraForward = PC->PlayerCameraManager
		? PC->PlayerCameraManager->GetCameraRotation().Vector()
		: WorldDirection;

	const UFCCameraComponent* CameraComp = nullptr;
	if (const AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(MyPawn))
	{
		CameraComp = PlayerChar->GetCameraModeComponent();
	}
	else
	{
		CameraComp = MyPawn->FindComponentByClass<UFCCameraComponent>();
	}
	const bool bIsThirdPersonShoulder = CameraComp && !CameraComp->IsFirstPerson() && !CameraComp->IsTopDown();

	FHitResult HitResult;
	const bool bHit = TraceCardTargetRay(
		GetWorld(),
		MyPawn,
		CameraComp,
		WorldOrigin,
		WorldDirection,
		CameraForward,
		TraceDistance,
		bIsThirdPersonShoulder,
		HitResult
	);

	FVector DropWorldLocation = FVector::ZeroVector;
	AActor* DirectHitActor = nullptr;

	if (bHit && HitResult.bBlockingHit)
	{
		DropWorldLocation = HitResult.ImpactPoint;
		DirectHitActor = HitResult.GetActor();
		TargetInfo.TargetHitComponent = HitResult.GetComponent();
	}
	else
	{
		const FPlane GroundPlane(PawnLocation, FVector::UpVector);
		DropWorldLocation = FMath::LinePlaneIntersection(WorldOrigin, TraceEnd, GroundPlane);
	}

	TargetInfo.TargetLocation = DropWorldLocation;

	// 3. Delegate targeting resolution to the card's modular TInstancedStruct TargetPolicy
	if (CardAsset)
	{
		if (const FFCCardTargetPolicyBase* TargetPolicy = CardAsset->GameplayData.TargetPolicy.GetPtr())
		{
			FFCCardClientTargetQuery Query;
			Query.CasterPawn = MyPawn;
			Query.DropWorldLocation = DropWorldLocation;
			Query.DirectHitActor = DirectHitActor;
			Query.DirectHitComponent = TargetInfo.TargetHitComponent;
			Query.MaxRange = ProjectileTargetMaxRange;
			Query.HalfAngleDegrees = ProjectileTargetHalfAngleDegrees;
			Query.ProximityRadius = ProjectileTargetProximityRadius;
			Query.bEnableAutoTargeting = bAutoTargetAttackablesOnProjectileCards;

			if (TargetPolicy->ResolveClientTarget(Query, CardAsset->GameplayData, TargetInfo))
			{
				return TargetInfo;
			}
		}
	}

	// 4. Generic cursor query fallback when no CardAsset was passed
	if (DirectHitActor && UFCCombatUtils::IsAttackableTarget(MyPawn, DirectHitActor))
	{
		TargetInfo.TargetActor = DirectHitActor;
		TargetInfo.TargetLocation = DirectHitActor->GetActorLocation();
	}

	return TargetInfo;
}
