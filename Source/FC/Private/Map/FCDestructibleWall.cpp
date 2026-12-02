#include "Map/FCDestructibleWall.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraFunctionLibrary.h"

namespace
{
	void FitMeshComponentToBounds(UStaticMeshComponent* MeshComp, const FVector& DesiredSize, float BaseZOffset)
	{
		if (!MeshComp || DesiredSize.X <= KINDA_SMALL_NUMBER || DesiredSize.Y <= KINDA_SMALL_NUMBER || DesiredSize.Z <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		FBox MeshBounds(FVector(-50.0f, -50.0f, -50.0f), FVector(50.0f, 50.0f, 50.0f));
		if (const UStaticMesh* StaticMesh = MeshComp->GetStaticMesh())
		{
			const FBox AssetBounds = StaticMesh->GetBoundingBox();
			if (AssetBounds.IsValid)
			{
				MeshBounds = AssetBounds;
			}
		}

		const FVector MeshSize = MeshBounds.GetSize();
		if (MeshSize.X <= KINDA_SMALL_NUMBER || MeshSize.Y <= KINDA_SMALL_NUMBER || MeshSize.Z <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FVector MeshCenter = MeshBounds.GetCenter();
		const FVector TargetScale(
			DesiredSize.X / MeshSize.X,
			DesiredSize.Y / MeshSize.Y,
			DesiredSize.Z / MeshSize.Z
		);
		const FVector TargetRelLocation(
			-MeshCenter.X * TargetScale.X,
			-MeshCenter.Y * TargetScale.Y,
			BaseZOffset - MeshBounds.Min.Z * TargetScale.Z
		);

		MeshComp->SetRelativeScale3D(TargetScale);
		MeshComp->SetRelativeLocation(TargetRelLocation);
	}
}

AFCDestructibleWall::AFCDestructibleWall()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetDormancy(DORM_DormantAll);
	SetNetUpdateFrequency(4.0f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	IntactWallMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("IntactWallMesh"));
	IntactWallMesh->SetupAttachment(SceneRoot);
	IntactWallMesh->SetCollisionProfileName(TEXT("BlockAll"));
	IntactWallMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	PassageFloorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PassageFloorMesh"));
	PassageFloorMesh->SetupAttachment(SceneRoot);
	PassageFloorMesh->SetCollisionProfileName(TEXT("BlockAll"));
}

void AFCDestructibleWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyWallDimensions();
}

void AFCDestructibleWall::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		CurrentHealth = FMath::Max(1.0f, MaxHealth);
	}

	ApplyWallDimensions();

	if (bIsDestroyed)
	{
		OnPlayDestructionCosmetics();
	}

	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->RegisterSecretWall(this);
		}
	}
}

void AFCDestructibleWall::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->UnregisterSecretWall(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AFCDestructibleWall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AFCDestructibleWall, bIsDestroyed, COND_None);
	DOREPLIFETIME_CONDITION(AFCDestructibleWall, CurrentHealth, COND_None);
	DOREPLIFETIME_CONDITION(AFCDestructibleWall, WallDimensions, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AFCDestructibleWall, FloorThickness, COND_InitialOnly);
}

void AFCDestructibleWall::SetWallDimensions(const FVector& InDimensions, float InFloorThickness)
{
	if (!HasAuthority())
	{
		return;
	}

	if (InDimensions.ContainsNaN() || !FMath::IsFinite(InFloorThickness))
	{
		return;
	}

	FlushNetDormancy();
	WallDimensions = FVector(
		FMath::Max(0.0f, InDimensions.X),
		FMath::Max(0.0f, InDimensions.Y),
		FMath::Max(0.0f, InDimensions.Z)
	);
	FloorThickness = FMath::Max(0.0f, InFloorThickness);
	ApplyWallDimensions();
}

