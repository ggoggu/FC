#include "Map/Props/FCFloorHazardZone.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystem/Effects/FCGE_Damage.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "Combat/Element/FCElementComponent.h"
#include "Combat/FCCombatUtils.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/FCGameplayTags.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

AFCFloorHazardZone::AFCFloorHazardZone()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetDormancy(DORM_DormantAll);
	SetNetUpdateFrequency(4.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	HazardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HazardMesh"));
	HazardMesh->SetupAttachment(SceneRoot);
	HazardMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	HazardTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("HazardTrigger"));
	HazardTrigger->SetupAttachment(SceneRoot);
	HazardTrigger->SetBoxExtent(FVector(180.0f, 180.0f, 60.0f));
	HazardTrigger->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	HazardTrigger->SetCollisionProfileName(TEXT("Trigger"));
}

void AFCFloorHazardZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AFCFloorHazardZone, CurrentPhase, COND_None);
}

void AFCFloorHazardZone::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		if (HazardTrigger)
		{
			HazardTrigger->OnComponentBeginOverlap.AddDynamic(this, &AFCFloorHazardZone::OnHazardTriggerBeginOverlap);
		}

		if (bSimulationEnabled)
		{
			if (bAlwaysActive)
			{
				SetHazardPhase(EFCFloorHazardPhase::Active);
			}
			else if (UWorld* World = GetWorld())
			{
				const float FirstDelay = FMath::Max(0.1f, InitialPhaseDelay > 0.0f ? InitialPhaseDelay : IdleDuration);
				World->GetTimerManager().SetTimer(PhaseTimerHandle, this, &AFCFloorHazardZone::AdvanceHazardPhase, FirstDelay, false);
			}
		}
	}

	OnPlayPhaseCosmetics(CurrentPhase);
}

void AFCFloorHazardZone::SetSimulationEnabled(bool bEnable)
{
	if (!HasAuthority())
	{
		return;
	}

	bSimulationEnabled = bEnable;
	UWorld* World = GetWorld();

	if (!bSimulationEnabled)
	{
		if (World)
		{
			World->GetTimerManager().ClearTimer(PhaseTimerHandle);
			World->GetTimerManager().ClearTimer(DamageTickTimerHandle);
		}
		LastDamageTimeByActor.Empty();

		if (CurrentPhase != EFCFloorHazardPhase::Idle)
		{
			FlushNetDormancy();
			CurrentPhase = EFCFloorHazardPhase::Idle;
			OnPlayPhaseCosmetics(CurrentPhase);
			OnHazardPhaseChanged.Broadcast(this, CurrentPhase);
		}
		return;
	}

	if (bAlwaysActive)
	{
		SetHazardPhase(EFCFloorHazardPhase::Active);
	}
	else if (World && !World->GetTimerManager().IsTimerActive(PhaseTimerHandle))
	{
		const float FirstDelay = FMath::Max(0.1f, InitialPhaseDelay > 0.0f ? InitialPhaseDelay : IdleDuration);
		World->GetTimerManager().SetTimer(PhaseTimerHandle, this, &AFCFloorHazardZone::AdvanceHazardPhase, FirstDelay, false);
	}
}

void AFCFloorHazardZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PhaseTimerHandle);
		World->GetTimerManager().ClearTimer(DamageTickTimerHandle);
	}
	LastDamageTimeByActor.Empty();
	Super::EndPlay(EndPlayReason);
}

void AFCFloorHazardZone::SetHazardPhase(EFCFloorHazardPhase NewPhase)
{
	if (!HasAuthority())
	{
		return;
	}

	if (CurrentPhase == NewPhase && !(bAlwaysActive && NewPhase == EFCFloorHazardPhase::Active))
	{
		return;
	}

	FlushNetDormancy();
	CurrentPhase = NewPhase;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageTickTimerHandle);

		if (bSimulationEnabled && CurrentPhase == EFCFloorHazardPhase::Active)
		{
			HandleDamageTick();
			World->GetTimerManager().SetTimer(
				DamageTickTimerHandle,
				this,
				&AFCFloorHazardZone::HandleDamageTick,
				FMath::Max(0.1f, DamageTickInterval),
				true
			);
		}

		if (bSimulationEnabled && !bAlwaysActive)
		{
			float NextDuration = IdleDuration;
			if (CurrentPhase == EFCFloorHazardPhase::Telegraph)
			{
				NextDuration = TelegraphDuration;
			}
			else if (CurrentPhase == EFCFloorHazardPhase::Active)
			{
				NextDuration = ActiveDuration;
			}

			World->GetTimerManager().SetTimer(
				PhaseTimerHandle,
				this,
				&AFCFloorHazardZone::AdvanceHazardPhase,
				FMath::Max(0.1f, NextDuration),
				false
			);
		}
	}

	OnPlayPhaseCosmetics(CurrentPhase);
	OnHazardPhaseChanged.Broadcast(this, CurrentPhase);
}

