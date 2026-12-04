#include "Controller/Player/FCPlayerController.h"
#include "Controller/Player/FCCardTargetingComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Card/FCCardDeckComponent.h"
#include "Game/FCPlayerState.h"
#include "UI/View/FCHUDWidget.h"
#include "UI/View/FCHandWidget.h"
#include "UI/ViewModel/FCHUDViewModel.h"
#include "UI/ViewModel/FCStatusToggleContainerViewModel.h"
#include "UI/Data/FCStatusToggleTypes.h"
#include "UI/Presenter/FCStatusPresenterComponent.h"
#include "UI/Presenter/FCHUDPresenterComponent.h"
#include "Character/FCCharacterBase.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Camera/FCCameraComponent.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Data/Card/FCCardDataAsset.h"
#include "Data/Card/FCCardSubsystem.h"
#include "Data/Class/FCClassTypes.h"
#include "Data/FCGameplayTags.h"
#include "Card/Policies/FCCardTargetPolicyBase.h"
#include "Card/Effects/FCCardEffects.h"
#include "Combat/Projectile/FCProjectileBase.h"
#include "Combat/Projectile/FCProjectileDataAsset.h"
#include "Gameplay/FCCardPickupActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"

AFCPlayerController::AFCPlayerController()
{
	bShowMouseCursor = false;
	DefaultMouseCursor = EMouseCursor::Default;
	bAutoEnableCardCombatInputMode = true;

	StatusPresenterComponent = CreateDefaultSubobject<UFCStatusPresenterComponent>(TEXT("StatusPresenterComponent"));
	HUDPresenterComponent = CreateDefaultSubobject<UFCHUDPresenterComponent>(TEXT("HUDPresenterComponent"));
	CardTargetingComponent = CreateDefaultSubobject<UFCCardTargetingComponent>(TEXT("CardTargetingComponent"));
}

AFCPlayerController::~AFCPlayerController() = default;

void AFCPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (CardTargetingComponent)
	{
		CardTargetingComponent->ConfigureTargetingParams(
			bAutoTargetAttackablesOnProjectileCards,
			ProjectileTargetMaxRange,
			ProjectileTargetHalfAngleDegrees,
			ProjectileTargetProximityRadius);
	}

	InitializeDefaultMappingContext();

	if (IsLocalPlayerController())
	{
		SetupHUD();
	}
}

void AFCPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AFCPlayerController::OnNumberKey1Pressed);
		InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AFCPlayerController::OnNumberKey2Pressed);
		InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AFCPlayerController::OnNumberKey3Pressed);
		InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AFCPlayerController::OnNumberKey4Pressed);
		InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AFCPlayerController::OnNumberKey5Pressed);
		InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AFCPlayerController::OnNumberKey6Pressed);
		InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AFCPlayerController::OnNumberKey7Pressed);
		InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AFCPlayerController::OnNumberKey8Pressed);
		InputComponent->BindKey(EKeys::Nine, IE_Pressed, this, &AFCPlayerController::OnNumberKey9Pressed);
		InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &AFCPlayerController::OnNumberKey0Pressed);

		InputComponent->BindKey(EKeys::NumPadOne, IE_Pressed, this, &AFCPlayerController::OnNumberKey1Pressed);
		InputComponent->BindKey(EKeys::NumPadTwo, IE_Pressed, this, &AFCPlayerController::OnNumberKey2Pressed);
		InputComponent->BindKey(EKeys::NumPadThree, IE_Pressed, this, &AFCPlayerController::OnNumberKey3Pressed);
		InputComponent->BindKey(EKeys::NumPadFour, IE_Pressed, this, &AFCPlayerController::OnNumberKey4Pressed);
		InputComponent->BindKey(EKeys::NumPadFive, IE_Pressed, this, &AFCPlayerController::OnNumberKey5Pressed);
		InputComponent->BindKey(EKeys::NumPadSix, IE_Pressed, this, &AFCPlayerController::OnNumberKey6Pressed);
		InputComponent->BindKey(EKeys::NumPadSeven, IE_Pressed, this, &AFCPlayerController::OnNumberKey7Pressed);
		InputComponent->BindKey(EKeys::NumPadEight, IE_Pressed, this, &AFCPlayerController::OnNumberKey8Pressed);
		InputComponent->BindKey(EKeys::NumPadNine, IE_Pressed, this, &AFCPlayerController::OnNumberKey9Pressed);
		InputComponent->BindKey(EKeys::NumPadZero, IE_Pressed, this, &AFCPlayerController::OnNumberKey0Pressed);

		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AFCPlayerController::OnLeftMouseButtonPressed);
		InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AFCPlayerController::OnRightMouseButtonPressed);
		InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AFCPlayerController::OnRightMouseButtonPressed);
	}
}

void AFCPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (IsLocalPlayerController())
	{
		SetupHUD();
	}
}

void AFCPlayerController::OnUnPossess()
{
	EndCardAiming();
	if (HUDPresenterComponent)
	{
		HUDPresenterComponent->UnbindAttributeListeners(StatusPresenterComponent);
	}
	Super::OnUnPossess();
}

void AFCPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndCardAiming();
	DestroyGroundAimIndicator();
	if (HUDPresenterComponent)
	{
		HUDPresenterComponent->UnbindAttributeListeners(StatusPresenterComponent);
	}
	Super::EndPlay(EndPlayReason);
}

void AFCPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (!IsLocalPlayerController() || !ActiveAimingCard.IsValid())
	{
		return;
	}

	AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(GetPawn());
	if (!PlayerChar || PlayerChar->IsDead())
	{
		EndCardAiming();
		return;
	}

	float TargetYaw = 0.0f;
	if (ResolveCardAimAndSyncHUD(ActiveAimingCard.Get(), TargetYaw))
	{
		PlayerChar->UpdateCardAimYaw(TargetYaw);
	}
}

void AFCPlayerController::AcknowledgePossession(APawn* P)
{
	Super::AcknowledgePossession(P);

	if (IsLocalPlayerController())
	{
		SetupHUD();
	}
}

void AFCPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	if (IsLocalPlayerController())
	{
		SetupHUD();
	}
}

void AFCPlayerController::SetupHUD()
{
	if (!IsLocalPlayerController() || !HUDWidgetClass || !HUDPresenterComponent)
	{
		return;
	}

	HUDPresenterComponent->SetupHUD(HUDWidgetClass, StatusPresenterComponent);
	HUDWidget = HUDPresenterComponent->GetHUDWidget();
	HUDViewModel = HUDPresenterComponent->GetHUDViewModel();

	if (bAutoEnableCardCombatInputMode)
	{
		SetCardCombatInputMode(true);
	}
}

UFCHUDWidget* AFCPlayerController::GetHUDWidget() const
{
	return HUDPresenterComponent ? HUDPresenterComponent->GetHUDWidget() : HUDWidget.Get();
}

UFCHUDViewModel* AFCPlayerController::GetHUDViewModel() const
{
	return HUDPresenterComponent ? HUDPresenterComponent->GetHUDViewModel() : HUDViewModel.Get();
}

void AFCPlayerController::InitializeDefaultMappingContext()
{
	if (IsLocalPlayerController())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			if (DefaultMappingContext)
			{
				Subsystem->AddMappingContext(DefaultMappingContext, DefaultMappingPriority);
			}
		}
	}
}

void AFCPlayerController::SwitchMappingContext(UInputMappingContext* NewContext, int32 Priority)
{
	if (!IsLocalPlayerController() || !NewContext)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Subsystem->ClearAllMappings();
		Subsystem->AddMappingContext(NewContext, Priority);
	}
}

void AFCPlayerController::SetCardCombatInputMode(bool bEnableCardMode)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (bEnableCardMode)
	{
		bShowMouseCursor = true;
		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);

		if (CardCombatMappingContext)
		{
			SwitchMappingContext(CardCombatMappingContext, CardCombatMappingPriority);
		}
	}
	else
	{
		bShowMouseCursor = false;
		FInputModeGameOnly InputMode;
		SetInputMode(InputMode);

		if (DefaultMappingContext)
		{
			SwitchMappingContext(DefaultMappingContext, DefaultMappingPriority);
		}
	}
}

void AFCPlayerController::BeginCardAiming(const UFCCardDataAsset* CardAsset)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (!CardAsset || !CardAsset->GameplayData.SpawnsProjectile())
	{
		EndCardAiming();
		return;
	}

	AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(GetPawn());
	if (!PlayerChar || PlayerChar->IsDead())
	{
		EndCardAiming();
		return;
	}

	ActiveAimingCard = CardAsset;

	float InitialYaw = static_cast<float>(PlayerChar->GetActorRotation().Yaw);
	ResolveCardAimAndSyncHUD(CardAsset, InitialYaw);
	PlayerChar->StartCardAiming(InitialYaw);
}

void AFCPlayerController::EndCardAiming()
{
	ActiveAimingCard.Reset();
	HideGroundAimIndicator();

	if (AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(GetPawn()))
	{
		PlayerChar->StopCardAiming();
	}

	if (UFCHUDWidget* ActiveHUD = GetHUDWidget())
	{
		ActiveHUD->ClearCardAimDisplay();
	}

	if (UFCHUDViewModel* ActiveVM = GetHUDViewModel())
	{
		ActiveVM->SetCardAimState(false, false, false);
	}
}

