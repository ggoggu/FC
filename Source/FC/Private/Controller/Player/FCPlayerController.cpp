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
#include "Card/Policies/FCCardTargetPolicyBase.h"
#include "Gameplay/FCCardPickupActor.h"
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

	// Build DPI-aware HUD aiming overlay snapshot from the same single target query
	FFCCardAimDisplayData AimData;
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