void AFCDestructibleWall::ApplyWallDimensions()
{
	if (WallDimensions.X <= KINDA_SMALL_NUMBER || WallDimensions.Y <= KINDA_SMALL_NUMBER || WallDimensions.Z <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const float ClampedFloorHeight = FMath::Clamp(FloorThickness, 0.0f, FMath::Max(0.0f, WallDimensions.Z - 10.0f));

	if (PassageFloorMesh && ClampedFloorHeight > KINDA_SMALL_NUMBER)
	{
		FitMeshComponentToBounds(PassageFloorMesh, FVector(WallDimensions.X, WallDimensions.Y, ClampedFloorHeight), 0.0f);
	}

	if (IntactWallMesh)
	{
		const float WallBodyHeight = FMath::Max(10.0f, WallDimensions.Z - ClampedFloorHeight);
		FitMeshComponentToBounds(IntactWallMesh, FVector(WallDimensions.X, WallDimensions.Y, WallBodyHeight), ClampedFloorHeight);
	}
}

void AFCDestructibleWall::OnRep_WallDimensions()
{
	ApplyWallDimensions();
}

float AFCDestructibleWall::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || bIsDestroyed || !bDestructibleByCombatDamage)
	{
		return 0.0f;
	}

	const float DamageToApply = ActualDamage > 0.0f ? ActualDamage : DamageAmount;
	return ApplyCombatDamage(DamageToApply, DamageCauser) ? DamageToApply : 0.0f;
}

bool AFCDestructibleWall::ApplyCombatDamage(float DamageAmount, AActor* DamageCauser)
{
	if (!HasAuthority() || bIsDestroyed || !bDestructibleByCombatDamage || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.0f)
	{
		return false;
	}

	const float SafeMaxHealth = FMath::Max(1.0f, MaxHealth);
	if (CurrentHealth <= 0.0f)
	{
		CurrentHealth = SafeMaxHealth;
	}

	FlushNetDormancy();
	CurrentHealth = FMath::Clamp(CurrentHealth - DamageAmount, 0.0f, SafeMaxHealth);
	if (CurrentHealth <= KINDA_SMALL_NUMBER)
	{
		ExecuteWallDestruction();
	}
	else
	{
		OnPlayDamagedCosmetics(CurrentHealth / SafeMaxHealth);
	}

	return true;
}

bool AFCDestructibleWall::ReceiveBombDamage_Implementation(float DamageAmount, const FVector& HitLocation, AActor* DamageCauser)
{
	if (!HasAuthority() || bIsDestroyed)
	{
		return false;
	}

	if (bDestructibleByCombatDamage && DamageAmount < BombInstantDestroyThreshold)
	{
		return false;
	}

	ExecuteWallDestruction();
	return true;
}

void AFCDestructibleWall::ExecuteWallDestruction()
{
	if (!HasAuthority() || bIsDestroyed)
	{
		return;
	}

	FlushNetDormancy();
	CurrentHealth = 0.0f;
	bIsDestroyed = true;

	if (IntactWallMesh)
	{
		IntactWallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	OnPlayDestructionCosmetics();
	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->NotifySecretWallDestroyed(this);
		}
	}
	OnWallDestroyed.Broadcast(this);
}

void AFCDestructibleWall::OnPlayDamagedCosmetics_Implementation(float RemainingHealthRatio)
{
	// Blueprint hook for hit flash, cracks, or shake
}

void AFCDestructibleWall::OnRep_CurrentHealth()
{
	if (!bIsDestroyed && bDestructibleByCombatDamage && MaxHealth > KINDA_SMALL_NUMBER)
	{
		OnPlayDamagedCosmetics(FMath::Clamp(CurrentHealth / MaxHealth, 0.0f, 1.0f));
	}
}

void AFCDestructibleWall::OnPlayDestructionCosmetics_Implementation()
{
	if (IntactWallMesh)
	{
		IntactWallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		IntactWallMesh->SetVisibility(false);
	}

	if (DestructionSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DestructionSound, GetActorLocation());
	}

	if (DestructionVFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, DestructionVFX, GetActorLocation());
	}
}

void AFCDestructibleWall::OnRep_IsDestroyed()
{
	OnPlayDestructionCosmetics();
	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->NotifySecretWallDestroyed(this);
		}
	}
	OnWallDestroyed.Broadcast(this);
}
