#include "Character/Player/FCPlayerCharacter.h"
#include "Camera/FCCameraComponent.h"
#include "Camera/FCCameraModeDataAsset.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "Data/FCPlayerPersistenceSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/SkeletalMeshComponent.h"
#include "Character/Mob/FCMobCharacter.h"

AFCPlayerCharacter::AFCPlayerCharacter()
{
	// Enable tick capability only while actively aiming a projectile card (zero idle overhead)
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// Don't rotate when the controller rotates. Let that just affect the camera.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// Configure character movement
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);
	GetCharacterMovement()->JumpZVelocity = 500.0f;
	GetCharacterMovement()->AirControl = 0.35f;

	// Create a camera boom
	SpringArmComponent = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArmComponent"));
	SpringArmComponent->SetupAttachment(RootComponent);
	SpringArmComponent->TargetArmLength = 400.0f; // Shoulder view distance
	SpringArmComponent->bUsePawnControlRotation = true;
	SpringArmComponent->SocketOffset = FVector(0.f, 50.f, 50.f); // Over-the-shoulder offset

	// Create a follow camera
	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComponent"));
	CameraComponent->SetupAttachment(SpringArmComponent, USpringArmComponent::SocketName);
	CameraComponent->bUsePawnControlRotation = false; 

	// Create camera mode manager
	CameraModeComponent = CreateDefaultSubobject<UFCCameraComponent>(TEXT("CameraModeComponent")); 

	// GAS is typically mixed mode for player
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);
	}

	// Load all directional death animations from Character/Mannequins/Anims/Death
	static ConstructorHelpers::FObjectFinder<UAnimSequence> FrontDeathFinder1(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01"));
	if (FrontDeathFinder1.Succeeded())
	{
		DeathAnim_Front = FrontDeathFinder1.Object;
	}

	static ConstructorHelpers::FObjectFinder<UAnimSequence> FrontDeathFinder2(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Front_02.MM_Death_Front_02"));
	if (FrontDeathFinder2.Succeeded())
	{
		DeathAnim_Front_02 = FrontDeathFinder2.Object;
	}

	static ConstructorHelpers::FObjectFinder<UAnimSequence> FrontDeathFinder3(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Front_03.MM_Death_Front_03"));
	if (FrontDeathFinder3.Succeeded())
	{
		DeathAnim_Front_03 = FrontDeathFinder3.Object;
	}

	static ConstructorHelpers::FObjectFinder<UAnimSequence> BackDeathFinder(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Back_01.MM_Death_Back_01"));
	if (BackDeathFinder.Succeeded())
	{
		DeathAnim_Back = BackDeathFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UAnimSequence> LeftDeathFinder(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Left_01.MM_Death_Left_01"));
	if (LeftDeathFinder.Succeeded())
	{
		DeathAnim_Left = LeftDeathFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UAnimSequence> RightDeathFinder(
		TEXT("/Game/Character/Mannequins/Anims/Death/MM_Death_Right_01.MM_Death_Right_01"));
	if (RightDeathFinder.Succeeded())
	{
		DeathAnim_Right = RightDeathFinder.Object;
	}

	// Default jump input action
	static ConstructorHelpers::FObjectFinder<UInputAction> JumpActionFinder(
		TEXT("/Game/Character/Player/Input/Action/IA_Jump.IA_Jump"));
	if (JumpActionFinder.Succeeded())
	{
		JumpAction = JumpActionFinder.Object;
	}

	// Hit reaction animations default to the animations in Character/Mannequins/Anims/Death
	HitAnim_Front = DeathAnim_Front;
	HitAnim_Back = DeathAnim_Back;
	HitAnim_Left = DeathAnim_Left;
	HitAnim_Right = DeathAnim_Right;

	HitPlayRate = 1.5f;
	HitReactionCooldown = 0.25f;

	bEnableHealthDrain = true;
	InitialDrainInterval = 10.0f;
	HealthDrainAmount = 1.0f;
	MinDrainInterval = 1.0f;
	DrainAccelerationStep = 0.15f;
	DrainDecayMultiplier = 0.98f;
	CurrentDrainInterval = 10.0f;
	HealOnKillAmount = 5.0f;
}

void AFCPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (CameraModeComponent && SpringArmComponent && CameraComponent)
	{
		CameraModeComponent->InitializeCamera(SpringArmComponent, CameraComponent);
	}

	if (HasAuthority() && Controller != nullptr)
	{
		StartHealthDrain();
	}
}

void AFCPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (MoveAction)
		{
			EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AFCPlayerCharacter::Move);
		}

		if (LookAction)
		{
			EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AFCPlayerCharacter::Look);
		}

		if (JumpAction)
		{
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &AFCPlayerCharacter::Jump);
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &AFCPlayerCharacter::StopJumping);
		}

		if (ToggleCameraAction)
		{
			EnhancedInputComponent->BindAction(ToggleCameraAction, ETriggerEvent::Started, this, &AFCPlayerCharacter::ToggleCameraView);
		}
	}

	// Always bind default keyboard V key for immediate seamless testing without requiring IMC rebuild
	if (PlayerInputComponent)
	{
		PlayerInputComponent->BindKey(EKeys::V, IE_Pressed, this, &AFCPlayerCharacter::ToggleCameraView);
	}
}

