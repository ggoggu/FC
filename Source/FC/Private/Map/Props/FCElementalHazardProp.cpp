#include "Map/Props/FCElementalHazardProp.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystem/Effects/FCGE_Damage.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "Combat/Element/FCElementComponent.h"
#include "Combat/FCCombatUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

AFCElementalHazardProp::AFCElementalHazardProp()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetDormancy(DORM_DormantAll);
	SetNetUpdateFrequency(4.0f);

	ElementTag = FCGameplayTags::Element_Fire;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	PropMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropMesh"));
	PropMesh->SetupAttachment(SceneRoot);
	PropMesh->SetCollisionProfileName(TEXT("BlockAll"));
}

void AFCElementalHazardProp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AFCElementalHazardProp, bIsDetonated, COND_None);
	DOREPLIFETIME_CONDITION(AFCElementalHazardProp, CurrentHealth, COND_None);
}

void AFCElementalHazardProp::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		CurrentHealth = FMath::Max(1.0f, MaxHealth);
	}

	if (bIsDetonated)
	{
		OnPlayExplosionCosmetics();
	}
}

void AFCElementalHazardProp::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChainDetonationTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

float AFCElementalHazardProp::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float SuperDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || bIsDetonated)
	{
		return 0.0f;
	}

	const float DamageToApply = SuperDamage > 0.0f ? SuperDamage : DamageAmount;
	if (!FMath::IsFinite(DamageToApply) || DamageToApply <= 0.0f)
	{
		return 0.0f;
	}

	const float SafeMaxHealth = FMath::Max(1.0f, MaxHealth);
	if (CurrentHealth <= 0.0f)
	{
		CurrentHealth = SafeMaxHealth;
	}

	FlushNetDormancy();
	CurrentHealth = FMath::Clamp(CurrentHealth - DamageToApply, 0.0f, SafeMaxHealth);
	if (CurrentHealth <= KINDA_SMALL_NUMBER)
	{
		AActor* InstigatorActor = EventInstigator ? Cast<AActor>(EventInstigator->GetPawn()) : DamageCauser;
		Detonate(InstigatorActor);
	}

	return DamageToApply;
}

bool AFCElementalHazardProp::ReceiveBombDamage_Implementation(float DamageAmount, const FVector& HitLocation, AActor* DamageCauser)
{
	if (!HasAuthority() || bIsDetonated)
	{
		return false;
	}

	if (DamageCauser && DamageCauser->IsA<AFCElementalHazardProp>())
	{
		ScheduleChainDetonation(DamageCauser);
		return true;
	}

	Detonate(DamageCauser);
	return true;
}

void AFCElementalHazardProp::ScheduleChainDetonation(AActor* InstigatorActor, float DelaySeconds)
{
	if (!HasAuthority() || bIsDetonated)
	{
		return;
	}

	const float EffectiveDelay = DelaySeconds >= 0.0f ? DelaySeconds : ChainDetonateDelay;
	if (EffectiveDelay <= KINDA_SMALL_NUMBER)
	{
		Detonate(InstigatorActor);
		return;
	}

	PendingChainInstigator = InstigatorActor;
	if (UWorld* World = GetWorld())
	{
		if (!World->GetTimerManager().IsTimerActive(ChainDetonationTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				ChainDetonationTimerHandle,
				this,
				&AFCElementalHazardProp::HandleChainDetonationTimer,
				EffectiveDelay,
				false
			);
		}
	}
	else
	{
		Detonate(InstigatorActor);
	}
}

void AFCElementalHazardProp::HandleChainDetonationTimer()
{
	Detonate(PendingChainInstigator.Get());
}

void AFCElementalHazardProp::Detonate(AActor* InstigatorActor)
{
	if (!HasAuthority() || bIsDetonated)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ChainDetonationTimerHandle);
	}

	FlushNetDormancy();
	CurrentHealth = 0.0f;
	bIsDetonated = true;

	if (PropMesh)
	{
		PropMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PropMesh->SetVisibility(false);
	}

	if (UWorld* World = GetWorld())
	{
		const FVector Origin = GetActorLocation();
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(FCElementalHazardProp), false, this);

		World->OverlapMultiByChannel(
			Overlaps,
			Origin,
			FQuat::Identity,
			ECC_WorldDynamic,
			FCollisionShape::MakeSphere(FMath::Max(50.0f, ExplosionRadius)),
			QueryParams
		);

		TSet<AActor*> ProcessedActors;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* HitActor = Overlap.GetActor();
			if (!IsValid(HitActor) || HitActor == this || ProcessedActors.Contains(HitActor))
			{
				continue;
			}
			ProcessedActors.Add(HitActor);

			// 1. Apply GAS Damage to combat characters
			if (const IAbilitySystemInterface* TargetASI = Cast<IAbilitySystemInterface>(HitActor))
			{
				if (UAbilitySystemComponent* TargetASC = TargetASI->GetAbilitySystemComponent())
				{
					if (ExplosionDamage > 0.0f)
					{
						FGameplayEffectContextHandle Context = TargetASC->MakeEffectContext();
						Context.AddInstigator(InstigatorActor ? InstigatorActor : this, this);

						if (FGameplayEffectSpecHandle SpecHandle = TargetASC->MakeOutgoingSpec(UFCGE_Damage::StaticClass(), 1.0f, Context); SpecHandle.IsValid())
						{
							SpecHandle.Data->SetSetByCallerMagnitude(FCGameplayTags::Data_Damage, ExplosionDamage);
							TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
						}
						else if (const UFCAttributeSet* AttrSet = TargetASC->GetSet<UFCAttributeSet>())
						{
							const_cast<UFCAttributeSet*>(AttrSet)->ApplyIncomingDamageValue(ExplosionDamage, InstigatorActor ? InstigatorActor : this, this, nullptr);
						}
					}
				}
			}

			// 2. Apply Element stacks to targets with UFCElementComponent
			if (ElementTag.IsValid() && ElementStackCount > 0)
			{
				if (UFCElementComponent* ElementComp = UFCCombatUtils::GetElementComponent(HitActor))
				{
					ElementComp->AddElementStack(ElementTag, ElementStackCount, InstigatorActor ? InstigatorActor : this);
				}
			}

			// 3. Chain-trigger adjacent destructible covers and barrels
			if (BombChainDamage > 0.0f && HitActor->Implements<UFCBombDamageable>())
			{
				IFCBombDamageable::Execute_ReceiveBombDamage(HitActor, BombChainDamage, Origin, this);
			}
		}
	}

	OnPlayExplosionCosmetics();
	OnPropDetonated.Broadcast(this, InstigatorActor);
}

void AFCElementalHazardProp::OnPlayExplosionCosmetics_Implementation()
{
	if (PropMesh)
	{
		PropMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PropMesh->SetVisibility(false);
	}

	if (ExplosionSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ExplosionSound, GetActorLocation());
	}

	if (ExplosionVFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ExplosionVFX, GetActorLocation());
	}
}

void AFCElementalHazardProp::OnRep_IsDetonated()
{
	if (bIsDetonated)
	{
		OnPlayExplosionCosmetics();
		OnPropDetonated.Broadcast(this, nullptr);
	}
}

void AFCElementalHazardProp::OnRep_CurrentHealth()
{
	// Available for Blueprint damage visual feedback overrides
}
