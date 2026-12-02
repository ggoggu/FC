#include "Camera/FCCameraComponent.h"
#include "Camera/FCCameraModeDataAsset.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Map/FCRoomBase.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCDoorBase.h"
#include "Map/FCWallBase.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

UFCCameraComponent::UFCCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	// Attempt to locate default camera mode assets in Character/Player/CameraData
	static ConstructorHelpers::FObjectFinder<UFCCameraModeDataAsset> ShoulderFinder(
		TEXT("/Game/Character/Player/CameraData/DA_CameraMode_Shoulder.DA_CameraMode_Shoulder"));
	if (ShoulderFinder.Succeeded())
	{
		DefaultShoulderMode = ShoulderFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UFCCameraModeDataAsset> FirstPersonFinder(
		TEXT("/Game/Character/Player/CameraData/DA_CameraMode_FirstPerson.DA_CameraMode_FirstPerson"));
	if (FirstPersonFinder.Succeeded())
	{
		DefaultFirstPersonMode = FirstPersonFinder.Object;
	}
}

void UFCCameraComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerCharacter = Cast<ACharacter>(GetOwner());
	if (OwnerCharacter)
	{
		if (!SpringArm)
		{
			SpringArm = OwnerCharacter->FindComponentByClass<USpringArmComponent>();
		}
		if (!Camera)
		{
			Camera = OwnerCharacter->FindComponentByClass<UCameraComponent>();
		}
	}

	if (!DefaultFirstPersonMode)
	{
		DefaultFirstPersonMode = LoadObject<UFCCameraModeDataAsset>(
			nullptr, TEXT("/Game/Character/Player/CameraData/DA_CameraMode_FirstPerson.DA_CameraMode_FirstPerson"));
	}
	if (!DefaultShoulderMode)
	{
		DefaultShoulderMode = LoadObject<UFCCameraModeDataAsset>(
			nullptr, TEXT("/Game/Character/Player/CameraData/DA_CameraMode_Shoulder.DA_CameraMode_Shoulder"));
	}
	if (!DefaultTopDownMode)
	{
		DefaultTopDownMode = LoadObject<UFCCameraModeDataAsset>(
			nullptr, TEXT("/Game/Character/Player/CameraData/DA_CameraMode_TopDown.DA_CameraMode_TopDown"));
	}

	// Initialize base camera mode
	if (!BaseCameraMode)
	{
		BaseCameraMode = DefaultShoulderMode ? DefaultShoulderMode : (DefaultFirstPersonMode ? DefaultFirstPersonMode : DefaultTopDownMode);
	}

	if (BaseCameraMode)
	{
		SetCameraMode(BaseCameraMode, true);
	}
}

void UFCCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearTopDownRoomState();
	ClearWallOcclusionFade();
	ApplyOwnerMeshVisibility(false);
	for (UStaticMeshComponent* Plane : OuterMaskPlanes)
	{
		if (Plane)
		{
			Plane->DestroyComponent();
		}
	}
	OuterMaskPlanes.Empty();

	Super::EndPlay(EndPlayReason);
}

void UFCCameraComponent::InitializeCamera(USpringArmComponent* InSpringArm, UCameraComponent* InCamera)
{
	SpringArm = InSpringArm;
	Camera = InCamera;

	if (BaseCameraMode)
	{
		SetCameraMode(BaseCameraMode, true);
	}
}

void UFCCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (IsTopDown() && OwnerCharacter && OwnerCharacter->IsLocallyControlled())
	{
		UpdateTopDownRoomState(false, DeltaTime);
	}

	if (OwnerCharacter && OwnerCharacter->IsLocallyControlled())
	{
		UpdateWallOcclusionFade(DeltaTime);
	}

	if (!bIsBlending || !SpringArm || !Camera)
	{
		return;
	}

	BlendElapsed += DeltaTime;
	const float Alpha = (BlendDuration > 0.0f) ? FMath::Clamp(BlendElapsed / BlendDuration, 0.0f, 1.0f) : 1.0f;
	const float SmoothedAlpha = FMath::InterpEaseInOut(0.0f, 1.0f, Alpha, 2.0f);

	SpringArm->TargetArmLength = FMath::Lerp(StartArmLength, TargetArmLength, SmoothedAlpha);
	SpringArm->SocketOffset = FMath::Lerp(StartSocketOffset, TargetSocketOffset, SmoothedAlpha);
	SpringArm->TargetOffset = FMath::Lerp(StartTargetOffset, TargetTargetOffset, SmoothedAlpha);
	Camera->SetFieldOfView(FMath::Lerp(StartFOV, TargetFOV, SmoothedAlpha));

	if (Alpha >= 1.0f)
	{
		bIsBlending = false;
		CurrentCameraMode = TargetCameraMode;
		if (CurrentCameraMode)
		{
			ApplyDiscreteModeSettings(CurrentCameraMode);
		}
	}
}

