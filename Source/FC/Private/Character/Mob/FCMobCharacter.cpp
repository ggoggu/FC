#include "Character/Mob/FCMobCharacter.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Controller/AI/FCMobAIController.h"
#include "Gameplay/Spawner/FCMobSpawnerBase.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "BrainComponent.h"
#include "Gameplay/FCChestActor.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Components/WidgetComponent.h"
#include "UI/View/FCElementOverheadWidget.h"
#include "Engine/World.h"

AFCMobCharacter::AFCMobCharacter()
{
	// Pure base class: no hardcoded attack ability or montage by default (configured per BP/subclass)
	AttackAbilityClass = nullptr;
	AttackMontage = nullptr;
	ProjectileClassOverride = nullptr;
	ProjectileDataAssetOverride = nullptr;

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

	// Hit reaction animations default to the animations in Character/Mannequins/Anims/Death
	HitAnim_Front = DeathAnim_Front;
	HitAnim_Back = DeathAnim_Back;
	HitAnim_Left = DeathAnim_Left;
	HitAnim_Right = DeathAnim_Right;

	// Ensure mob rotates towards movement direction, not controller yaw
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 450.0f, 0.0f);
		MoveComp->MaxWalkSpeed = PatrolSpeed;
		MoveComp->bRequestedMoveUseAcceleration = true;
	}

	// Auto-possess with dedicated Mob AIController when placed in level or spawned at runtime
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AFCMobAIController::StaticClass();

	// Default loot drop settings
	DropChestClass = AFCChestActor::StaticClass();
	DropChestChance = 1.0f;
	DropChestOffset = FVector::ZeroVector;
	bSnapChestToGround = true;
	InitialMaxHealth = 100.0f;
	HealthRewardOnKill = 5.0f;
	DeathDespawnDelay = 5.0f;

	// Mobs use Minimal replication mode for Gameplay Ability System
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
	}

	// Overhead Widget Component for health/name/elemental stacks
	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadWidgetComponent"));
	OverheadWidgetComponent->SetupAttachment(RootComponent);
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 120.0f));
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetDrawAtDesiredSize(true);
}

void AFCMobCharacter::BeginPlay()
{
	Super::BeginPlay();
	InitAbilityActorInfo();

	if (HasAuthority() && AttributeSet)
	{
		if (InitialMaxHealth > 0.0f)
		{
			AttributeSet->SetMaxHealth(InitialMaxHealth);
			AttributeSet->SetHealth(InitialMaxHealth);
		}
	}

	if (GetNetMode() != NM_DedicatedServer && OverheadWidgetComponent)
	{
		if (OverheadWidgetComponent->GetWidgetClass())
		{
			OverheadWidgetComponent->InitWidget();
		}
		if (UFCElementOverheadWidget* OverheadWidget = Cast<UFCElementOverheadWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			OverheadWidget->InitializeForActor(this);
		}
	}
}

void AFCMobCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OwningSpawner.IsValid())
	{
		OwningSpawner->HandleMobDestroyed(this);
	}

	Super::EndPlay(EndPlayReason);
}

void AFCMobCharacter::InitAbilityActorInfo()
{
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);

		// Grant configured attack ability on server authority
		if (HasAuthority() && AttackAbilityClass)
		{
			AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(AttackAbilityClass, 1, INDEX_NONE, this));
		}
	}
}

bool AFCMobCharacter::TryActivateAttackAbility()
{
	if (!AbilitySystemComponent || !AttackAbilityClass)
	{
		return false;
	}

	return AbilitySystemComponent->TryActivateAbilityByClass(AttackAbilityClass);
}