void AFCPlayerController::ResolveCardAimPalette(
	const UFCCardDataAsset* CardAsset,
	bool bHasLockedTarget,
	bool bIsAligned,
	FLinearColor& OutPrimaryColor,
	FLinearColor& OutCoreColor) const
{
	bool bHasElementColor = false;
	FLinearColor ElementColor = GroundArrowAlignedColor;

	if (CardAsset)
	{
		for (const FGameplayTag& ElemTag : CardAsset->GameplayData.ElementTags)
		{
			if (ElemTag.IsValid() && ElemTag != FCGameplayTags::Element_None)
			{
				ElementColor = FCClassTraitUtils::GetElementColor(ElemTag, this);
				bHasElementColor = true;
				break;
			}
		}
	}

	if (bHasLockedTarget)
	{
		OutPrimaryColor = bHasElementColor
			? FMath::Lerp(GroundArrowLockedColor, ElementColor, 0.22f)
			: GroundArrowLockedColor;
		OutPrimaryColor.A = GroundArrowLockedColor.A;
		OutCoreColor = FMath::Lerp(GroundArrowCoreColor, FLinearColor(1.0f, 0.96f, 0.84f, 1.0f), 0.45f);
		OutCoreColor.A = 1.0f;
	}
	else if (bIsAligned)
	{
		if (bHasElementColor)
		{
			// Lift element hue with warm gilded amber to harmonize with the dark-fantasy card art
			OutPrimaryColor = FMath::Lerp(ElementColor, FLinearColor(1.0f, 0.68f, 0.22f, 1.0f), 0.28f);
			OutPrimaryColor.A = GroundArrowAlignedColor.A;
			OutCoreColor = FMath::Lerp(GroundArrowCoreColor, ElementColor, 0.15f);
			OutCoreColor.A = 1.0f;
		}
		else
		{
			OutPrimaryColor = GroundArrowAlignedColor;
			OutCoreColor = GroundArrowCoreColor;
		}
	}
	else
	{
		OutPrimaryColor = bHasElementColor
			? FMath::Lerp(GroundArrowDefaultColor, ElementColor, 0.35f)
			: GroundArrowDefaultColor;
		OutPrimaryColor.A = GroundArrowDefaultColor.A;
		OutCoreColor = FMath::Lerp(GroundArrowCoreColor, GroundArrowDefaultColor, 0.25f);
		OutCoreColor.A = 0.92f;
	}
}