void UFCCameraComponent::ToggleCameraMode()
{
	if (IsFirstPerson())
	{
		if (DefaultShoulderMode)
		{
			SetCameraMode(DefaultShoulderMode, false);
		}
		else if (DefaultTopDownMode)
		{
			SetCameraMode(DefaultTopDownMode, false);
		}
	}
	else if (IsTopDown())
	{
		if (DefaultFirstPersonMode)
		{
			SetCameraMode(DefaultFirstPersonMode, false);
		}
		else if (DefaultShoulderMode)
		{
			SetCameraMode(DefaultShoulderMode, false);
		}
	}
	else
	{
		if (DefaultTopDownMode)
		{
			SetCameraMode(DefaultTopDownMode, false);
		}
		else if (DefaultFirstPersonMode)
		{
			SetCameraMode(DefaultFirstPersonMode, false);
		}
	}
}

void UFCCameraComponent::SetCameraMode(UFCCameraModeDataAsset* NewMode, bool bImmediate)
{
	if (!NewMode)
	{
		return;
	}

	BaseCameraMode = NewMode;
	UFCCameraModeDataAsset* EffectiveMode = ResolveEffectiveCameraMode();

	if (EffectiveMode)
	{
		StartBlendToMode(EffectiveMode, bImmediate ? 0.0f : EffectiveMode->BlendTime);
	}
}

void UFCCameraComponent::PushCameraMode(UFCCameraModeDataAsset* ModeAsset, int32 Priority)
{
	if (!ModeAsset)
	{
		return;
	}

	// Remove duplicate if already present
	PopCameraMode(ModeAsset);

	FFCCameraModeStackEntry Entry;
	Entry.ModeAsset = ModeAsset;
	Entry.Priority = Priority;
	ModeStack.Add(Entry);

	// Sort so highest priority is last
	ModeStack.Sort([](const FFCCameraModeStackEntry& A, const FFCCameraModeStackEntry& B) {
		return A.Priority < B.Priority;
	});

	UFCCameraModeDataAsset* EffectiveMode = ResolveEffectiveCameraMode();
	if (EffectiveMode && EffectiveMode != CurrentCameraMode)
	{
		StartBlendToMode(EffectiveMode, EffectiveMode->BlendTime);
	}
}

void UFCCameraComponent::PopCameraMode(UFCCameraModeDataAsset* ModeAsset)
{
	if (!ModeAsset)
	{
		return;
	}

	const int32 InitialCount = ModeStack.Num();
	ModeStack.RemoveAll([ModeAsset](const FFCCameraModeStackEntry& Entry) {
		return Entry.ModeAsset == ModeAsset;
	});

	if (ModeStack.Num() != InitialCount)
	{
		UFCCameraModeDataAsset* EffectiveMode = ResolveEffectiveCameraMode();
		if (EffectiveMode && EffectiveMode != CurrentCameraMode)
		{
			StartBlendToMode(EffectiveMode, EffectiveMode->BlendTime);
		}
	}
}

bool UFCCameraComponent::IsFirstPerson() const
{
	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode : CurrentCameraMode;
	if (ActiveMode)
	{
		return ActiveMode == DefaultFirstPersonMode || (!ActiveMode->bRoomBoundedTopDown && ActiveMode->TargetArmLength <= 10.0f);
	}
	return false;
}

bool UFCCameraComponent::IsTopDown() const
{
	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode : CurrentCameraMode;
	if (ActiveMode)
	{
		return ActiveMode == DefaultTopDownMode || ActiveMode->bRoomBoundedTopDown;
	}
	return false;
}

