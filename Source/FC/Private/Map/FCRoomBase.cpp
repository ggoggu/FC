#include "Map/FCRoomBase.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/LightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/ChildActorComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Character/FCCharacterBase.h"
#include "Character/Mob/FCMobCharacter.h"
#include "Gameplay/Spawner/FCMobSpawnerBase.h"
#include "Map/FCDoorBase.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "Map/FCWallBase.h"
#include "Map/Props/FCFloorHazardZone.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"

AFCRoomBase::AFCRoomBase()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetDormancy(DORM_DormantAll);
	SetNetUpdateFrequency(4.0f);

	DefaultDoorClass = AFCDoorBase::StaticClass();
	DefaultSecretWallClass = AFCDestructibleWall::StaticClass();
	DefaultWallClass = AFCWallBase::StaticClass();

	DirectionDoorClasses.Init(nullptr, 4);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	DoorOffset = 1200.0f;

	// Sockets based on DoorOffset (defaults to 1200 cm half-extent for 2400x2400 cm room)
	NorthDoorSocket = CreateDefaultSubobject<USceneComponent>(TEXT("NorthDoorSocket"));
	NorthDoorSocket->SetupAttachment(SceneRoot);
	NorthDoorSocket->SetRelativeLocation(FVector(0.0f, DoorOffset, 0.0f));
	NorthDoorSocket->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));

	SouthDoorSocket = CreateDefaultSubobject<USceneComponent>(TEXT("SouthDoorSocket"));
	SouthDoorSocket->SetupAttachment(SceneRoot);
	SouthDoorSocket->SetRelativeLocation(FVector(0.0f, -DoorOffset, 0.0f));
	SouthDoorSocket->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));

	EastDoorSocket = CreateDefaultSubobject<USceneComponent>(TEXT("EastDoorSocket"));
	EastDoorSocket->SetupAttachment(SceneRoot);
	EastDoorSocket->SetRelativeLocation(FVector(DoorOffset, 0.0f, 0.0f));
	EastDoorSocket->SetRelativeRotation(FRotator(0.0f, 0.0f, 0.0f));

	WestDoorSocket = CreateDefaultSubobject<USceneComponent>(TEXT("WestDoorSocket"));
	WestDoorSocket->SetupAttachment(SceneRoot);
	WestDoorSocket->SetRelativeLocation(FVector(-DoorOffset, 0.0f, 0.0f));
	WestDoorSocket->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));

	PlayerSpawnPoint = CreateDefaultSubobject<USceneComponent>(TEXT("PlayerSpawnPoint"));
	PlayerSpawnPoint->SetupAttachment(SceneRoot);
	PlayerSpawnPoint->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));

	RoomBoundsTrigger = CreateDefaultSubobject<UBoxComponent>(TEXT("RoomBoundsTrigger"));
	RoomBoundsTrigger->SetupAttachment(SceneRoot);
	RoomBoundsTrigger->SetBoxExtent(FVector(1200.0f, 1200.0f, 300.0f));
	RoomBoundsTrigger->SetRelativeLocation(FVector(0.0f, 0.0f, 300.0f));
	RoomBoundsTrigger->SetCollisionProfileName(TEXT("Trigger"));

	WallInstancedMesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("WallInstancedMesh"));
	WallInstancedMesh->SetupAttachment(SceneRoot);
	WallInstancedMesh->SetCollisionProfileName(TEXT("BlockAll"));
}

void AFCRoomBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (bSyncDoorOffsetToTrigger && !bTriggerInsetApplied && RoomBoundsTrigger)
	{
		DoorOffset = RoomBoundsTrigger->GetUnscaledBoxExtent().X;
	}
	UpdateDoorSockets();
}

void AFCRoomBase::BeginPlay()
{
	Super::BeginPlay();

	if (RoomBoundsTrigger)
	{
		RoomBoundsTrigger->OnComponentBeginOverlap.AddDynamic(this, &AFCRoomBase::OnRoomBoundsBeginOverlap);
		RoomBoundsTrigger->OnComponentEndOverlap.AddDynamic(this, &AFCRoomBase::OnRoomBoundsEndOverlap);
	}

	if (HasAuthority())
	{
		FindAndRegisterChildSpawners();
		UpdateRoomPropSimulation();
	}

	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->RegisterRoom(this);
		}
	}
}

void AFCRoomBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->UnregisterRoom(this);
		}
	}

	Super::EndPlay(EndPlayReason);
	CleanupSpawnedActors();
}

void AFCRoomBase::Destroyed()
{
	CleanupSpawnedActors();
	Super::Destroyed();
}

void AFCRoomBase::CleanupSpawnedActors()
{
	if (!HasAuthority())
	{
		return;
	}

	for (TObjectPtr<AFCMobSpawnerBase>& Spawner : ChildSpawners)
	{
		if (Spawner)
		{
			Spawner->OnAllMobsDefeated.RemoveAll(this);
			Spawner->OnMobSpawned.RemoveAll(this);
		}
	}
	ChildSpawners.Empty();
	ActiveSpawnersRemaining.Empty();

	if (!bManageDoorsExternally)
	{
		for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
		{
			if (IsValid(Door) && !Door->IsActorBeingDestroyed())
			{
				Door->Destroy();
			}
		}
	}
	else
	{
		for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
		{
			if (IsValid(Door) && !Door->IsActorBeingDestroyed())
			{
				Door->SetDoorLockedBySource(this, false);
			}
		}
	}
	ConnectedDoors.Empty();

	for (TObjectPtr<AFCDestructibleWall>& SecretWall : SecretWalls)
	{
		if (IsValid(SecretWall) && !SecretWall->IsActorBeingDestroyed())
		{
			SecretWall->Destroy();
		}
	}
	SecretWalls.Empty();

	for (TObjectPtr<AFCWallBase>& Wall : SpawnedWalls)
	{
		if (IsValid(Wall) && !Wall->IsActorBeingDestroyed())
		{
			Wall->Destroy();
		}
	}
	SpawnedWalls.Empty();

	if (WallInstancedMesh)
	{
		WallInstancedMesh->ClearInstances();
	}

	ChildHazardZones.Empty();
	OccupyingPlayers.Empty();
}

void AFCRoomBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AFCRoomBase, RoomData, COND_None);
	DOREPLIFETIME_CONDITION(AFCRoomBase, RoomState, COND_None);
	DOREPLIFETIME_CONDITION(AFCRoomBase, bIsDiscovered, COND_None);
	DOREPLIFETIME_CONDITION(AFCRoomBase, bIsVisited, COND_None);
	DOREPLIFETIME_CONDITION(AFCRoomBase, DoorOffset, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AFCRoomBase, bManageDoorsExternally, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AFCRoomBase, DirectionOpeningWidths, COND_InitialOnly);
}

void AFCRoomBase::InitializeRoom(const FFCRoomData& InRoomData)
{
	if (!HasAuthority())
	{
		return;
	}

	FlushNetDormancy();
	ServerRoomData = InRoomData;
	if (bIsDiscovered)
	{
		RoomData = ServerRoomData;
	}

	// Start Room is discovered and cleared by default
	if (ServerRoomData.RoomType == EFCRoomType::Start)
	{
		SetDiscovered(true);
		SetVisited(true);
		SetRoomState(EFCRoomState::Cleared);
	}

	if (bSyncDoorOffsetToTrigger && !bManageDoorsExternally && !bTriggerInsetApplied && RoomBoundsTrigger)
	{
		DoorOffset = RoomBoundsTrigger->GetUnscaledBoxExtent().X;
	}

	// Cache authoritative doorway opening widths for deterministic client/server ISM wall builds
	const uint8 AllDirs[4] = { EFCDungeonDoor::North, EFCDungeonDoor::South, EFCDungeonDoor::East, EFCDungeonDoor::West };
	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		TSubclassOf<AFCDoorBase> DirDoorClass = GetDirectionDoorClass(AllDirs[DirIdx]);
		if (!DirDoorClass)
		{
			DirDoorClass = DefaultDoorClass ? DefaultDoorClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
		}
		float OpeningW = 300.0f;
		if (DirDoorClass)
		{
			if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(DirDoorClass))
			{
				OpeningW = DoorCDO->GetDoorWidth();
			}
		}
		DirectionOpeningWidths[DirIdx] = OpeningW;
	}

	ApplyTriggerBoundaryInset();
	UpdateDoorSockets();

	OnSetupDoorsAndWalls(ServerRoomData.DoorMask);
}

void AFCRoomBase::SetRoomState(EFCRoomState NewState)
{
	if (!HasAuthority() || RoomState == NewState)
	{
		return;
	}

	FlushNetDormancy();
	RoomState = NewState;

	if (RoomState == EFCRoomState::Active)
	{
		HandleCombatTriggered();
	}
	else if (RoomState == EFCRoomState::Cleared)
	{
		for (TObjectPtr<AFCMobSpawnerBase>& Spawner : ChildSpawners)
		{
			if (Spawner)
			{
				Spawner->StopSpawning();
			}
		}
		LockAllDoors(false);
	}

	OnRoomStateChanged.Broadcast(this, RoomState);
}

void AFCRoomBase::SetDiscovered(bool bNewDiscovered)
{
	if (!HasAuthority() || bIsDiscovered == bNewDiscovered)
	{
		return;
	}

	FlushNetDormancy();
	bIsDiscovered = bNewDiscovered;
	RoomData = bIsDiscovered ? ServerRoomData : FFCRoomData();
	OnRoomDiscoveryChanged.Broadcast(this, bIsDiscovered);
}

void AFCRoomBase::SetVisited(bool bNewVisited)
{
	if (!HasAuthority() || bIsVisited == bNewVisited)
	{
		return;
	}

	FlushNetDormancy();
	bIsVisited = bNewVisited;
	if (bIsVisited)
	{
		SetDiscovered(true);
	}
}

void AFCRoomBase::LockAllDoors(bool bLock)
{
	if (!HasAuthority())
	{
		return;
	}

	for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
	{
		if (IsValid(Door) && !Door->IsActorBeingDestroyed())
		{
			Door->SetDoorLockedBySource(this, bLock);
		}
	}
}

void AFCRoomBase::RegisterChildSpawner(AFCMobSpawnerBase* Spawner)
{
	if (!HasAuthority() || !Spawner || ChildSpawners.Contains(Spawner))
	{
		return;
	}

	ChildSpawners.Add(Spawner);

	// Stop spawner if room is not active yet to prevent premature spawning before player enters
	if (RoomState != EFCRoomState::Active)
	{
		Spawner->StopSpawning();
	}

	Spawner->OnAllMobsDefeated.AddDynamic(this, &AFCRoomBase::OnChildSpawnerAllMobsDefeated);
	Spawner->OnMobSpawned.AddDynamic(this, &AFCRoomBase::OnChildSpawnerMobSpawned);
}

void AFCRoomBase::FindAndRegisterChildSpawners()
{
	if (!HasAuthority())
	{
		return;
	}

	TArray<UChildActorComponent*> ChildActorComponents;
	GetComponents<UChildActorComponent>(ChildActorComponents);

	for (UChildActorComponent* Comp : ChildActorComponents)
	{
		if (!Comp)
		{
			continue;
		}

		AActor* ChildActor = Comp->GetChildActor();
		if (AFCMobSpawnerBase* Spawner = Cast<AFCMobSpawnerBase>(ChildActor))
		{
			RegisterChildSpawner(Spawner);
		}
		else if (AFCFloorHazardZone* Hazard = Cast<AFCFloorHazardZone>(ChildActor))
		{
			RegisterChildHazardZone(Hazard);
		}
	}

	TArray<AActor*> AttachedActors;
	GetAttachedActors(AttachedActors);
	for (AActor* AttachedActor : AttachedActors)
	{
		if (AFCMobSpawnerBase* Spawner = Cast<AFCMobSpawnerBase>(AttachedActor))
		{
			RegisterChildSpawner(Spawner);
		}
		else if (AFCFloorHazardZone* Hazard = Cast<AFCFloorHazardZone>(AttachedActor))
		{
			RegisterChildHazardZone(Hazard);
		}
	}
}