bool AFCPlayerController::ResolveCardAimAndSyncHUD(const UFCCardDataAsset* CardAsset, float& OutAimYaw)
{
	const AFCPlayerCharacter* PlayerChar = Cast<AFCPlayerCharacter>(GetPawn());
	if (!PlayerChar)
	{
		return false;
	}

	const FFCCardTargetInfo TargetInfo = ResolveCardTargetUnderCursor(CardAsset);
	const bool bHasLockedTarget = TargetInfo.TargetActor.IsValid();

	FVector TargetWorldPos = static_cast<FVector>(TargetInfo.TargetLocation);
	if (bHasLockedTarget)
	{
		if (const IFCCombatTargetInterface* TargetCombat = Cast<IFCCombatTargetInterface>(TargetInfo.TargetActor.Get()))
		{
			TargetWorldPos = TargetCombat->GetCombatAimLocation();
		}
		else
		{
			TargetWorldPos = TargetInfo.TargetActor->GetActorLocation();
		}
	}

	bool bComputedYaw = false;
	if (!TargetWorldPos.IsZero())
	{
		const FVector Dir2D = (TargetWorldPos - PlayerChar->GetActorLocation()).GetSafeNormal2D();
		if (!Dir2D.IsNearlyZero())
		{
			OutAimYaw = static_cast<float>(Dir2D.Rotation().Yaw);
			bComputedYaw = true;
		}
	}

	// Build DPI-aware HUD aiming overlay snapshot from the same single target query (reusing cached buffers)
	if (!CachedAimDisplayData)
	{
		CachedAimDisplayData = MakeUnique<FFCCardAimDisplayData>();
	}
	FFCCardAimDisplayData& AimData = *CachedAimDisplayData;
	AimData.ResetForFrame();
	AimData.bIsAiming = true;
	AimData.bHasLockedTarget = bHasLockedTarget;
	AimData.bIsFirstPerson = PlayerChar->GetCameraModeComponent() && PlayerChar->GetCameraModeComponent()->IsFirstPerson();

	const float CurrentYaw = static_cast<float>(PlayerChar->GetActorRotation().Yaw);
	AimData.bIsAligned = bComputedYaw && (FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentYaw, OutAimYaw)) <= 8.0f);

	const FVector MuzzleOrigin = PlayerChar->GetCombatAimLocation() + (PlayerChar->GetActorForwardVector() * 80.0f);
	const float PreviewDist = !TargetWorldPos.IsZero()
		? FMath::Clamp(FVector::Dist2D(MuzzleOrigin, TargetWorldPos), 250.0f, 1500.0f)
		: 1000.0f;

	// Compute actual launch forward vector (current Yaw + forward-cone Pitch compensation)
	FRotator LaunchRot(0.0f, CurrentYaw, 0.0f);
	if (!TargetWorldPos.IsZero())
	{
		const FVector ToTarget = TargetWorldPos - MuzzleOrigin;
		const FVector Forward2D = PlayerChar->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToTarget2D = ToTarget.GetSafeNormal2D();
		const float HorizontalDist = ToTarget.Size2D();
		if (bHasLockedTarget && !Forward2D.IsNearlyZero() && !ToTarget2D.IsNearlyZero() && HorizontalDist > 10.0f)
		{
			if (FVector::DotProduct(Forward2D, ToTarget2D) >= 0.7071f)
			{
				LaunchRot.Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Z, HorizontalDist)), -35.0f, 35.0f);
			}
		}
	}
	const FVector ForwardEndWorld = MuzzleOrigin + LaunchRot.Vector() * PreviewDist;

	AimData.bOriginOnScreen = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(this, MuzzleOrigin, AimData.AimOriginWidgetPos, true);
	AimData.bForwardEndOnScreen = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(this, ForwardEndWorld, AimData.ForwardEndWidgetPos, true);
	if (!TargetWorldPos.IsZero())
	{
		AimData.bTargetOnScreen = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(this, TargetWorldPos, AimData.TargetWidgetPos, true);
	}

	FLinearColor PrimaryAimColor = GroundArrowDefaultColor;
	FLinearColor CoreAimColor = GroundArrowCoreColor;
	ResolveCardAimPalette(CardAsset, AimData.bHasLockedTarget, AimData.bIsAligned, PrimaryAimColor, CoreAimColor);
	AimData.bUseCustomTint = true;
	AimData.PrimaryTint = PrimaryAimColor;
	AimData.CoreTint = CoreAimColor;

	UpdateGroundAimIndicator(
		PlayerChar,
		CardAsset,
		TargetWorldPos,
		TargetInfo.TargetActor.Get(),
		AimData.bHasLockedTarget,
		AimData.bIsAligned,
		PrimaryAimColor,
		CoreAimColor);

	if (UFCHUDWidget* ActiveHUD = GetHUDWidget())
	{
		ActiveHUD->UpdateCardAimDisplay(AimData);
	}

	if (UFCHUDViewModel* ActiveVM = GetHUDViewModel())
	{
		ActiveVM->SetCardAimState(true, AimData.bHasLockedTarget, AimData.bIsAligned);
	}

	return bComputedYaw;
}