void AFCFloorHazardZone::AdvanceHazardPhase()
{
	if (!HasAuthority() || bAlwaysActive || !bSimulationEnabled)
	{
		return;
	}

	switch (CurrentPhase)
	{
	case EFCFloorHazardPhase::Idle:
		SetHazardPhase(EFCFloorHazardPhase::Telegraph);
		break;
	case EFCFloorHazardPhase::Telegraph:
		SetHazardPhase(EFCFloorHazardPhase::Active);
		break;
	case EFCFloorHazardPhase::Active:
	default:
		SetHazardPhase(EFCFloorHazardPhase::Idle);
		break;
	}
}

void AFCFloorHazardZone::HandleDamageTick()
{
	if (!HasAuthority() || !bSimulationEnabled || CurrentPhase != EFCFloorHazardPhase::Active || !HazardTrigger)
	{
		return;
	}

	TArray<AActor*> OverlappingActors;
	HazardTrigger->GetOverlappingActors(OverlappingActors);
	for (AActor* OverlappingActor : OverlappingActors)
	{
		ApplyHazardToActor(OverlappingActor);
	}
}

void AFCFloorHazardZone::OnHazardTriggerBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (HasAuthority() && CurrentPhase == EFCFloorHazardPhase::Active)
	{
		ApplyHazardToActor(OtherActor);
	}
}

bool AFCFloorHazardZone::ApplyHazardToActor(AActor* TargetActor)
{
	if (!HasAuthority() || CurrentPhase != EFCFloorHazardPhase::Active || !IsValid(TargetActor) || TargetActor == this)
	{
		return false;
	}

	if (const APawn* TargetPawn = Cast<APawn>(TargetActor))
	{
		if (!bAffectMobs && !TargetPawn->IsPlayerControlled())
		{
			return false;
		}
	}
	else
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double CurrentTime = World ? World->GetTimeSeconds() : 0.0;
	if (const double* LastTime = LastDamageTimeByActor.Find(TargetActor))
	{
		if ((CurrentTime - *LastTime) < (FMath::Max(0.1f, DamageTickInterval) * 0.85))
		{
			return false;
		}
	}

	bool bApplied = false;
	if (const IAbilitySystemInterface* TargetASI = Cast<IAbilitySystemInterface>(TargetActor))
	{
		if (UAbilitySystemComponent* TargetASC = TargetASI->GetAbilitySystemComponent())
		{
			if (DamagePerTick > 0.0f)
			{
				FGameplayEffectContextHandle Context = TargetASC->MakeEffectContext();
				Context.AddInstigator(this, this);

				if (FGameplayEffectSpecHandle SpecHandle = TargetASC->MakeOutgoingSpec(UFCGE_Damage::StaticClass(), 1.0f, Context); SpecHandle.IsValid())
				{
					SpecHandle.Data->SetSetByCallerMagnitude(FCGameplayTags::Data_Damage, DamagePerTick);
					TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
					bApplied = true;
				}
				else if (const UFCAttributeSet* AttrSet = TargetASC->GetSet<UFCAttributeSet>())
				{
					const_cast<UFCAttributeSet*>(AttrSet)->ApplyIncomingDamageValue(DamagePerTick, this, this, nullptr);
					bApplied = true;
				}
			}
		}
	}

	if (HazardElementTag.IsValid())
	{
		if (UFCElementComponent* ElementComp = UFCCombatUtils::GetElementComponent(TargetActor))
		{
			ElementComp->AddElementStack(HazardElementTag, 1, this);
			bApplied = true;
		}
	}

	if (bApplied)
	{
		LastDamageTimeByActor.Add(TargetActor, CurrentTime);
	}

	return bApplied;
}

void AFCFloorHazardZone::OnRep_CurrentPhase()
{
	OnPlayPhaseCosmetics(CurrentPhase);
	OnHazardPhaseChanged.Broadcast(this, CurrentPhase);
}

void AFCFloorHazardZone::OnPlayPhaseCosmetics_Implementation(EFCFloorHazardPhase NewPhase)
{
	if (HazardMesh)
	{
		// Distinct subtle Z scale feedback even on greybox meshes (Idle: flush, Telegraph: rising, Active: raised)
		FVector CurrentScale = HazardMesh->GetRelativeScale3D();
		if (NewPhase == EFCFloorHazardPhase::Idle)
		{
			CurrentScale.Z = 0.15f;
		}
		else if (NewPhase == EFCFloorHazardPhase::Telegraph)
		{
			CurrentScale.Z = 0.35f;
		}
		else
		{
			CurrentScale.Z = 0.85f;
		}
		HazardMesh->SetRelativeScale3D(CurrentScale);
	}

	if (NewPhase == EFCFloorHazardPhase::Active && !IsHidden())
	{
		if (ActivateSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, ActivateSound, GetActorLocation());
		}

		if (ActivateVFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ActivateVFX, GetActorLocation());
		}
	}
}