UFCCameraModeDataAsset* UFCCameraComponent::ResolveEffectiveCameraMode() const
{
	if (ModeStack.Num() > 0)
	{
		return ModeStack.Last().ModeAsset;
	}
	return BaseCameraMode ? BaseCameraMode : DefaultShoulderMode;
}

void UFCCameraComponent::ApplyOwnerMeshVisibility(bool bHideMesh)
{
	if (!OwnerCharacter)
	{
		return;
	}

	auto SetPrimitiveHiddenForOwner = [bHideMesh](UPrimitiveComponent* PrimComp)
	{
		if (PrimComp)
		{
			PrimComp->SetOwnerNoSee(bHideMesh);
			PrimComp->bCastHiddenShadow = false;
		}
	};

	if (USkeletalMeshComponent* RootMesh = OwnerCharacter->GetMesh())
	{
		SetPrimitiveHiddenForOwner(RootMesh);

		TArray<USceneComponent*> ChildComponents;
		RootMesh->GetChildrenComponents(true, ChildComponents);
		for (USceneComponent* ChildComp : ChildComponents)
		{
			SetPrimitiveHiddenForOwner(Cast<UPrimitiveComponent>(ChildComp));
		}
	}

	TArray<AActor*> AttachedActors;
	OwnerCharacter->GetAttachedActors(AttachedActors);
	for (AActor* AttachedActor : AttachedActors)
	{
		if (!IsValid(AttachedActor))
		{
			continue;
		}
		TArray<UPrimitiveComponent*> PrimComps;
		AttachedActor->GetComponents<UPrimitiveComponent>(PrimComps);
		for (UPrimitiveComponent* PrimComp : PrimComps)
		{
			SetPrimitiveHiddenForOwner(PrimComp);
		}
	}
}

void UFCCameraComponent::ApplyDiscreteModeSettings(UFCCameraModeDataAsset* ModeAsset)
{
	if (!ModeAsset)
	{
		return;
	}

	if (OwnerCharacter)
	{
		OwnerCharacter->bUseControllerRotationYaw = ModeAsset->bUseControllerRotationYaw;

		if (UCharacterMovementComponent* MoveComp = OwnerCharacter->GetCharacterMovement())
		{
			const AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(OwnerCharacter);
			const bool bPreserveCardAim = PlayerChar && PlayerChar->IsAimingProjectileCard() && !ModeAsset->bUseControllerRotationYaw;
			MoveComp->bOrientRotationToMovement = bPreserveCardAim ? false : ModeAsset->bOrientRotationToMovement;
		}

		// Only toggle local mesh visibility for the locally controlled player
		if (OwnerCharacter->IsLocallyControlled())
		{
			ApplyOwnerMeshVisibility(ModeAsset->bHideCharacterMesh);
		}
	}

	if (SpringArm)
	{
		SpringArm->bDoCollisionTest = ModeAsset->bDoCollisionTest;
		SpringArm->bEnableCameraLag = ModeAsset->bEnableCameraLag;
		SpringArm->CameraLagSpeed = ModeAsset->CameraLagSpeed;
		SpringArm->bEnableCameraRotationLag = ModeAsset->bEnableCameraRotationLag;
		SpringArm->CameraRotationLagSpeed = ModeAsset->CameraRotationLagSpeed;

		const bool bTopDownMode = (ModeAsset == DefaultTopDownMode) || ModeAsset->bRoomBoundedTopDown;
		if (bTopDownMode)
		{
			SpringArm->bUsePawnControlRotation = false;
			SpringArm->SetUsingAbsoluteLocation(true);
			SpringArm->SetUsingAbsoluteRotation(true);
			SpringArm->SetWorldRotation(FRotator(ModeAsset->TopDownPitch, 0.0f, 0.0f));
			if (OwnerCharacter && OwnerCharacter->IsLocallyControlled())
			{
				UpdateTopDownRoomState(true, 0.0f);
			}
		}
		else
		{
			SpringArm->SetUsingAbsoluteLocation(false);
			SpringArm->SetUsingAbsoluteRotation(false);
			SpringArm->SetRelativeLocation(FVector::ZeroVector);
			SpringArm->SetRelativeRotation(FRotator::ZeroRotator);
			SpringArm->bUsePawnControlRotation = true;
			ClearTopDownRoomState();
			UpdateOuterMaskPlanes(false);
		}

		if (bTopDownMode || ModeAsset->bHideCharacterMesh || !ModeAsset->bEnableWallOcclusionFade)
		{
			ClearWallOcclusionFade();
		}
	}
}