void AFCPlayerController::ResolveProjectileAimMetrics(
	const UFCCardDataAsset* CardAsset,
	float& OutLaneWidth,
	float& OutMaxLength,
	bool& bOutIsPiercing) const
{
	OutLaneWidth = FMath::Max(24.0f, GroundAimWidth);
	OutMaxLength = FMath::Max(GroundAimStartOffset + GroundAimMinVisibleLength + 20.0f, GroundAimMaxLength);
	bOutIsPiercing = false;

	if (!CardAsset)
	{
		return;
	}

	const UFCProjectileDataAsset* ProjData = CardAsset->GameplayData.ProjectileDataAsset.Get();
	if (!ProjData && !CardAsset->GameplayData.ProjectileDataAsset.IsNull())
	{
		ProjData = CardAsset->GameplayData.ProjectileDataAsset.LoadSynchronous();
	}

	if (!ProjData)
	{
		for (const TInstancedStruct<FFCCardEffectBase>& EffectStruct : CardAsset->GameplayData.PlayEffects)
		{
			if (const FFCCardEffect_SpawnProjectile* SpawnEffect = EffectStruct.GetPtr<FFCCardEffect_SpawnProjectile>())
			{
				ProjData = SpawnEffect->ProjectileDataAsset.Get();
				if (!ProjData && !SpawnEffect->ProjectileDataAsset.IsNull())
				{
					ProjData = SpawnEffect->ProjectileDataAsset.LoadSynchronous();
				}
				if (ProjData)
				{
					break;
				}
			}
		}
	}

	if (!ProjData)
	{
		return;
	}

	bOutIsPiercing = ProjData->bPiercing;

	if (ProjData->AimIndicatorWidth > 0.0f)
	{
		OutLaneWidth = FMath::Max(24.0f, ProjData->AimIndicatorWidth);
	}
	else if (ProjData->ProjectileClass)
	{
		if (const AFCProjectileBase* ProjCDO = ProjData->ProjectileClass->GetDefaultObject<AFCProjectileBase>())
		{
			if (const USphereComponent* ColComp = ProjCDO->GetCollisionComponent())
			{
				const float ScaledRadius = ColComp->GetScaledSphereRadius();
				if (ScaledRadius > 0.0f)
				{
					OutLaneWidth = FMath::Max(24.0f, ScaledRadius * 2.0f);
				}
			}
		}
	}

	if (ProjData->AimIndicatorMaxLength > 0.0f)
	{
		OutMaxLength = FMath::Max(GroundAimStartOffset + GroundAimMinVisibleLength + 20.0f, ProjData->AimIndicatorMaxLength);
	}
	else if (ProjData->LaunchSpeed > 0.0f && ProjData->LifeSpan > 0.0f)
	{
		const float FlightRange = ProjData->LaunchSpeed * ProjData->LifeSpan;
		OutMaxLength = FMath::Max(
			GroundAimStartOffset + GroundAimMinVisibleLength + 20.0f,
			FMath::Min(GroundAimMaxLength, FlightRange));
	}
}

