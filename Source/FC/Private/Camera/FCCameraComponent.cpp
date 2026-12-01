#include "Camera/FCCameraComponent.h"
#include "Camera/FCCameraModeDataAsset.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Map/FCRoomBase.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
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
		BaseCameraMode = DefaultFirstPersonMode ? DefaultFirstPersonMode : DefaultShoulderMode;
	}

	if (BaseCameraMode)
	{
		SetCameraMode(BaseCameraMode, true);
	}
}

void UFCCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearTopDownRoomState();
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
		if (OwnerCharacter->IsLocallyControlled() && OwnerCharacter->GetMesh())
		{
			OwnerCharacter->GetMesh()->SetOwnerNoSee(ModeAsset->bHideCharacterMesh);
			OwnerCharacter->GetMesh()->bCastHiddenShadow = true;
		}
	}

	if (SpringArm)
	{
		SpringArm->bDoCollisionTest = ModeAsset->bDoCollisionTest;
		SpringArm->bEnableCameraLag = ModeAsset->bEnableCameraLag;
		SpringArm->CameraLagSpeed = ModeAsset->CameraLagSpeed;
		SpringArm->bEnableCameraRotationLag = ModeAsset->bEnableCameraRotationLag;
		SpringArm->CameraRotationLagSpeed = ModeAsset->CameraRotationLagSpeed;

		if (ModeAsset->bRoomBoundedTopDown)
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

float UFCCameraComponent::ComputeClampedTopDownArmLength(const UFCCameraModeDataAsset* ModeAsset, const FVector& RoomExtent) const
{
	if (!ModeAsset)
	{
		return 1200.0f;
	}

	float AspectRatio = 16.0f / 9.0f;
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

	const float HalfHFOV = FMath::DegreesToRadians(FMath::Clamp(ModeAsset->FieldOfView, 30.0f, 120.0f) * 0.5f);
	const float TanHalfH = FMath::Max(0.01f, FMath::Tan(HalfHFOV));
	const float TanHalfV = FMath::Max(0.01f, TanHalfH / FMath::Max(0.1f, AspectRatio));

	const float Margin = FMath::Max(0.0f, ModeAsset->TopDownRoomMargin);
	const float UsableHalfX = FMath::Max(100.0f, RoomExtent.X - Margin);
	const float UsableHalfY = FMath::Max(100.0f, RoomExtent.Y - Margin);

	// With TopDown Yaw=0, camera Up aligns with +X and camera Right aligns with +Y
	const float MaxArmForX = UsableHalfX / TanHalfV;
	const float MaxArmForY = UsableHalfY / TanHalfH;
	const float MaxBoundedArm = FMath::Min(MaxArmForX, MaxArmForY);

	return FMath::Min(ModeAsset->TargetArmLength, MaxBoundedArm);
}

void UFCCameraComponent::UpdateTopDownRoomState(bool bImmediate, float DeltaTime)
{
	const UFCCameraModeDataAsset* ActiveMode = TargetCameraMode ? TargetCameraMode.Get() : CurrentCameraMode.Get();
	if (!ActiveMode || !ActiveMode->bRoomBoundedTopDown || !OwnerCharacter || !SpringArm)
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

	const UBoxComponent* BoundsBox = CurrentRoom->GetRoomBoundsTrigger();
	const FVector RoomCenter = BoundsBox ? BoundsBox->GetComponentLocation() : CurrentRoom->GetActorLocation();
	const FVector RoomExtent = BoundsBox ? BoundsBox->GetScaledBoxExtent() : FVector(1200.0f, 1200.0f, 300.0f);
	const float FloorZ = CurrentRoom->GetActorLocation().Z;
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