void UFCCameraComponent::StartBlendToMode(UFCCameraModeDataAsset* TargetMode, float Duration)
{
	if (!TargetMode)
	{
		return;
	}

	TargetCameraMode = TargetMode;

	// Immediately apply rotation and collision settings to maintain responsive gameplay feel
	ApplyDiscreteModeSettings(TargetMode);

	if (Duration <= 0.0f || !SpringArm || !Camera)
	{
		bIsBlending = false;
		CurrentCameraMode = TargetMode;

		if (SpringArm)
		{
			SpringArm->TargetArmLength = TargetMode->TargetArmLength;
			SpringArm->SocketOffset = TargetMode->SocketOffset;
			SpringArm->TargetOffset = TargetMode->TargetOffset;
		}

		if (Camera)
		{
			Camera->SetFieldOfView(TargetMode->FieldOfView);
		}
		return;
	}

	// Capture current states as start values for smooth continuous interruption
	StartArmLength = SpringArm->TargetArmLength;
	StartSocketOffset = SpringArm->SocketOffset;
	StartTargetOffset = SpringArm->TargetOffset;
	StartFOV = Camera->FieldOfView;

	TargetArmLength = TargetMode->TargetArmLength;
	TargetSocketOffset = TargetMode->SocketOffset;
	TargetTargetOffset = TargetMode->TargetOffset;
	TargetFOV = TargetMode->FieldOfView;

	BlendElapsed = 0.0f;
	BlendDuration = Duration;
	bIsBlending = true;
}

FVector UFCCameraComponent::ComputeTopDownRoomOuterExtent(const AFCRoomBase* Room)
{
	if (!Room)
	{
		return FVector(1300.0f, 1300.0f, 900.0f);
	}

	const float DoorOffset = Room->GetDoorOffset();
	const float WallThickness = FMath::Max(0.0f, Room->GetWallThickness());
	const float WallHeight = FMath::Max(0.0f, Room->GetWallHeight());

	if (DoorOffset > KINDA_SMALL_NUMBER)
	{
		const float OuterHalf = DoorOffset + WallThickness;
		return FVector(OuterHalf, OuterHalf, WallHeight);
	}

	if (const UBoxComponent* BoundsBox = Room->GetRoomBoundsTrigger())
	{
		const FVector TriggerExtent = BoundsBox->GetScaledBoxExtent();
		const float RestorePadding = FMath::Max(0.0f, Room->GetTriggerBoundaryInset()) + WallThickness;
		return FVector(TriggerExtent.X + RestorePadding, TriggerExtent.Y + RestorePadding, WallHeight);
	}

	return FVector(1300.0f, 1300.0f, WallHeight);
}