void AFCPlayerController::UpdateGroundAimIndicator(
	const AFCPlayerCharacter* PlayerChar,
	const UFCCardDataAsset* CardAsset,
	const FVector& TargetWorldPos,
	const AActor* LockedTargetActor,
	bool bHasLockedTarget,
	bool bIsAligned,
	const FLinearColor& PrimaryColor,
	const FLinearColor& CoreColor)
{
	if (!IsLocalPlayerController() || !PlayerChar)
	{
		HideGroundAimIndicator();
		return;
	}

	const FVector Forward2D = PlayerChar->GetActorForwardVector().GetSafeNormal2D();
	if (Forward2D.IsNearlyZero())
	{
		HideGroundAimIndicator();
		return;
	}

	const FVector PlayerLoc = PlayerChar->GetActorLocation();

	// Point straight lane toward target/cursor direction inside the forward +/- 60 deg cone (matches FCGA_SpawnProjectile)
	FVector AimDir2D = Forward2D;
	if (!TargetWorldPos.IsZero())
	{
		const FVector CandidateDir = (TargetWorldPos - PlayerLoc).GetSafeNormal2D();
		if (!CandidateDir.IsNearlyZero() && FVector::DotProduct(Forward2D, CandidateDir) >= 0.5f)
		{
			AimDir2D = CandidateDir;
		}
	}

	float HalfHeight = 88.0f;
	if (const UCapsuleComponent* Capsule = PlayerChar->GetCapsuleComponent())
	{
		HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	}

	float LaneWidth = GroundAimWidth;
	float MaxLength = GroundAimMaxLength;
	bool bIsPiercing = false;
	ResolveProjectileAimMetrics(CardAsset, LaneWidth, MaxLength, bIsPiercing);

	const float StartGroundZ = PlayerLoc.Z - HalfHeight + GroundAimZOffset;
	float EffectiveLength = MaxLength;

	const UWorld* World = GetWorld();
	if (World)
	{
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CardAimGroundWallClip), false);
		TraceParams.AddIgnoredActor(PlayerChar);
		if (bIsPiercing && LockedTargetActor)
		{
			TraceParams.AddIgnoredActor(LockedTargetActor);
		}

		// Trace 1: Clip against walls or obstacles along AimDir2D at waist height
		const FVector WallTraceStart(PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z);
		const FVector WallTraceEnd = WallTraceStart + AimDir2D * MaxLength;
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(WallHit, WallTraceStart, WallTraceEnd, ECC_Visibility, TraceParams) && WallHit.bBlockingHit)
		{
			const float HitDist2D = FVector::Dist2D(PlayerLoc, WallHit.ImpactPoint);
			EffectiveLength = FMath::Min(EffectiveLength, HitDist2D - GroundAimWallMargin);
		}
	}

	if (!bIsPiercing && LockedTargetActor && !TargetWorldPos.IsZero())
	{
		const float TargetDist2D = FVector::Dist2D(PlayerLoc, TargetWorldPos);
		EffectiveLength = FMath::Min(EffectiveLength, TargetDist2D - GroundAimWallMargin);
	}

	// Hide completely when blocked right in front of a wall or obstacle
	const float StripLength = EffectiveLength - GroundAimStartOffset;
	if (StripLength < GroundAimMinVisibleLength)
	{
		HideGroundAimIndicator();
		return;
	}

	// Trace 2: Sample walkable floor height slightly ahead of the end point so wall tops never lift the indicator
	float EndGroundZ = StartGroundZ;
	if (World)
	{
		FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(CardAimGroundHeight), false);
		GroundParams.AddIgnoredActor(PlayerChar);
		if (LockedTargetActor)
		{
			GroundParams.AddIgnoredActor(LockedTargetActor);
		}

		const float SampleDist = FMath::Max(GroundAimStartOffset, EffectiveLength - 10.0f);
		const FVector EndXY = PlayerLoc + AimDir2D * SampleDist;
		const FVector DownStart(EndXY.X, EndXY.Y, PlayerLoc.Z + 60.0f);
		const FVector DownEnd(EndXY.X, EndXY.Y, PlayerLoc.Z - HalfHeight - 250.0f);
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(GroundHit, DownStart, DownEnd, ECC_Visibility, GroundParams)
			&& GroundHit.bBlockingHit
			&& GroundHit.ImpactNormal.Z > 0.5f)
		{
			EndGroundZ = GroundHit.ImpactPoint.Z + GroundAimZOffset;
		}
	}

	// Lazily create client-only 3D ground skillshot mesh on a non-hidden transient host actor
	// (APlayerController inherits bHidden = true from AController, which suppresses rendering of components owned directly by it)
	if (!GroundArrowMeshComponent)
	{
		UWorld* MutableWorld = GetWorld();
		if (!MutableWorld)
		{
			return;
		}

		UStaticMesh* MeshToUse = GroundArrowMesh.Get();
		if (!MeshToUse)
		{
			MeshToUse = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		}

		UMaterialInterface* MatToUse = GroundArrowMaterial.Get();
		if (!MatToUse)
		{
			MatToUse = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Combat/Materials/M_CardAimGroundArrow.M_CardAimGroundArrow"));
		}

		if (!MeshToUse || !MatToUse)
		{
			return;
		}

		if (!GroundArrowActor)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.ObjectFlags |= RF_Transient;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			GroundArrowActor = MutableWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
			if (!GroundArrowActor)
			{
				return;
			}
			GroundArrowActor->SetReplicates(false);
			GroundArrowActor->SetActorHiddenInGame(false);
			GroundArrowActor->SetCanBeDamaged(false);
		}

		GroundArrowMeshComponent = NewObject<UStaticMeshComponent>(GroundArrowActor, TEXT("CardAimGroundArrowMesh"));
		if (!GroundArrowMeshComponent)
		{
			return;
		}

		GroundArrowMeshComponent->SetStaticMesh(MeshToUse);
		GroundArrowMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GroundArrowMeshComponent->SetGenerateOverlapEvents(false);
		GroundArrowMeshComponent->SetCastShadow(false);
		GroundArrowMeshComponent->bReceivesDecals = false;
		GroundArrowMeshComponent->SetCanEverAffectNavigation(false);
		GroundArrowMeshComponent->SetUsingAbsoluteLocation(true);
		GroundArrowMeshComponent->SetUsingAbsoluteRotation(true);
		GroundArrowMeshComponent->SetUsingAbsoluteScale(true);
		GroundArrowActor->SetRootComponent(GroundArrowMeshComponent);
		GroundArrowMeshComponent->RegisterComponent();

		GroundArrowMID = GroundArrowMeshComponent->CreateAndSetMaterialInstanceDynamicFromMaterial(0, MatToUse);
	}

	const float MidDist = GroundAimStartOffset + (StripLength * 0.5f);
	const float MidZ = 0.5f * (StartGroundZ + EndGroundZ);
	const FVector StripCenter(
		PlayerLoc.X + AimDir2D.X * MidDist,
		PlayerLoc.Y + AimDir2D.Y * MidDist,
		MidZ);

	const float SlopePitch = FMath::Clamp(
		FMath::RadiansToDegrees(FMath::Atan2(EndGroundZ - StartGroundZ, StripLength)),
		-35.0f,
		35.0f);
	const FRotator StripRotation(SlopePitch, AimDir2D.Rotation().Yaw, 0.0f);

	// Plane width adds 1.8x padding around the exact projectile lane width so arrowhead wings & ink outline never clip
	const float PlaneWidth = LaneWidth * 1.8f;
	const FVector StripScale(StripLength / 100.0f, PlaneWidth / 100.0f, 1.0f);

	GroundArrowMeshComponent->SetWorldLocationAndRotation(StripCenter, StripRotation);
	GroundArrowMeshComponent->SetWorldScale3D(StripScale);

	if (GroundArrowMID)
	{
		GroundArrowMID->SetVectorParameterValue(TEXT("Color"), PrimaryColor);
		GroundArrowMID->SetVectorParameterValue(TEXT("CoreColor"), CoreColor);
		GroundArrowMID->SetScalarParameterValue(TEXT("LengthMeters"), StripLength / 100.0f);
		GroundArrowMID->SetScalarParameterValue(TEXT("WidthMeters"), LaneWidth / 100.0f);
		GroundArrowMID->SetScalarParameterValue(TEXT("LockedAmount"), bHasLockedTarget ? 1.0f : (bIsAligned ? 0.35f : 0.0f));
	}

	if (!GroundArrowMeshComponent->IsVisible())
	{
		GroundArrowMeshComponent->SetVisibility(true);
	}
}