void AFCRoomBase::RegisterChildHazardZone(AFCFloorHazardZone* HazardZone)
{
	if (!HasAuthority() || !IsValid(HazardZone))
	{
		return;
	}

	if (!ChildHazardZones.Contains(HazardZone))
	{
		ChildHazardZones.Add(HazardZone);
	}

	HazardZone->SetSimulationEnabled(GetOccupyingPlayerCount() > 0);
}

int32 AFCRoomBase::GetOccupyingPlayerCount() const
{
	int32 ValidCount = 0;
	for (const TWeakObjectPtr<APawn>& PawnPtr : OccupyingPlayers)
	{
		if (PawnPtr.IsValid())
		{
			++ValidCount;
		}
	}
	return ValidCount;
}

void AFCRoomBase::UpdateRoomPropSimulation()
{
	if (!HasAuthority())
	{
		return;
	}

	for (auto It = OccupyingPlayers.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	const bool bHasOccupyingPlayer = OccupyingPlayers.Num() > 0;
	for (int32 Idx = ChildHazardZones.Num() - 1; Idx >= 0; --Idx)
	{
		if (AFCFloorHazardZone* Hazard = ChildHazardZones[Idx].Get())
		{
			Hazard->SetSimulationEnabled(bHasOccupyingPlayer);
		}
		else
		{
			ChildHazardZones.RemoveAtSwap(Idx);
		}
	}
}

void AFCRoomBase::SetRoomVisuallyActive(bool bVisible)
{
	bIsVisuallyActive = bVisible;
	const bool bShouldHide = !bVisible;

	SetActorHiddenInGame(bShouldHide);

	// Propagate visibility to blueprint-placed ChildActorComponents (spawners, props, cover)
	TArray<UChildActorComponent*> ChildActorComps;
	GetComponents<UChildActorComponent>(ChildActorComps);
	for (UChildActorComponent* Comp : ChildActorComps)
	{
		if (Comp)
		{
			if (AActor* ChildActor = Comp->GetChildActor())
			{
				ChildActor->SetActorHiddenInGame(bShouldHide);
			}
		}
	}

	// Propagate visibility to attached non-player actors
	TArray<AActor*> AttachedActors;
	GetAttachedActors(AttachedActors);
	for (AActor* AttachedActor : AttachedActors)
	{
		if (!IsValid(AttachedActor))
		{
			continue;
		}
		if (const APawn* AttachedPawn = Cast<APawn>(AttachedActor))
		{
			if (AttachedPawn->IsPlayerControlled())
			{
				continue;
			}
		}
		AttachedActor->SetActorHiddenInGame(bShouldHide);
	}

	// Propagate visibility to legacy spawned wall actors if present
	for (TObjectPtr<AFCWallBase>& Wall : SpawnedWalls)
	{
		if (IsValid(Wall))
		{
			Wall->SetActorHiddenInGame(bShouldHide);
		}
	}

	// Cull dynamic lights, Niagara VFX, and Audio components inside hidden rooms
	TArray<ULightComponent*> LightComps;
	GetComponents<ULightComponent>(LightComps);
	for (ULightComponent* LightComp : LightComps)
	{
		if (LightComp)
		{
			LightComp->SetVisibility(bVisible);
		}
	}

	TArray<UNiagaraComponent*> NiagaraComps;
	GetComponents<UNiagaraComponent>(NiagaraComps);
	for (UNiagaraComponent* NiagaraComp : NiagaraComps)
	{
		if (NiagaraComp)
		{
			if (bVisible)
			{
				NiagaraComp->Activate(false);
			}
			else
			{
				NiagaraComp->DeactivateImmediate();
			}
		}
	}

	if (bShouldHide)
	{
		TArray<UAudioComponent*> AudioComps;
		GetComponents<UAudioComponent>(AudioComps);
		for (UAudioComponent* AudioComp : AudioComps)
		{
			if (AudioComp && AudioComp->IsPlaying())
			{
				AudioComp->Stop();
			}
		}
	}

	// Propagate visibility to room-owned active monsters and spawner mobs
	for (const TWeakObjectPtr<APawn>& MonsterPtr : ActiveMonsters)
	{
		if (APawn* Monster = MonsterPtr.Get())
		{
			Monster->SetActorHiddenInGame(bShouldHide);
		}
	}

	for (TObjectPtr<AFCMobSpawnerBase>& Spawner : ChildSpawners)
	{
		if (IsValid(Spawner))
		{
			TArray<AFCMobCharacter*> SpawnerMobs;
			Spawner->GetActiveMobs(SpawnerMobs);
			for (AFCMobCharacter* Mob : SpawnerMobs)
			{
				if (IsValid(Mob))
				{
					Mob->SetActorHiddenInGame(bShouldHide);
				}
			}
		}
	}
}

void AFCRoomBase::SetCeilingHiddenForTopDown(bool bHideCeiling)
{
	if (bCeilingHiddenForTopDown == bHideCeiling)
	{
		return;
	}
	bCeilingHiddenForTopDown = bHideCeiling;

	auto IsCeilingNameOrTag = [](const UActorComponent* Comp) -> bool
	{
		if (!Comp)
		{
			return false;
		}
		const FString Name = Comp->GetName();
		if (Name.Contains(TEXT("Ceiling"), ESearchCase::IgnoreCase) ||
			Name.Contains(TEXT("Roof"), ESearchCase::IgnoreCase))
		{
			return true;
		}
		for (const FName& Tag : Comp->ComponentTags)
		{
			const FString TagStr = Tag.ToString();
			if (TagStr.Contains(TEXT("Ceiling"), ESearchCase::IgnoreCase) ||
				TagStr.Contains(TEXT("Roof"), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	};

	TArray<UStaticMeshComponent*> MeshComps;
	GetComponents<UStaticMeshComponent>(MeshComps);
	for (UStaticMeshComponent* MeshComp : MeshComps)
	{
		if (!MeshComp || MeshComp == WallInstancedMesh)
		{
			continue;
		}

		const FString CompName = MeshComp->GetName();
		const bool bNamedWallOrFloor = CompName.Contains(TEXT("Wall"), ESearchCase::IgnoreCase) ||
			CompName.Contains(TEXT("Floor"), ESearchCase::IgnoreCase);
		const bool bAtCeilingHeight = !bNamedWallOrFloor && (MeshComp->GetRelativeLocation().Z >= WallHeight - 20.0f);

		if (IsCeilingNameOrTag(MeshComp) || bAtCeilingHeight)
		{
			MeshComp->SetHiddenInGame(bHideCeiling);
			MeshComp->SetVisibility(!bHideCeiling, false);
		}
	}

	TArray<UChildActorComponent*> ChildActorComps;
	GetComponents<UChildActorComponent>(ChildActorComps);
	for (UChildActorComponent* ChildComp : ChildActorComps)
	{
		if (IsCeilingNameOrTag(ChildComp))
		{
			if (AActor* ChildActor = ChildComp->GetChildActor())
			{
				ChildActor->SetActorHiddenInGame(bHideCeiling || !bIsVisuallyActive);
			}
		}
	}
}

void AFCRoomBase::StartRoomSpawners()
{
	ActiveSpawnersRemaining.Empty();

	for (TObjectPtr<AFCMobSpawnerBase>& Spawner : ChildSpawners)
	{
		if (Spawner)
		{
			Spawner->StartSpawning();
			if (Spawner->GetActiveMobCount() > 0)
			{
				ActiveSpawnersRemaining.Add(Spawner);
			}
		}
	}
}

void AFCRoomBase::OnChildSpawnerMobSpawned(AFCMobCharacter* Mob)
{
	if (!HasAuthority() || !Mob)
	{
		return;
	}

	AFCMobSpawnerBase* Spawner = Mob->GetOwningSpawner();
	if (Spawner && !ActiveSpawnersRemaining.Contains(Spawner))
	{
		ActiveSpawnersRemaining.Add(Spawner);
	}
}

void AFCRoomBase::OnChildSpawnerAllMobsDefeated(AFCMobSpawnerBase* Spawner)
{
	if (!HasAuthority())
	{
		return;
	}

	ActiveSpawnersRemaining.Remove(Spawner);
	CheckWaveCleared();
}

void AFCRoomBase::OnMonsterDeath(AActor* DeadActor, AActor* Killer)
{
	if (!HasAuthority())
	{
		return;
	}

	ActiveMonsters.RemoveAll([DeadActor](const TWeakObjectPtr<APawn>& Monster)
	{
		return !Monster.IsValid() || Monster.Get() == DeadActor;
	});

	CheckWaveCleared();
}

FTransform AFCRoomBase::GetDoorSocketTransform(uint8 DirectionBit) const
{
	switch (DirectionBit)
	{
	case EFCDungeonDoor::North:
		return NorthDoorSocket ? NorthDoorSocket->GetComponentTransform() : GetActorTransform();
	case EFCDungeonDoor::South:
		return SouthDoorSocket ? SouthDoorSocket->GetComponentTransform() : GetActorTransform();
	case EFCDungeonDoor::East:
		return EastDoorSocket ? EastDoorSocket->GetComponentTransform() : GetActorTransform();
	case EFCDungeonDoor::West:
		return WestDoorSocket ? WestDoorSocket->GetComponentTransform() : GetActorTransform();
	default:
		return GetActorTransform();
	}
}

FTransform AFCRoomBase::GetPlayerSpawnTransform() const
{
	if (PlayerSpawnPoint)
	{
		if (PlayerSpawnPoint->IsRegistered())
		{
			return PlayerSpawnPoint->GetComponentTransform();
		}
		return PlayerSpawnPoint->GetRelativeTransform() * GetActorTransform();
	}
	return GetActorTransform();
}

float AFCRoomBase::GetOpeningWidthForDirection(uint8 DirectionBit) const
{
	const float RoomSpan = DoorOffset * 2.0f;
	const int32 Idx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
	float OpeningWidth = 300.0f;

	if (Idx >= 0 && Idx < 4 && DirectionOpeningWidths[Idx] > KINDA_SMALL_NUMBER)
	{
		OpeningWidth = DirectionOpeningWidths[Idx];
	}
	else if (HasAuthority())
	{
		TSubclassOf<AFCDoorBase> DirDoorClass = GetDirectionDoorClass(DirectionBit);
		if (!DirDoorClass)
		{
			DirDoorClass = DefaultDoorClass ? DefaultDoorClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
		}
		if (DirDoorClass)
		{
			if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(DirDoorClass))
			{
				OpeningWidth = DoorCDO->GetDoorWidth();
			}
		}
	}

	return FMath::Clamp(OpeningWidth, 50.0f, FMath::Max(50.0f, RoomSpan - 100.0f));
}

void AFCRoomBase::RebuildInstancedWalls(uint8 DoorMask, uint8 SecretDoorMask)
{
	if (!WallInstancedMesh)
	{
		return;
	}

	WallInstancedMesh->ClearInstances();

	// Copy StaticMesh and Materials from DefaultWallClass CDO so Blueprint wall styling is preserved
	TSubclassOf<AFCWallBase> WallClassSource = DefaultWallClass ? DefaultWallClass : TSubclassOf<AFCWallBase>(AFCWallBase::StaticClass());
	if (!WallInstancedMesh->GetStaticMesh() && WallClassSource)
	{
		if (const AFCWallBase* WallCDO = GetDefault<AFCWallBase>(WallClassSource))
		{
			if (const UStaticMeshComponent* CDOMeshComp = WallCDO->GetWallMeshComponent())
			{
				if (UStaticMesh* WallStaticMesh = CDOMeshComp->GetStaticMesh())
				{
					WallInstancedMesh->SetStaticMesh(WallStaticMesh);
				}
				const int32 NumMaterials = CDOMeshComp->GetNumMaterials();
				for (int32 MatIdx = 0; MatIdx < NumMaterials; ++MatIdx)
				{
					if (UMaterialInterface* Mat = CDOMeshComp->GetMaterial(MatIdx))
					{
						WallInstancedMesh->SetMaterial(MatIdx, Mat);
					}
				}
			}
		}
	}

	FBox MeshBounds(FVector(-50.0f, -50.0f, -50.0f), FVector(50.0f, 50.0f, 50.0f));
	if (const UStaticMesh* StaticMesh = WallInstancedMesh->GetStaticMesh())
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
	const float RoomSpan = DoorOffset * 2.0f;
	const float EffectiveWallThickness = FMath::Max(10.0f, WallThickness);
	const float EffectiveWallHeight = FMath::Max(100.0f, WallHeight);
	const float WallCenterDist = DoorOffset + EffectiveWallThickness * 0.5f;
	const float LintelBottomZ = FloorThickness + DoorOpeningHeight;
	const float LintelHeight = FMath::Max(0.0f, EffectiveWallHeight - LintelBottomZ);

	auto AddSizedWallInstance = [&](const FVector& LocalPos, const FRotator& LocalRot, const FVector& Dimensions, float BaseZOffset)
	{
		if (Dimensions.X <= KINDA_SMALL_NUMBER || Dimensions.Y <= KINDA_SMALL_NUMBER || Dimensions.Z <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FVector TargetScale(
			Dimensions.X / MeshSize.X,
			Dimensions.Y / MeshSize.Y,
			Dimensions.Z / MeshSize.Z
		);
		const FVector TargetRelLocation(
			-MeshCenter.X * TargetScale.X,
			-MeshCenter.Y * TargetScale.Y,
			BaseZOffset - MeshBounds.Min.Z * TargetScale.Z
		);

		const FTransform MeshLocalTransform(FQuat::Identity, TargetRelLocation, TargetScale);
		const FTransform WallFrameTransform(LocalRot, LocalPos, FVector::OneVector);
		const FTransform InstanceLocalTransform = MeshLocalTransform * WallFrameTransform;
		WallInstancedMesh->AddInstance(InstanceLocalTransform, false);
	};

	// 4 non-overlapping corner pillars strictly filling [+-DoorOffset, +-(DoorOffset + WallThickness)]
	const FVector PillarDimensions(EffectiveWallThickness, EffectiveWallThickness, EffectiveWallHeight);
	AddSizedWallInstance(FVector(WallCenterDist,  WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	AddSizedWallInstance(FVector(-WallCenterDist, WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	AddSizedWallInstance(FVector(WallCenterDist, -WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	AddSizedWallInstance(FVector(-WallCenterDist,-WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);

	auto AddBoundaryInstances = [&](uint8 DirectionBit, const FVector& OutwardDir, const FVector& LateralDir, const FRotator& FaceRot)
	{
		const FVector WallCenter = OutwardDir * WallCenterDist;

		if (DoorMask & DirectionBit)
		{
			const float OpeningWidth = GetOpeningWidthForDirection(DirectionBit);

			// Left and right flanking wall segments cleanly framing the doorway opening without overlap
			const float SideSegmentLength = (RoomSpan - OpeningWidth) * 0.5f;
			if (SideSegmentLength > KINDA_SMALL_NUMBER)
			{
				const float SideCenterOffset = (OpeningWidth + SideSegmentLength) * 0.5f;
				const FVector SideDimensions(EffectiveWallThickness, SideSegmentLength, EffectiveWallHeight);
				AddSizedWallInstance(WallCenter - LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				AddSizedWallInstance(WallCenter + LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
			}

			// Header/lintel wall above the doorway opening
			if (LintelHeight > KINDA_SMALL_NUMBER)
			{
				const FVector LintelDimensions(EffectiveWallThickness, OpeningWidth, LintelHeight);
				AddSizedWallInstance(WallCenter, FaceRot, LintelDimensions, LintelBottomZ);
			}
		}
		else if (SecretDoorMask & DirectionBit)
		{
			// Secret passage - boundary is handled by AFCDestructibleWall spanning [-DoorOffset, +DoorOffset]
		}
		else
		{
			// Non-door direction: solid wall strictly between corner pillars
			const FVector WallDimensions(EffectiveWallThickness, RoomSpan, EffectiveWallHeight);
			AddSizedWallInstance(WallCenter, FaceRot, WallDimensions, 0.0f);
		}
	};

	AddBoundaryInstances(EFCDungeonDoor::North, FVector(0.0f,  1.0f, 0.0f), FVector(-1.0f,  0.0f, 0.0f), FRotator(0.0f,  90.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::South, FVector(0.0f, -1.0f, 0.0f), FVector( 1.0f,  0.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::East,  FVector( 1.0f, 0.0f, 0.0f), FVector( 0.0f,  1.0f, 0.0f), FRotator(0.0f,   0.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::West,  FVector(-1.0f, 0.0f, 0.0f), FVector( 0.0f, -1.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f));
}

void AFCRoomBase::OnSetupDoorsAndWalls_Implementation(uint8 DoorMask)
{
	if (bUseInstancedWalls)
	{
		RebuildInstancedWalls(DoorMask, GetRoomData().SecretDoorMask);

		// Spawn locally owned doors only on the authoritative server when not managed externally
		if (!HasAuthority() || bManageDoorsExternally)
		{
			return;
		}

		UWorld* World = GetWorld();
		if (!World)
		{
			return;
		}

		for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
		{
			if (IsValid(Door) && !Door->IsActorBeingDestroyed())
			{
				Door->Destroy();
			}
		}
		ConnectedDoors.Empty();

		TSubclassOf<AFCDoorBase> DoorClassToSpawn = DefaultDoorClass ? DefaultDoorClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
		const uint8 AllDirs[4] = { EFCDungeonDoor::North, EFCDungeonDoor::South, EFCDungeonDoor::East, EFCDungeonDoor::West };
		for (uint8 DirectionBit : AllDirs)
		{
			if (DoorMask & DirectionBit)
			{
				TSubclassOf<AFCDoorBase> DirDoorClass = GetDirectionDoorClass(DirectionBit);
				if (!DirDoorClass)
				{
					DirDoorClass = DoorClassToSpawn;
				}
				const FTransform SocketTransform = GetDoorSocketTransform(DirectionBit);
				FActorSpawnParameters SpawnParams;
				SpawnParams.Owner = this;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

				AFCDoorBase* NewDoor = World->SpawnActor<AFCDoorBase>(DirDoorClass, SocketTransform.GetLocation(), SocketTransform.GetRotation().Rotator(), SpawnParams);
				if (NewDoor)
				{
					ConnectedDoors.Add(NewDoor);
				}
			}
		}
		return;
	}

	if (!HasAuthority())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Clean up previous locally owned doors (never destroy shared doors owned externally)
	if (!bManageDoorsExternally)
	{
		for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
		{
			if (IsValid(Door) && !Door->IsActorBeingDestroyed())
			{
				Door->Destroy();
			}
		}
		ConnectedDoors.Empty();
	}

	// Clean up previous walls
	for (TObjectPtr<AFCWallBase>& Wall : SpawnedWalls)
	{
		if (IsValid(Wall) && !Wall->IsActorBeingDestroyed())
		{
			Wall->Destroy();
		}
	}
	SpawnedWalls.Empty();

	TSubclassOf<AFCDoorBase> DoorClassToSpawn = DefaultDoorClass ? DefaultDoorClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
	TSubclassOf<AFCWallBase> WallClassToSpawn = DefaultWallClass ? DefaultWallClass : TSubclassOf<AFCWallBase>(AFCWallBase::StaticClass());

	const FTransform ActorWorldTransform = GetActorTransform();
	const float RoomSpan = DoorOffset * 2.0f;
	const float EffectiveWallThickness = FMath::Max(10.0f, WallThickness);
	const float EffectiveWallHeight = FMath::Max(100.0f, WallHeight);
	const float WallCenterDist = DoorOffset + EffectiveWallThickness * 0.5f;
	const float LintelBottomZ = FloorThickness + DoorOpeningHeight;
	const float LintelHeight = FMath::Max(0.0f, EffectiveWallHeight - LintelBottomZ);

	auto SpawnSizedWall = [&](const FVector& LocalPos, const FRotator& LocalRot, const FVector& Dimensions, float BaseZOffset)
	{
		if (Dimensions.X <= KINDA_SMALL_NUMBER || Dimensions.Y <= KINDA_SMALL_NUMBER || Dimensions.Z <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FTransform WorldTransform = FTransform(LocalRot, LocalPos, FVector::OneVector) * ActorWorldTransform;
		AFCWallBase* NewWall = World->SpawnActorDeferred<AFCWallBase>(
			WallClassToSpawn,
			WorldTransform,
			this,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn
		);
		if (NewWall)
		{
			NewWall->SetWallDimensions(Dimensions, BaseZOffset);
			UGameplayStatics::FinishSpawningActor(NewWall, WorldTransform);
			SpawnedWalls.Add(NewWall);
		}
	};

	// Spawn 4 non-overlapping corner pillars strictly filling [+-DoorOffset, +-(DoorOffset + WallThickness)]
	const FVector PillarDimensions(EffectiveWallThickness, EffectiveWallThickness, EffectiveWallHeight);
	SpawnSizedWall(FVector(WallCenterDist,  WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	SpawnSizedWall(FVector(-WallCenterDist, WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	SpawnSizedWall(FVector(WallCenterDist, -WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	SpawnSizedWall(FVector(-WallCenterDist,-WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);

	auto SpawnBoundary = [&](uint8 DirectionBit, const FVector& OutwardDir, const FVector& LateralDir, const FRotator& FaceRot)
	{
		const FVector WallCenter = OutwardDir * WallCenterDist;

		if (DoorMask & DirectionBit)
		{
			TSubclassOf<AFCDoorBase> DirDoorClass = GetDirectionDoorClass(DirectionBit);
			if (!DirDoorClass)
			{
				DirDoorClass = DoorClassToSpawn;
			}

			float OpeningWidth = 300.0f;
			if (DirDoorClass)
			{
				if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(DirDoorClass))
				{
					OpeningWidth = DoorCDO->GetDoorWidth();
				}
			}
			OpeningWidth = FMath::Clamp(OpeningWidth, 50.0f, FMath::Max(50.0f, RoomSpan - 100.0f));

			// Left and right flanking wall segments cleanly framing the doorway opening without overlap
			const float SideSegmentLength = (RoomSpan - OpeningWidth) * 0.5f;
			if (SideSegmentLength > KINDA_SMALL_NUMBER)
			{
				const float SideCenterOffset = (OpeningWidth + SideSegmentLength) * 0.5f;
				const FVector SideDimensions(EffectiveWallThickness, SideSegmentLength, EffectiveWallHeight);
				SpawnSizedWall(WallCenter - LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				SpawnSizedWall(WallCenter + LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
			}

			// Header/lintel wall above the doorway opening
			if (LintelHeight > KINDA_SMALL_NUMBER)
			{
				const FVector LintelDimensions(EffectiveWallThickness, OpeningWidth, LintelHeight);
				SpawnSizedWall(WallCenter, FaceRot, LintelDimensions, LintelBottomZ);
			}

			if (!bManageDoorsExternally)
			{
				const FTransform SocketTransform = GetDoorSocketTransform(DirectionBit);
				FActorSpawnParameters SpawnParams;
				SpawnParams.Owner = this;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

				AFCDoorBase* NewDoor = World->SpawnActor<AFCDoorBase>(DirDoorClass, SocketTransform.GetLocation(), SocketTransform.GetRotation().Rotator(), SpawnParams);
				if (NewDoor)
				{
					ConnectedDoors.Add(NewDoor);
				}
			}
		}
		else if (GetRoomData().SecretDoorMask & DirectionBit)
		{
			// Secret passage - boundary is handled by AFCDestructibleWall spanning [-DoorOffset, +DoorOffset]
		}
		else
		{
			// Non-door direction: spawn standard solid wall strictly between corner pillars
			const FVector WallDimensions(EffectiveWallThickness, RoomSpan, EffectiveWallHeight);
			SpawnSizedWall(WallCenter, FaceRot, WallDimensions, 0.0f);
		}
	};

	SpawnBoundary(EFCDungeonDoor::North, FVector(0.0f,  1.0f, 0.0f), FVector(-1.0f,  0.0f, 0.0f), FRotator(0.0f,  90.0f, 0.0f));
	SpawnBoundary(EFCDungeonDoor::South, FVector(0.0f, -1.0f, 0.0f), FVector( 1.0f,  0.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f));
	SpawnBoundary(EFCDungeonDoor::East,  FVector( 1.0f, 0.0f, 0.0f), FVector( 0.0f,  1.0f, 0.0f), FRotator(0.0f,   0.0f, 0.0f));
	SpawnBoundary(EFCDungeonDoor::West,  FVector(-1.0f, 0.0f, 0.0f), FVector( 0.0f, -1.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f));
}

void AFCRoomBase::OnRoomBoundsBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	APawn* OverlappingPawn = Cast<APawn>(OtherActor);
	if (!OverlappingPawn || !OverlappingPawn->IsPlayerControlled())
	{
		return;
	}

	// Client-local presentation visibility update (Tier 4)
	if (UFCRoomVisibilitySubsystem::IsLocalPlayerPawn(OverlappingPawn))
	{
		if (UWorld* World = GetWorld())
		{
			if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
			{
				VisibilitySubsystem->NotifyLocalPawnEnteredRoom(this, OverlappingPawn);
			}
		}
	}

	if (!HasAuthority())
	{
		return;
	}

	OccupyingPlayers.Add(OverlappingPawn);
	UpdateRoomPropSimulation();

	SetVisited(true);

	if (RoomState == EFCRoomState::Unvisited)
	{
		SetRoomState(EFCRoomState::Active);
	}
}

void AFCRoomBase::OnRoomBoundsEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!HasAuthority())
	{
		return;
	}

	APawn* ExitingPawn = Cast<APawn>(OtherActor);
	if (!ExitingPawn || !ExitingPawn->IsPlayerControlled())
	{
		return;
	}

	OccupyingPlayers.Remove(ExitingPawn);
	UpdateRoomPropSimulation();
}

void AFCRoomBase::HandleCombatTriggered_Implementation()
{
	const FFCRoomData& CurrentRoomData = GetRoomData();

	// Non-combat rooms clear immediately
	if (CurrentRoomData.RoomType == EFCRoomType::Start ||
		CurrentRoomData.RoomType == EFCRoomType::Shop ||
		CurrentRoomData.RoomType == EFCRoomType::Treasure ||
		CurrentRoomData.RoomType == EFCRoomType::Secret)
	{
		SetRoomState(EFCRoomState::Cleared);
		return;
	}

	// Normal and Boss rooms lock doors and begin combat
	LockAllDoors(true);

	// Ensure any newly created or late-initialized child spawners are registered
	FindAndRegisterChildSpawners();

	bool bHasCombatContent = false;

	if (ChildSpawners.Num() > 0)
	{
		StartRoomSpawners();
		if (ActiveSpawnersRemaining.Num() > 0)
		{
			bHasCombatContent = true;
		}
	}

	if (MonsterClasses.Num() > 0)
	{
		SpawnMonsterWave();
		if (ActiveMonsters.Num() > 0)
		{
			bHasCombatContent = true;
		}
	}

	if (!bHasCombatContent && ActiveSpawnersRemaining.Num() == 0 && ActiveMonsters.Num() == 0)
	{
		SetRoomState(EFCRoomState::Cleared);
	}
}

void AFCRoomBase::SpawnMonsterWave_Implementation()
{
	UWorld* World = GetWorld();
	if (!World || MonsterClasses.Num() == 0)
	{
		return;
	}

	ActiveMonsters.Empty();

	const FVector RoomCenter = GetActorLocation();

	for (int32 i = 0; i < MonsterWaveCount; ++i)
	{
		const int32 ClassIdx = FMath::RandRange(0, MonsterClasses.Num() - 1);
		TSubclassOf<APawn> MonsterClass = MonsterClasses[ClassIdx];
		if (!MonsterClass)
		{
			continue;
		}

		// Random offset proportional to room half-width so mobs never spawn in doorway buffers
		const float SpawnRadius = FMath::Max(200.0f, DoorOffset * 0.4f);
		const float RandX = FMath::RandRange(-SpawnRadius, SpawnRadius);
		const float RandY = FMath::RandRange(-SpawnRadius, SpawnRadius);
		const FVector SpawnLoc = RoomCenter + FVector(RandX, RandY, 50.0f);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		APawn* Monster = World->SpawnActor<APawn>(MonsterClass, SpawnLoc, FRotator::ZeroRotator, SpawnParams);
		if (Monster)
		{
			Monster->OnDestroyed.AddDynamic(this, &AFCRoomBase::OnMonsterDestroyed);
			if (AFCCharacterBase* Char = Cast<AFCCharacterBase>(Monster))
			{
				Char->OnDeath.AddDynamic(this, &AFCRoomBase::OnMonsterDeath);
			}
			ActiveMonsters.Add(Monster);
		}
	}
}

void AFCRoomBase::OnMonsterDestroyed(AActor* DestroyedActor)
{
	if (!HasAuthority())
	{
		return;
	}

	ActiveMonsters.RemoveAll([DestroyedActor](const TWeakObjectPtr<APawn>& Monster)
	{
		return !Monster.IsValid() || Monster.Get() == DestroyedActor;
	});

	CheckWaveCleared();
}

void AFCRoomBase::CheckWaveCleared()
{
	ActiveMonsters.RemoveAll([](const TWeakObjectPtr<APawn>& Monster)
	{
		return !Monster.IsValid();
	});

	ActiveSpawnersRemaining.RemoveAll([](const TWeakObjectPtr<AFCMobSpawnerBase>& Spawner)
	{
		return !Spawner.IsValid();
	});

	if (ActiveMonsters.Num() == 0 && ActiveSpawnersRemaining.Num() == 0)
	{
		SetRoomState(EFCRoomState::Cleared);
	}
}

void AFCRoomBase::OnRep_RoomData()
{
	UpdateDoorSockets();
	OnSetupDoorsAndWalls(RoomData.DoorMask);
}

void AFCRoomBase::OnRep_RoomState(EFCRoomState OldState)
{
	OnRoomStateChanged.Broadcast(this, RoomState);
}

void AFCRoomBase::OnRep_IsDiscovered()
{
	OnRoomDiscoveryChanged.Broadcast(this, bIsDiscovered);
}

void AFCRoomBase::OnRep_IsVisited()
{
	// UI update triggers
}

void AFCRoomBase::SetDoorOffset(float NewDoorOffset)
{
	if (!HasAuthority() || !FMath::IsFinite(NewDoorOffset))
	{
		return;
	}

	FlushNetDormancy();
	DoorOffset = FMath::Max(100.0f, NewDoorOffset);
	if (bTriggerInsetApplied)
	{
		ApplyTriggerBoundaryInset();
	}
	UpdateDoorSockets();
}

void AFCRoomBase::SetWallThickness(float NewWallThickness)
{
	if (!HasAuthority() || !FMath::IsFinite(NewWallThickness))
	{
		return;
	}

	WallThickness = FMath::Max(10.0f, NewWallThickness);
}

void AFCRoomBase::ApplyTriggerBoundaryInset()
{
	if (!RoomBoundsTrigger)
	{
		return;
	}

	const FVector CurrentExtent = RoomBoundsTrigger->GetUnscaledBoxExtent();
	const float InsetExtent = FMath::Max(100.0f, DoorOffset - FMath::Max(0.0f, TriggerBoundaryInset));
	RoomBoundsTrigger->SetBoxExtent(FVector(InsetExtent, InsetExtent, CurrentExtent.Z));
	bTriggerInsetApplied = true;
}

void AFCRoomBase::UpdateDoorSockets()
{
	if (NorthDoorSocket)
	{
		NorthDoorSocket->SetRelativeLocation(FVector(0.0f, GetDoorOffsetForDirection(EFCDungeonDoor::North), 0.0f));
	}
	if (SouthDoorSocket)
	{
		SouthDoorSocket->SetRelativeLocation(FVector(0.0f, -GetDoorOffsetForDirection(EFCDungeonDoor::South), 0.0f));
	}
	if (EastDoorSocket)
	{
		EastDoorSocket->SetRelativeLocation(FVector(GetDoorOffsetForDirection(EFCDungeonDoor::East), 0.0f, 0.0f));
	}
	if (WestDoorSocket)
	{
		WestDoorSocket->SetRelativeLocation(FVector(-GetDoorOffsetForDirection(EFCDungeonDoor::West), 0.0f, 0.0f));
	}
}

void AFCRoomBase::SetDirectionDoorClass(uint8 DirectionBit, TSubclassOf<AFCDoorBase> InDoorClass)
{
	if (!HasAuthority())
	{
		return;
	}

	const int32 Idx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
	if (Idx != INDEX_NONE)
	{
		if (DirectionDoorClasses.Num() < 4)
		{
			DirectionDoorClasses.Init(nullptr, 4);
		}
		FlushNetDormancy();
		DirectionDoorClasses[Idx] = InDoorClass;
		if (InDoorClass)
		{
			if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(InDoorClass))
			{
				DirectionOpeningWidths[Idx] = DoorCDO->GetDoorWidth();
			}
		}
		UpdateDoorSockets();
	}
}

TSubclassOf<AFCDoorBase> AFCRoomBase::GetDirectionDoorClass(uint8 DirectionBit) const
{
	const int32 Idx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
	if (DirectionDoorClasses.IsValidIndex(Idx) && DirectionDoorClasses[Idx])
	{
		return DirectionDoorClasses[Idx];
	}
	return DefaultDoorClass;
}

float AFCRoomBase::GetDoorOffsetForDirection(uint8 DirectionBit) const
{
	// When doors are managed externally (e.g. by AFCDungeonManager), CellSize (2600cm)
	// already allocates the DoorWidth (200cm) gap between room boundaries.
	// Therefore, sockets remain flush with the room boundary (DoorOffset = 1200cm).
	if (bManageDoorsExternally)
	{
		return DoorOffset;
	}

	// For standalone rooms spawning their own doors internally:
	if (GetRoomData().DoorMask & DirectionBit)
	{
		float CustomDoorWidth = 300.0f;
		if (TSubclassOf<AFCDoorBase> DoorClass = GetDirectionDoorClass(DirectionBit))
		{
			if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(DoorClass))
			{
				CustomDoorWidth = DoorCDO->GetDoorWidth();
			}
		}
		// Adjust door socket so the gap between adjacent room door sockets equals CustomDoorWidth
		return FMath::Max(100.0f, DoorOffset - CustomDoorWidth * 0.5f);
	}

	// Where a wall is located (non-door direction), remain strictly at DoorOffset (flush with room boundary)
	return DoorOffset;
}

void AFCRoomBase::RegisterConnectedDoor(AFCDoorBase* Door)
{
	if (!HasAuthority())
	{
		return;
	}

	if (Door && !ConnectedDoors.Contains(Door))
	{
		ConnectedDoors.Add(Door);
	}
}

void AFCRoomBase::RegisterSecretWall(AFCDestructibleWall* Wall)
{
	if (!HasAuthority())
	{
		return;
	}

	if (Wall && !SecretWalls.Contains(Wall))
	{
		SecretWalls.Add(Wall);
	}
}

void AFCRoomBase::OnRep_DoorOffset()
{
	UpdateDoorSockets();
}