float UFCCameraComponent::ComputeClampedTopDownArmLength(const UFCCameraModeDataAsset* ModeAsset, const FVector& RoomExtent, float AspectRatioOverride) const
{
	if (!ModeAsset)
	{
		return 1200.0f;
	}

	float AspectRatio = (AspectRatioOverride > 0.1f) ? AspectRatioOverride : (16.0f / 9.0f);
	if (AspectRatioOverride <= 0.1f)
	{
		if (const UWorld* World = GetWorld())
		{
			if (UGameViewportClient* ViewportClient = World->GetGameViewport())
			{
				FVector2D ViewportSize;
				ViewportClient->GetViewportSize(ViewportSize);
				if (ViewportSize.Y > 1.0f)
				{
					AspectRatio = ViewportSize.X / ViewportSize.Y;
				}
			}
		}
	}

	const float HalfHFOV = FMath::DegreesToRadians(FMath::Clamp(ModeAsset->FieldOfView, 30.0f, 120.0f) * 0.5f);
	const float TanHalfH = FMath::Max(0.01f, FMath::Tan(HalfHFOV));
	const float TanHalfV = FMath::Max(0.01f, TanHalfH / FMath::Max(0.1f, AspectRatio));

	const float Margin = FMath::Max(0.0f, ModeAsset->TopDownRoomMargin);
	const float VisibleHalfX = FMath::Max(100.0f, RoomExtent.X + Margin);
	const float VisibleHalfY = FMath::Max(100.0f, RoomExtent.Y + Margin);

	// With TopDown Yaw=0, camera Up aligns with +X and camera Right aligns with +Y.
	// Use Max (contain) + WallHeight perspective offset so all 4 walls and doorways remain inside the viewport.
	const float RequiredArmForX = VisibleHalfX / TanHalfV;
	const float RequiredArmForY = VisibleHalfY / TanHalfH;
	const float PerspectiveHeightOffset = FMath::Max(0.0f, RoomExtent.Z);
	const float RequiredBoundedArm = FMath::Max(RequiredArmForX, RequiredArmForY) + PerspectiveHeightOffset;

	return FMath::Max(ModeAsset->TargetArmLength, RequiredBoundedArm);
}

void UFCCameraComponent::UpdateTopDownRoomState(bool bImmediate, float DeltaTime)
{
	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode.Get() : CurrentCameraMode.Get();
	if (!ActiveMode || ((ActiveMode != DefaultTopDownMode) && !ActiveMode->bRoomBoundedTopDown) || !OwnerCharacter || !SpringArm)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AFCRoomBase* CurrentRoom = nullptr;
	if (UFCRoomVisibilitySubsystem* RoomVis = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
	{
		CurrentRoom = RoomVis->GetCurrentVisibleRoom();
		if (!CurrentRoom)
		{
			CurrentRoom = RoomVis->FindRoomContainingLocation(OwnerCharacter->GetActorLocation());
		}
	}

	if (CurrentRoom != ActiveTopDownRoom.Get())
	{
		if (AFCRoomBase* PrevRoom = ActiveTopDownRoom.Get())
		{
			PrevRoom->SetCeilingHiddenForTopDown(false);
		}
		ActiveTopDownRoom = CurrentRoom;
		if (CurrentRoom)
		{
			CurrentRoom->SetCeilingHiddenForTopDown(true);
		}
	}

	if (!CurrentRoom)
	{
		UpdateOuterMaskPlanes(false);
		return;
	}

	const FVector RoomCenter = CurrentRoom->GetActorLocation();
	const FVector RoomExtent = ComputeTopDownRoomOuterExtent(CurrentRoom);
	const float FloorZ = RoomCenter.Z;
	const FVector DesiredRootLocation(RoomCenter.X, RoomCenter.Y, FloorZ);

	if (bImmediate || DeltaTime <= 0.0f)
	{
		SpringArm->SetWorldLocation(DesiredRootLocation);
	}
	else
	{
		const FVector CurrentLoc = SpringArm->GetComponentLocation();
		SpringArm->SetWorldLocation(FMath::VInterpTo(CurrentLoc, DesiredRootLocation, DeltaTime, ActiveMode->TopDownRoomTransitionSpeed));
	}

	const float ClampedArm = ComputeClampedTopDownArmLength(ActiveMode, RoomExtent);
	if (bIsBlending)
	{
		TargetArmLength = ClampedArm;
	}
	else
	{
		SpringArm->TargetArmLength = ClampedArm;
	}

	const float MaskZ = FloorZ + CurrentRoom->GetWallHeight() + 5.0f;
	UpdateOuterMaskPlanes(true, RoomCenter, RoomExtent, MaskZ);
}

void UFCCameraComponent::ClearTopDownRoomState()
{
	if (AFCRoomBase* PrevRoom = ActiveTopDownRoom.Get())
	{
		PrevRoom->SetCeilingHiddenForTopDown(false);
	}
	ActiveTopDownRoom.Reset();
}

void UFCCameraComponent::UpdateOuterMaskPlanes(bool bShow, const FVector& RoomCenter, const FVector& RoomExtent, float MaskZ)
{
	if (!bShow)
	{
		for (UStaticMeshComponent* Plane : OuterMaskPlanes)
		{
			if (Plane)
			{
				Plane->SetVisibility(false);
			}
		}
		return;
	}

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return;
	}

	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode.Get() : CurrentCameraMode.Get();
	UMaterialInterface* MaskMaterial = ActiveMode ? ActiveMode->TopDownOuterMaskMaterial.Get() : nullptr;

	if (!MaskMaterial)
	{
		if (!DefaultBlackMaskMaterial)
		{
			if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
			{
				DefaultBlackMaskMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
				if (DefaultBlackMaskMaterial)
				{
					DefaultBlackMaskMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor::Black);
				}
			}
		}
		MaskMaterial = DefaultBlackMaskMaterial;
	}

	if (OuterMaskPlanes.Num() == 0)
	{
		UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (!PlaneMesh)
		{
			return;
		}

		for (int32 Index = 0; Index < 4; ++Index)
		{
			UStaticMeshComponent* PlaneComp = NewObject<UStaticMeshComponent>(OwnerActor);
			PlaneComp->SetStaticMesh(PlaneMesh);
			PlaneComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			PlaneComp->SetCastShadow(false);
			PlaneComp->SetUsingAbsoluteLocation(true);
			PlaneComp->SetUsingAbsoluteRotation(true);
			PlaneComp->SetUsingAbsoluteScale(true);
			PlaneComp->RegisterComponent();
			OuterMaskPlanes.Add(PlaneComp);
		}
	}

	// Each /Engine/BasicShapes/Plane is 100x100 UU; Scale 200 -> 20,000x20,000 UU (half = 10,000 UU)
	constexpr float PlaneHalfSize = 10000.0f;
	const FVector PlaneScale(200.0f, 200.0f, 1.0f);
	const FVector Offsets[4] = {
		FVector(RoomExtent.X + PlaneHalfSize, 0.0f, 0.0f),
		FVector(-(RoomExtent.X + PlaneHalfSize), 0.0f, 0.0f),
		FVector(0.0f, RoomExtent.Y + PlaneHalfSize, 0.0f),
		FVector(0.0f, -(RoomExtent.Y + PlaneHalfSize), 0.0f)
	};

	for (int32 Index = 0; Index < 4 && Index < OuterMaskPlanes.Num(); ++Index)
	{
		if (UStaticMeshComponent* PlaneComp = OuterMaskPlanes[Index])
		{
			if (MaskMaterial)
			{
				PlaneComp->SetMaterial(0, MaskMaterial);
			}
			PlaneComp->SetWorldLocation(FVector(RoomCenter.X + Offsets[Index].X, RoomCenter.Y + Offsets[Index].Y, MaskZ));
			PlaneComp->SetWorldRotation(FRotator::ZeroRotator);
			PlaneComp->SetWorldScale3D(PlaneScale);
			PlaneComp->SetVisibility(true);
		}
	}
}