void AFCPlayerController::HideGroundAimIndicator()
{
	if (GroundArrowMeshComponent && GroundArrowMeshComponent->IsVisible())
	{
		GroundArrowMeshComponent->SetVisibility(false);
	}
}

void AFCPlayerController::DestroyGroundAimIndicator()
{
	if (GroundArrowMeshComponent)
	{
		GroundArrowMeshComponent->DestroyComponent();
		GroundArrowMeshComponent = nullptr;
	}
	if (GroundArrowActor)
	{
		GroundArrowActor->Destroy();
		GroundArrowActor = nullptr;
	}
	GroundArrowMID = nullptr;
}

void AFCPlayerController::RequestPlayCard(const FGuid& CardGuid, const FFCCardTargetInfo& TargetInfo)
{
	bool bSpawnsProjectile = false;
	bool bShouldRotateOnPlay = true;

	AFCPlayerState* FCPS = GetPlayerState<AFCPlayerState>();
	UFCCardDeckComponent* DeckComp = FCPS ? FCPS->GetCardDeckComponent() : nullptr;

	if (DeckComp)
	{
		if (const FFCCardItem* HandItem = DeckComp->GetHandContainer().FindCard(CardGuid))
		{
			if (const UFCCardSubsystem* CardSub = UFCCardSubsystem::GetCardSubsystem(this))
			{
				const FFCCardTableRow* CardRow = CardSub->FindCardRowPtr(HandItem->CardId);
				const UFCCardDataAsset* CardAsset = CardSub->GetCardDataAsset(HandItem->CardId);
				const FFCCardGameplayData* CardData = CardRow ? &CardRow->GameplayData : (CardAsset ? &CardAsset->GameplayData : nullptr);
				if (CardData)
				{
					bSpawnsProjectile = CardData->SpawnsProjectile();
					if (const FFCCardTargetPolicyBase* TargetPolicy = CardData->TargetPolicy.GetPtr())
					{
						bShouldRotateOnPlay = TargetPolicy->ShouldRotateCasterOnPlay();
					}
				}
			}
		}
	}

	if (IsLocalPlayerController())
	{
		if (bSpawnsProjectile)
		{
			EndCardAiming();
		}
		else if (bShouldRotateOnPlay)
		{
			if (AFCCharacterBase* Char = Cast<AFCCharacterBase>(GetPawn()))
			{
				const FVector AimPos = TargetInfo.TargetActor.IsValid()
					? TargetInfo.TargetActor->GetActorLocation()
					: static_cast<FVector>(TargetInfo.TargetLocation);

				if (!AimPos.IsZero())
				{
					Char->RotateTowardsTarget(AimPos);
				}
			}
		}
	}

	if (DeckComp)
	{
		DeckComp->Server_PlayCard(CardGuid, TargetInfo);
	}
}

FFCCardTargetInfo AFCPlayerController::ResolveCardTargetUnderCursor(const UFCCardDataAsset* CardAsset)
{
	if (CardTargetingComponent)
	{
		CardTargetingComponent->ConfigureTargetingParams(
			bAutoTargetAttackablesOnProjectileCards,
			ProjectileTargetMaxRange,
			ProjectileTargetHalfAngleDegrees,
			ProjectileTargetProximityRadius);
		return CardTargetingComponent->ResolveCardTargetUnderCursor(CardAsset);
	}
	return FFCCardTargetInfo();
}