void AFCMobCharacter::Die(AActor* Killer)
{
	if (bIsDead)
	{
		return;
	}

	if (OverheadWidgetComponent)
	{
		OverheadWidgetComponent->SetVisibility(false);
	}

	Super::Die(Killer);

	if (HasAuthority())
	{
		// Stop AI logic
		if (AController* Cont = GetController())
		{
			if (AAIController* AICont = Cast<AAIController>(Cont))
			{
				if (UBrainComponent* BrainComp = AICont->GetBrainComponent())
				{
					BrainComp->StopLogic(TEXT("Mob Died"));
				}
			}
		}

		// Roll chance and spawn drop chest
		AttemptDropChest();

		// Reward killer player with health recovery
		if (HealthRewardOnKill > 0.0f)
		{
			AFCPlayerCharacter* KillerPlayer = Cast<AFCPlayerCharacter>(Killer);
			if (!KillerPlayer && Killer)
			{
				KillerPlayer = Cast<AFCPlayerCharacter>(Killer->GetInstigator());
			}
			if (!KillerPlayer && Killer)
			{
				KillerPlayer = Cast<AFCPlayerCharacter>(Killer->GetOwner());
			}
			if (!KillerPlayer && Killer)
			{
				if (AController* KillerCont = Cast<AController>(Killer))
				{
					KillerPlayer = Cast<AFCPlayerCharacter>(KillerCont->GetPawn());
				}
				else if (AController* KillerInstCont = Killer->GetInstigatorController())
				{
					KillerPlayer = Cast<AFCPlayerCharacter>(KillerInstCont->GetPawn());
				}
			}

			// Standalone / Listen server single-player-only fallback if Killer was null (e.g. dot/environment)
			if (!KillerPlayer && GetWorld() && GetWorld()->GetNumPlayerControllers() == 1)
			{
				if (APlayerController* FirstPC = GetWorld()->GetFirstPlayerController())
				{
					KillerPlayer = Cast<AFCPlayerCharacter>(FirstPC->GetPawn());
				}
			}

			if (KillerPlayer && !KillerPlayer->IsDead())
			{
				KillerPlayer->OnKilledEnemy(this);
			}
		}

		// Notify spawner
		if (OwningSpawner.IsValid())
		{
			OwningSpawner->HandleMobDied(this, Killer);
		}

		// Schedule cleanup or destroy immediately
		if (DeathDespawnDelay <= 0.0f)
		{
			Destroy();
		}
		else
		{
			SetLifeSpan(DeathDespawnDelay);
		}
	}
}

AActor* AFCMobCharacter::AttemptDropChest()
{
	if (!HasAuthority() || !DropChestClass || DropChestChance <= 0.0f)
	{
		return nullptr;
	}

	const float Roll = FMath::FRand();
	if (Roll > DropChestChance)
	{
		return nullptr;
	}

	return SpawnDropChest();
}

AActor* AFCMobCharacter::SpawnDropChest()
{
	if (!HasAuthority() || !DropChestClass || !GetWorld())
	{
		return nullptr;
	}

	FVector SpawnLocation = GetActorLocation() + DropChestOffset;

	if (bSnapChestToGround)
	{
		FHitResult FloorHit;
		const FVector TraceStart = SpawnLocation + FVector(0.0f, 0.0f, 50.0f);
		const FVector TraceEnd = SpawnLocation - FVector(0.0f, 0.0f, 500.0f);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MobChestFloorTrace), false, this);

		if (GetWorld()->LineTraceSingleByChannel(FloorHit, TraceStart, TraceEnd, ECC_WorldStatic, QueryParams))
		{
			SpawnLocation = FloorHit.Location;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	SpawnParams.Instigator = GetInstigator();

	AActor* SpawnedChest = GetWorld()->SpawnActor<AActor>(DropChestClass, SpawnLocation, FRotator::ZeroRotator, SpawnParams);
	if (SpawnedChest)
	{
		OnChestDropped.Broadcast(this, SpawnedChest);
	}

	return SpawnedChest;
}

void AFCMobCharacter::PlayDeathAnimation(EFCDeathDirection Direction)
{
	if (OverheadWidgetComponent)
	{
		OverheadWidgetComponent->SetVisibility(false);
	}

	Super::PlayDeathAnimation(Direction);
}

void AFCMobCharacter::SetOwningSpawner(AFCMobSpawnerBase* InSpawner)
{
	OwningSpawner = InSpawner;
}

AFCMobSpawnerBase* AFCMobCharacter::GetOwningSpawner() const
{
	return OwningSpawner.Get();
}

void AFCMobCharacter::SetMovementSpeed(float NewSpeed)
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = FMath::Max(0.0f, NewSpeed);
	}
}

void AFCMobCharacter::SetPatrolSpeed()
{
	SetMovementSpeed(PatrolSpeed);
}

void AFCMobCharacter::SetChaseSpeed()
{
	SetMovementSpeed(ChaseSpeed);
}