uint8 UFCCameraComponent::ComputeOccludingWallMask(const AFCRoomBase* Room, const FVector& CameraWorldLoc, const FVector& TargetWorldLoc, float NearWallMargin)
{
	if (!Room)
	{
		return 0;
	}

	const FTransform RoomTransform = Room->GetActorTransform();
	const FVector LocalCam = RoomTransform.InverseTransformPositionNoScale(CameraWorldLoc);
	const FVector LocalTarget = RoomTransform.InverseTransformPositionNoScale(TargetWorldLoc);
	const float Threshold = FMath::Max(0.0f, Room->GetDoorOffset() - FMath::Max(0.0f, NearWallMargin));

	uint8 Mask = 0;

	if (LocalCam.Y >= Threshold && LocalTarget.Y < LocalCam.Y)
	{
		Mask |= EFCDungeonDoor::North;
	}
	if (LocalCam.Y <= -Threshold && LocalTarget.Y > LocalCam.Y)
	{
		Mask |= EFCDungeonDoor::South;
	}
	if (LocalCam.X >= Threshold && LocalTarget.X < LocalCam.X)
	{
		Mask |= EFCDungeonDoor::East;
	}
	if (LocalCam.X <= -Threshold && LocalTarget.X > LocalCam.X)
	{
		Mask |= EFCDungeonDoor::West;
	}

	return Mask;
}

