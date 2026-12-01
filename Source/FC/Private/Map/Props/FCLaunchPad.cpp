#include "Map/Props/FCLaunchPad.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"
#include "TimerManager.h"

AFCLaunchPad::AFCLaunchPad()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetDormancy(DORM_DormantAll);
	SetNetUpdateFrequency(4.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	PadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadMesh"));
	PadMesh->SetupAttachment(SceneRoot);
	PadMesh->SetCollisionProfileName(TEXT("BlockAll"));

	LaunchTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("LaunchTrigger"));
	LaunchTrigger->SetupAttachment(SceneRoot);
	LaunchTrigger->SetBoxExtent(FVector(90.0f, 90.0f, 50.0f));
	LaunchTrigger->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	LaunchTrigger->SetCollisionProfileName(TEXT("Trigger"));
}

void AFCLaunchPad::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AFCLaunchPad, bIsReady, COND_None);
}

void AFCLaunchPad::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && LaunchTrigger)
	{
		LaunchTrigger->OnComponentBeginOverlap.AddDynamic(this, &AFCLaunchPad::OnLaunchTriggerBeginOverlap);
	}
}

void AFCLaunchPad::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CooldownTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

FVector AFCLaunchPad::GetWorldLaunchVelocity() const
{
	return bLaunchInLocalSpace ? GetActorRotation().RotateVector(LaunchVelocity) : LaunchVelocity;
}

bool AFCLaunchPad::TryLaunchActor(AActor* TargetActor)
{
	if (!HasAuthority() || !bIsReady || !IsValid(TargetActor))
	{
		return false;
	}

	ACharacter* TargetCharacter = Cast<ACharacter>(TargetActor);
	if (!TargetCharacter)
	{
		return false;
	}

	if (!bAffectMobs && !TargetCharacter->IsPlayerControlled())
	{
		return false;
	}

	const FVector WorldVelocity = GetWorldLaunchVelocity();
	if (WorldVelocity.ContainsNaN())
	{
		return false;
	}

	FlushNetDormancy();
	TargetCharacter->LaunchCharacter(WorldVelocity, true, true);
	bIsReady = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			CooldownTimerHandle,
			this,
			&AFCLaunchPad::HandleCooldownComplete,
			FMath::Max(0.1f, CooldownDuration),
			false
		);
	}

	OnPlayLaunchCosmetics(bIsReady);
	OnLaunchPadTriggered.Broadcast(this, TargetCharacter);
	return true;
}

void AFCLaunchPad::OnLaunchTriggerBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	TryLaunchActor(OtherActor);
}

void AFCLaunchPad::HandleCooldownComplete()
{
	if (!HasAuthority())
	{
		return;
	}

	FlushNetDormancy();
	bIsReady = true;
	OnPlayLaunchCosmetics(bIsReady);
}

void AFCLaunchPad::OnRep_IsReady()
{
	OnPlayLaunchCosmetics(bIsReady);
}

void AFCLaunchPad::OnPlayLaunchCosmetics_Implementation(bool bNewReady)
{
	if (!bNewReady)
	{
		if (LaunchSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, LaunchSound, GetActorLocation());
		}

		if (LaunchVFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, LaunchVFX, GetActorLocation());
		}
	}
}