void AFCPlayerCharacter::ToggleCameraView()
{
	if (CameraModeComponent)
	{
		CameraModeComponent->ToggleCameraMode();
	}
}

void AFCPlayerCharacter::SetCameraMode(UFCCameraModeDataAsset* NewMode)
{
	if (CameraModeComponent)
	{
		CameraModeComponent->SetCameraMode(NewMode);
	}
}

void AFCPlayerCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D MovementVector = Value.Get<FVector2D>();

	if (Controller != nullptr)
	{
		// In fixed Top-Down mode, move relative to world axes matching the fixed camera orientation (Yaw = 0)
		const bool bTopDown = CameraModeComponent && CameraModeComponent->IsTopDown();
		const FRotator YawRotation = bTopDown
			? FRotator::ZeroRotator
			: FRotator(0.f, Controller->GetControlRotation().Yaw, 0.f);

		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		// Add movement in forward/backward and right/left directions
		AddMovementInput(ForwardDirection, MovementVector.Y);
		AddMovementInput(RightDirection, MovementVector.X);
	}
}

void AFCPlayerCharacter::Look(const FInputActionValue& Value)
{
	if (CameraModeComponent && CameraModeComponent->IsTopDown())
	{
		return;
	}

	const FVector2D LookAxisVector = Value.Get<FVector2D>();

	if (Controller != nullptr)
	{
		AddControllerYawInput(LookAxisVector.X);
		AddControllerPitchInput(LookAxisVector.Y);
	}
}

void AFCPlayerCharacter::Jump()
{
	if (IsDead())
	{
		return;
	}

	Super::Jump();
}

void AFCPlayerCharacter::StopJumping()
{
	Super::StopJumping();
}

bool AFCPlayerCharacter::CanJumpInternal_Implementation() const
{
	if (IsDead())
	{
		return false;
	}

	if (!GetWorld())
	{
		return GetCharacterMovement() && GetCharacterMovement()->IsJumpAllowed();
	}

	return Super::CanJumpInternal_Implementation();
}

void AFCPlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	// Init info on the server
	InitAbilityActorInfo();

	if (HasAuthority())
	{
		if (APlayerController* PC = Cast<APlayerController>(NewController))
		{
			if (UFCPlayerPersistenceSubsystem* PersistenceSubsystem = UFCPlayerPersistenceSubsystem::Get(this))
			{
				const FString Key = PersistenceSubsystem->GetPlayerKey(PC);
				FFCCardDeckSaveData DeckData;
				FFCPlayerStatSaveData StatData;
				if (PersistenceSubsystem->LoadPlayerData(Key, DeckData, StatData))
				{
					if (AttributeSet)
					{
						AttributeSet->RestoreFromStatSaveData(StatData);
					}
				}
			}
		}

		StartHealthDrain();
	}
}