void UFCCameraComponent::UpdateWallOcclusionFade(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !OwnerCharacter || !Camera)
	{
		return;
	}

	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode.Get() : CurrentCameraMode.Get();
	if (!ActiveMode || !ActiveMode->bEnableWallOcclusionFade || IsFirstPerson() || IsTopDown())
	{
		ClearWallOcclusionFade();
		return;
	}

	AFCRoomBase* CurrentRoom = nullptr;
	if (UFCRoomVisibilitySubsystem* RoomVis = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
	{
		CurrentRoom = RoomVis->GetCurrentVisibleRoom();
		if (!CurrentRoom)
		{
			CurrentRoom = RoomVis->FindRoomContainingLocation(OwnerCharacter->GetActorLocation());
		}
	}

	if (CurrentRoom != ActiveWallFadeRoom.Get())
	{
		if (AFCRoomBase* PrevRoom = ActiveWallFadeRoom.Get())
		{
			PrevRoom->ResetAllWallOpacities();
		}
		ActiveWallFadeRoom = CurrentRoom;
		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			CurrentWallDirectionOpacities[DirIdx] = 1.0f;
		}
	}

	const FVector CameraLoc = Camera->GetComponentLocation();
	const FVector TargetLoc = OwnerCharacter->GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
	const float TargetFadeOpacity = FMath::Clamp(ActiveMode->WallFadeTargetOpacity, 0.0f, 1.0f);
	const float InterpSpeed = FMath::Max(0.5f, ActiveMode->WallFadeInterpSpeed);

	// 1. Directional perimeter wall fade for the current room
	if (CurrentRoom)
	{
		const uint8 OccludingMask = ComputeOccludingWallMask(CurrentRoom, CameraLoc, TargetLoc);
		const uint8 AllDirs[4] = {
			EFCDungeonDoor::North,
			EFCDungeonDoor::South,
			EFCDungeonDoor::East,
			EFCDungeonDoor::West
		};

		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			const float DesiredOpacity = (OccludingMask & AllDirs[DirIdx]) ? TargetFadeOpacity : 1.0f;
			if (DeltaTime > 0.0f)
			{
				CurrentWallDirectionOpacities[DirIdx] = FMath::FInterpTo(
					CurrentWallDirectionOpacities[DirIdx], DesiredOpacity, DeltaTime, InterpSpeed);
				if (FMath::Abs(CurrentWallDirectionOpacities[DirIdx] - DesiredOpacity) <= 0.005f)
				{
					CurrentWallDirectionOpacities[DirIdx] = DesiredOpacity;
				}
			}
			else
			{
				CurrentWallDirectionOpacities[DirIdx] = DesiredOpacity;
			}
		}

		CurrentRoom->SetAllWallDirectionOpacities(
			CurrentWallDirectionOpacities[0],
			CurrentWallDirectionOpacities[1],
			CurrentWallDirectionOpacities[2],
			CurrentWallDirectionOpacities[3]
		);
	}

	// 2. Interior cover/wall sweep check between camera and player
	TSet<TWeakObjectPtr<UStaticMeshComponent>> CurrentlyOccludingInterior;
	TArray<FHitResult> HitResults;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(FCWallOcclusionFade), false, OwnerCharacter);
	const float TraceRadius = FMath::Max(1.0f, ActiveMode->WallFadeTraceRadius);

	if (World->SweepMultiByChannel(HitResults, CameraLoc, TargetLoc, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(TraceRadius), QueryParams))
	{
		for (const FHitResult& Hit : HitResults)
		{
			AActor* HitActor = Hit.GetActor();
			if (!IsValid(HitActor) || HitActor == CurrentRoom)
			{
				continue;
			}

			if (AFCDestructibleWall* DestructibleWall = Cast<AFCDestructibleWall>(HitActor))
			{
				if (!DestructibleWall->IsWallDestroyed() && (!CurrentRoom || !CurrentRoom->GetSecretWalls().Contains(DestructibleWall)))
				{
					if (UStaticMeshComponent* IntactComp = DestructibleWall->GetIntactWallMeshComponent())
					{
						CurrentlyOccludingInterior.Add(IntactComp);
					}
				}
			}
			else if (AFCWallBase* LegacyWall = Cast<AFCWallBase>(HitActor))
			{
				if (!CurrentRoom || !CurrentRoom->GetSpawnedWalls().Contains(LegacyWall))
				{
					if (UStaticMeshComponent* WallComp = LegacyWall->GetWallMeshComponent())
					{
						CurrentlyOccludingInterior.Add(WallComp);
					}
				}
			}
			else if (AFCDoorBase* HitDoor = Cast<AFCDoorBase>(HitActor))
			{
				const bool bManagedByCurrentRoom = CurrentRoom && (HitDoor->GetConnectedRoomA() == CurrentRoom || HitDoor->GetConnectedRoomB() == CurrentRoom);
				if (!bManagedByCurrentRoom)
				{
					TArray<UStaticMeshComponent*> DoorMeshes;
					HitDoor->GetComponents<UStaticMeshComponent>(DoorMeshes);
					for (UStaticMeshComponent* DoorComp : DoorMeshes)
					{
						if (DoorComp && DoorComp != HitDoor->GetPassageFloorMeshComponent())
						{
							CurrentlyOccludingInterior.Add(DoorComp);
						}
					}
				}
			}
		}
	}

	for (const TWeakObjectPtr<UStaticMeshComponent>& CompPtr : CurrentlyOccludingInterior)
	{
		if (!FadedInteriorMeshes.Contains(CompPtr))
		{
			FadedInteriorMeshes.Add(CompPtr, 1.0f);
		}
	}

	for (auto It = FadedInteriorMeshes.CreateIterator(); It; ++It)
	{
		UStaticMeshComponent* Comp = It.Key().Get();
		if (!IsValid(Comp))
		{
			It.RemoveCurrent();
			continue;
		}

		const bool bStillOccluding = CurrentlyOccludingInterior.Contains(It.Key());
		const float DesiredOpacity = bStillOccluding ? TargetFadeOpacity : 1.0f;
		float& CurrentOpacity = It.Value();

		if (DeltaTime > 0.0f)
		{
			CurrentOpacity = FMath::FInterpTo(CurrentOpacity, DesiredOpacity, DeltaTime, InterpSpeed);
			if (FMath::Abs(CurrentOpacity - DesiredOpacity) <= 0.005f)
			{
				CurrentOpacity = DesiredOpacity;
			}
		}
		else
		{
			CurrentOpacity = DesiredOpacity;
		}

		Comp->SetCustomPrimitiveDataFloat(0, FMath::Clamp(1.0f - CurrentOpacity, 0.0f, 1.0f));
		Comp->SetHiddenInGame(CurrentOpacity <= 0.05f);

		if (!bStillOccluding && CurrentOpacity >= 0.995f)
		{
			Comp->SetCustomPrimitiveDataFloat(0, 0.0f);
			Comp->SetHiddenInGame(false);
			It.RemoveCurrent();
		}
	}
}