FFCCardTargetInfo AFCPlayerController::ResolveCardTargetAtScreenPosition(const FVector2D& ScreenPos, const UFCCardDataAsset* CardAsset)
{
	if (CardTargetingComponent)
	{
		CardTargetingComponent->ConfigureTargetingParams(
			bAutoTargetAttackablesOnProjectileCards,
			ProjectileTargetMaxRange,
			ProjectileTargetHalfAngleDegrees,
			ProjectileTargetProximityRadius);
		return CardTargetingComponent->ResolveCardTargetAtScreenPosition(ScreenPos, CardAsset);
	}
	return FFCCardTargetInfo();
}

void AFCPlayerController::HandleNumberKeyInput(int32 SlotIndex)
{
	UFCHUDWidget* ActiveHUD = GetHUDWidget();
	UFCHUDViewModel* ActiveVM = GetHUDViewModel();
	if (!IsLocalPlayerController() || !ActiveHUD)
	{
		return;
	}

	if (ActiveVM && ActiveVM->IsPileViewerOpen())
	{
		return;
	}

	if (UFCHandWidget* HandWidget = ActiveHUD->GetHandWidget())
	{
		HandWidget->SelectAndHoldCardByIndex(SlotIndex);
	}
}

void AFCPlayerController::OnLeftMouseButtonPressed()
{
	UFCHUDWidget* ActiveHUD = GetHUDWidget();
	UFCHUDViewModel* ActiveVM = GetHUDViewModel();
	if (!IsLocalPlayerController() || !ActiveHUD)
	{
		return;
	}

	if (ActiveVM && ActiveVM->IsPileViewerOpen())
	{
		return;
	}

	if (UFCHandWidget* HandWidget = ActiveHUD->GetHandWidget())
	{
		if (HandWidget->HasHeldCard())
		{
			HandWidget->PlayHeldCard();
		}
	}
}

void AFCPlayerController::OnRightMouseButtonPressed()
{
	UFCHUDWidget* ActiveHUD = GetHUDWidget();
	UFCHUDViewModel* ActiveVM = GetHUDViewModel();
	if (!IsLocalPlayerController() || !ActiveHUD)
	{
		return;
	}

	if (ActiveVM && ActiveVM->IsPileViewerOpen())
	{
		ActiveVM->ClosePileViewer();
		return;
	}

	if (UFCHandWidget* HandWidget = ActiveHUD->GetHandWidget())
	{
		if (HandWidget->HasHeldCard())
		{
			HandWidget->ClearHeldCard();
		}
	}
}

bool AFCPlayerController::Server_ClaimCardPickup_Validate(AFCCardPickupActor* PickupActor, EFCCardZone Destination)
{
	return StaticEnum<EFCCardZone>()->IsValidEnumValue(static_cast<int64>(Destination));
}

void AFCPlayerController::Server_ClaimCardPickup_Implementation(AFCCardPickupActor* PickupActor, EFCCardZone Destination)
{
	if (!HasAuthority() || !IsValid(PickupActor))
	{
		return;
	}

	if (const UWorld* World = GetWorld())
	{
		const double Now = World->GetTimeSeconds();
		if (Now - LastClaimPickupServerTime < 0.1)
		{
			return;
		}
		LastClaimPickupServerTime = Now;
	}

	AFCCharacterBase* Char = Cast<AFCCharacterBase>(GetPawn());
	if (!Char || Char->IsDead())
	{
		return;
	}

	const float DistSq = FVector::DistSquared(Char->GetActorLocation(), PickupActor->GetActorLocation());
	if (DistSq > FMath::Square(300.0f))
	{
		return;
	}

	const EFCCardZone AuthoritativeDestination = PickupActor->GetDefaultDestination();
	PickupActor->ClaimPickup(Char, AuthoritativeDestination);
}

void AFCPlayerController::SetStatusToggle(const FFCStatusToggleData& InData)
{
	if (StatusPresenterComponent)
	{
		StatusPresenterComponent->PushStatusData(InData);
	}
	else if (UFCHUDViewModel* ActiveVM = GetHUDViewModel())
	{
		if (UFCStatusToggleContainerViewModel* StatusVM = ActiveVM->GetOrCreateStatusContainerViewModel())
		{
			StatusVM->AddOrUpdateStatus(InData);
		}
	}
}

void AFCPlayerController::RemoveStatusToggle(FName InStatusId)
{
	if (StatusPresenterComponent)
	{
		StatusPresenterComponent->RemoveStatusById(InStatusId);
	}
	else if (UFCHUDViewModel* ActiveVM = GetHUDViewModel())
	{
		if (UFCStatusToggleContainerViewModel* StatusVM = ActiveVM->GetOrCreateStatusContainerViewModel())
		{
			StatusVM->RemoveStatusById(InStatusId);
		}
	}
}