void AFCPlayerCharacter::UnPossessed()
{
	StopCardAiming();
	StopHealthDrain();
	Super::UnPossessed();
}

void AFCPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopCardAiming();
	StopHealthDrain();
	Super::EndPlay(EndPlayReason);
}

void AFCPlayerCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	// Init info on the client
	InitAbilityActorInfo();
}

void AFCPlayerCharacter::InitAbilityActorInfo()
{
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
	}
}

void AFCPlayerCharacter::Die(AActor* Killer)
{
	StopCardAiming();
	Super::Die(Killer);

	StopHealthDrain();
}

void AFCPlayerCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bIsAimingProjectileCard || bIsDead)
	{
		SetActorTickEnabled(false);
		return;
	}

	if (bUseControllerRotationYaw)
	{
		return;
	}

	const FRotator CurrentRot = GetActorRotation();
	const FRotator DesiredRot(0.0f, CardAimTargetYaw, 0.0f);
	const FRotator NewRot = FMath::RInterpTo(CurrentRot, DesiredRot, DeltaTime, CardAimRotationInterpSpeed);
	SetActorRotation(FRotator(0.0f, NewRot.Yaw, 0.0f));
}

void AFCPlayerCharacter::StartCardAiming(float InitialTargetYaw)
{
	if (bIsDead || !FMath::IsFinite(InitialTargetYaw))
	{
		return;
	}

	const float NormalizedYaw = FRotator::NormalizeAxis(InitialTargetYaw);
	ApplyCardAimingState(true, NormalizedYaw);

	if (!HasAuthority() && IsLocallyControlled())
	{
		LastSentCardAimYaw = NormalizedYaw;
		if (const UWorld* World = GetWorld())
		{
			LastCardAimYawRpcTime = World->GetTimeSeconds();
		}
		Server_SetCardAiming(true, NormalizedYaw);
	}
}

void AFCPlayerCharacter::UpdateCardAimYaw(float NewTargetYaw)
{
	if (!bIsAimingProjectileCard || bIsDead || !FMath::IsFinite(NewTargetYaw))
	{
		return;
	}

	const float NormalizedYaw = FRotator::NormalizeAxis(NewTargetYaw);
	CardAimTargetYaw = NormalizedYaw;

	if (!HasAuthority() && IsLocallyControlled())
	{
		const UWorld* World = GetWorld();
		const double Now = World ? World->GetTimeSeconds() : 0.0;
		const float DeltaYaw = FMath::Abs(FMath::FindDeltaAngleDegrees(LastSentCardAimYaw, NormalizedYaw));
		if (DeltaYaw >= CardAimRpcMinAngleDelta && (Now - LastCardAimYawRpcTime) >= CardAimRpcInterval)
		{
			LastSentCardAimYaw = NormalizedYaw;
			LastCardAimYawRpcTime = Now;
			Server_UpdateCardAimYaw(NormalizedYaw);
		}
	}
}

void AFCPlayerCharacter::StopCardAiming()
{
	const bool bWasAiming = bIsAimingProjectileCard;
	ApplyCardAimingState(false, CardAimTargetYaw);

	if (bWasAiming && !HasAuthority() && IsLocallyControlled())
	{
		Server_SetCardAiming(false, CardAimTargetYaw);
	}
}

void AFCPlayerCharacter::ApplyCardAimingState(bool bInAiming, float InTargetYaw)
{
	bIsAimingProjectileCard = bInAiming && !bIsDead;

	if (bIsAimingProjectileCard)
	{
		CardAimTargetYaw = FRotator::NormalizeAxis(InTargetYaw);
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			if (!bUseControllerRotationYaw)
			{
				MoveComp->bOrientRotationToMovement = false;
			}
		}
		SetActorTickEnabled(true);
	}
	else
	{
		SetActorTickEnabled(false);
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			bool bDesiredOrientToMovement = !bUseControllerRotationYaw;
			if (CameraModeComponent)
			{
				if (const UFCCameraModeDataAsset* EffectiveMode = CameraModeComponent->GetEffectiveCameraMode())
				{
					bDesiredOrientToMovement = EffectiveMode->bOrientRotationToMovement;
				}
			}
			MoveComp->bOrientRotationToMovement = bDesiredOrientToMovement;
		}
	}
}