void UFCCameraComponent::ClearWallOcclusionFade()
{
	if (AFCRoomBase* PrevRoom = ActiveWallFadeRoom.Get())
	{
		PrevRoom->ResetAllWallOpacities();
	}
	ActiveWallFadeRoom.Reset();

	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		CurrentWallDirectionOpacities[DirIdx] = 1.0f;
	}

	for (const TPair<TWeakObjectPtr<UStaticMeshComponent>, float>& Pair : FadedInteriorMeshes)
	{
		if (UStaticMeshComponent* Comp = Pair.Key.Get())
		{
			Comp->SetCustomPrimitiveDataFloat(0, 0.0f);
			Comp->SetHiddenInGame(false);
		}
	}
	FadedInteriorMeshes.Empty();
}

bool UFCCameraComponent::IsInteriorComponentFaded(const UPrimitiveComponent* Component, float OpacityThreshold) const
{
	const UStaticMeshComponent* StaticMeshComp = Cast<UStaticMeshComponent>(Component);
	if (!StaticMeshComp)
	{
		return false;
	}

	if (const float* Opacity = FadedInteriorMeshes.Find(TWeakObjectPtr<UStaticMeshComponent>(const_cast<UStaticMeshComponent*>(StaticMeshComp))))
	{
		return *Opacity < OpacityThreshold;
	}

	return false;
}