bool AFCPlayerCharacter::Server_SetCardAiming_Validate(bool bInAiming, float InTargetYaw)
{
	return FMath::IsFinite(InTargetYaw);
}

void AFCPlayerCharacter::Server_SetCardAiming_Implementation(bool bInAiming, float InTargetYaw)
{
	if (!HasAuthority())
	{
		return;
	}

	if (bInAiming && bIsDead)
	{
		return;
	}

	ApplyCardAimingState(bInAiming, InTargetYaw);
}

bool AFCPlayerCharacter::Server_UpdateCardAimYaw_Validate(float InTargetYaw)
{
	return FMath::IsFinite(InTargetYaw);
}

void AFCPlayerCharacter::Server_UpdateCardAimYaw_Implementation(float InTargetYaw)
{
	if (!HasAuthority() || bIsDead || !bIsAimingProjectileCard)
	{
		return;
	}

	CardAimTargetYaw = FRotator::NormalizeAxis(InTargetYaw);
}

void AFCPlayerCharacter::StartHealthDrain()
{
	if (!HasAuthority() || bIsDead || !bEnableHealthDrain)
	{
		return;
	}

	if (CurrentDrainInterval <= 0.0f)
	{
		CurrentDrainInterval = InitialDrainInterval;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HealthDrainTimerHandle);
		World->GetTimerManager().SetTimer(
			HealthDrainTimerHandle,
			this,
			&AFCPlayerCharacter::HandleHealthDrainTick,
			CurrentDrainInterval,
			false
		);
	}
}

void AFCPlayerCharacter::StopHealthDrain()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HealthDrainTimerHandle);
	}
}

void AFCPlayerCharacter::ResetHealthDrain()
{
	if (!HasAuthority())
	{
		return;
	}

	CurrentDrainInterval = InitialDrainInterval;
	if (!bIsDead && bEnableHealthDrain)
	{
		StartHealthDrain();
	}
}

void AFCPlayerCharacter::HandleHealthDrainTick()
{
	if (!HasAuthority() || bIsDead)
	{
		StopHealthDrain();
		return;
	}

	if (AttributeSet)
	{
		const float CurrentHealth = AttributeSet->GetHealth();
		const float NewHealth = FMath::Clamp(CurrentHealth - HealthDrainAmount, 0.0f, AttributeSet->GetMaxHealth());
		AttributeSet->SetHealth(NewHealth);

		if (NewHealth <= 0.0f)
		{
			StopHealthDrain();
			Die(nullptr);
			return;
		}
	}

	// Calculate accelerated interval for next tick
	// Slowly accelerate: decrement step, and gently scale by decay multiplier
	float NextInterval = CurrentDrainInterval - DrainAccelerationStep;
	if (DrainDecayMultiplier > 0.0f && DrainDecayMultiplier < 1.0f)
	{
		NextInterval *= DrainDecayMultiplier;
	}
	CurrentDrainInterval = FMath::Max(MinDrainInterval, NextInterval);

	// Schedule next drain tick
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			HealthDrainTimerHandle,
			this,
			&AFCPlayerCharacter::HandleHealthDrainTick,
			CurrentDrainInterval,
			false
		);
	}
}

void AFCPlayerCharacter::OnKilledEnemy(AFCMobCharacter* VictimMob)
{
	if (!HasAuthority() || bIsDead)
	{
		return;
	}

	const float RewardAmount = (VictimMob && VictimMob->GetHealthRewardOnKill() > 0.0f)
		? VictimMob->GetHealthRewardOnKill()
		: HealOnKillAmount;

	if (RewardAmount > 0.0f)
	{
		ApplyHeal(RewardAmount);
	}
}
