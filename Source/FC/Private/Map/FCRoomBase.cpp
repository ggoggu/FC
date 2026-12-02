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
	WallInstancedMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	WallInstancedMesh->SetNumCustomDataFloats(1);

	DoorLintelInstancedMesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("DoorLintelInstancedMesh"));
	DoorLintelInstancedMesh->SetupAttachment(SceneRoot);
	DoorLintelInstancedMesh->SetCollisionProfileName(TEXT("BlockAll"));
	DoorLintelInstancedMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	DoorLintelInstancedMesh->SetNumCustomDataFloats(1);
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
	SpawnedLintelWalls.Empty();

	if (WallInstancedMesh)
	{
		WallInstancedMesh->ClearInstances();
	}
	if (DoorLintelInstancedMesh)
	{
		DoorLintelInstancedMesh->ClearInstances();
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

	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->RegisterRoom(this);
		}
	}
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
			const bool bHideLintel = bCeilingHiddenForTopDown && SpawnedLintelWalls.Contains(Wall);
			Wall->SetActorHiddenInGame(bShouldHide || bHideLintel);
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
		if (!MeshComp || MeshComp == WallInstancedMesh || MeshComp == DoorLintelInstancedMesh)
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

	if (DoorLintelInstancedMesh)
	{
		DoorLintelInstancedMesh->SetHiddenInGame(bHideCeiling);
		DoorLintelInstancedMesh->SetVisibility(!bHideCeiling, false);
	}

	for (TObjectPtr<AFCWallBase>& LintelWall : SpawnedLintelWalls)
	{
		if (IsValid(LintelWall))
		{
			LintelWall->SetActorHiddenInGame(bHideCeiling || !bIsVisuallyActive);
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

void AFCRoomBase::SetWallDirectionOpacity(uint8 DirectionBit, float Opacity)
{
	const int32 DirIdx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
	if (DirIdx < 0 || DirIdx >= 4)
	{
		return;
	}

	const float ClampedOpacity = FMath::Clamp(Opacity, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(DirectionWallOpacities[DirIdx], ClampedOpacity, 0.002f))
	{
		return;
	}

	DirectionWallOpacities[DirIdx] = ClampedOpacity;
	ApplyWallOpacitiesToVisuals(false);
}

void AFCRoomBase::SetAllWallDirectionOpacities(float NorthOpacity, float SouthOpacity, float EastOpacity, float WestOpacity)
{
	const float Desired[4] = {
		FMath::Clamp(NorthOpacity, 0.0f, 1.0f),
		FMath::Clamp(SouthOpacity, 0.0f, 1.0f),
		FMath::Clamp(EastOpacity, 0.0f, 1.0f),
		FMath::Clamp(WestOpacity, 0.0f, 1.0f)
	};

	bool bAnyChanged = false;
	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		if (!FMath::IsNearlyEqual(DirectionWallOpacities[DirIdx], Desired[DirIdx], 0.002f))
		{
			DirectionWallOpacities[DirIdx] = Desired[DirIdx];
			bAnyChanged = true;
		}
	}

	if (bAnyChanged)
	{
		ApplyWallOpacitiesToVisuals(false);
	}
}

void AFCRoomBase::ResetAllWallOpacities()
{
	SetAllWallDirectionOpacities(1.0f, 1.0f, 1.0f, 1.0f);
}

float AFCRoomBase::GetWallDirectionOpacity(uint8 DirectionBit) const
{
	const int32 DirIdx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
	return (DirIdx >= 0 && DirIdx < 4) ? DirectionWallOpacities[DirIdx] : 1.0f;
}

bool AFCRoomBase::IsWallComponentInstanceFaded(const UPrimitiveComponent* Component, int32 InstanceIndex, float OpacityThreshold) const
{
	if (!Component)
	{
		return false;
	}

	if (Component == WallInstancedMesh)
	{
		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			if (DirectionWallInstanceIndices[DirIdx].Contains(InstanceIndex))
			{
				return DirectionWallOpacities[DirIdx] < OpacityThreshold;
			}
		}

		// Corner order: [0:NE (N,E)], [1:NW (N,W)], [2:SE (S,E)], [3:SW (S,W)]
		const float CornerOpacities[4] = {
			FMath::Min(DirectionWallOpacities[0], DirectionWallOpacities[2]),
			FMath::Min(DirectionWallOpacities[0], DirectionWallOpacities[3]),
			FMath::Min(DirectionWallOpacities[1], DirectionWallOpacities[2]),
			FMath::Min(DirectionWallOpacities[1], DirectionWallOpacities[3])
		};
		for (int32 CornerIdx = 0; CornerIdx < 4; ++CornerIdx)
		{
			if (CornerPillarInstanceIndices[CornerIdx] == InstanceIndex)
			{
				return CornerOpacities[CornerIdx] < OpacityThreshold;
			}
		}
		return false;
	}

	if (Component == DoorLintelInstancedMesh)
	{
		if (bCeilingHiddenForTopDown)
		{
			return true;
		}
		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			if (DirectionLintelInstanceIndices[DirIdx].Contains(InstanceIndex))
			{
				return DirectionWallOpacities[DirIdx] < OpacityThreshold;
			}
		}
	}

	return false;
}

int32 AFCRoomBase::ResolveDirectionIndexFromLocation(const FVector& WorldLocation) const
{
	const FVector LocalOffset = GetActorTransform().InverseTransformPositionNoScale(WorldLocation);
	if (FMath::Abs(LocalOffset.Y) >= FMath::Abs(LocalOffset.X))
	{
		return (LocalOffset.Y >= 0.0f) ? 0 : 1; // North : South
	}
	return (LocalOffset.X >= 0.0f) ? 2 : 3; // East : West
}

void AFCRoomBase::ApplyWallOpacitiesToVisuals(bool bForceUpdate)
{
	// Corner pillar opacity uses the minimum of its two adjacent walls so faded walls vanish cleanly corner-to-corner
	// Corner order: [0:NE (+X,+Y)], [1:NW (-X,+Y)], [2:SE (+X,-Y)], [3:SW (-X,-Y)]
	const float CornerOpacities[4] = {
		FMath::Min(DirectionWallOpacities[0], DirectionWallOpacities[2]),
		FMath::Min(DirectionWallOpacities[0], DirectionWallOpacities[3]),
		FMath::Min(DirectionWallOpacities[1], DirectionWallOpacities[2]),
		FMath::Min(DirectionWallOpacities[1], DirectionWallOpacities[3])
	};

	if (WallInstancedMesh)
	{
		if (WallInstancedMesh->NumCustomDataFloats < 1)
		{
			WallInstancedMesh->SetNumCustomDataFloats(1);
		}

		const int32 InstanceCount = WallInstancedMesh->GetInstanceCount();
		bool bUpdatedWallISM = false;

		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			const float FadeAmount = FMath::Clamp(1.0f - DirectionWallOpacities[DirIdx], 0.0f, 1.0f);
			for (int32 InstanceIdx : DirectionWallInstanceIndices[DirIdx])
			{
				if (InstanceIdx >= 0 && InstanceIdx < InstanceCount)
				{
					WallInstancedMesh->SetCustomDataValue(InstanceIdx, 0, FadeAmount, false);
					bUpdatedWallISM = true;
				}
			}
		}

		for (int32 CornerIdx = 0; CornerIdx < 4; ++CornerIdx)
		{
			const int32 InstanceIdx = CornerPillarInstanceIndices[CornerIdx];
			if (InstanceIdx >= 0 && InstanceIdx < InstanceCount)
			{
				const float FadeAmount = FMath::Clamp(1.0f - CornerOpacities[CornerIdx], 0.0f, 1.0f);
				WallInstancedMesh->SetCustomDataValue(InstanceIdx, 0, FadeAmount, false);
				bUpdatedWallISM = true;
			}
		}

		if (bUpdatedWallISM || bForceUpdate)
		{
			WallInstancedMesh->MarkRenderStateDirty();
		}
	}

	if (DoorLintelInstancedMesh)
	{
		if (DoorLintelInstancedMesh->NumCustomDataFloats < 1)
		{
			DoorLintelInstancedMesh->SetNumCustomDataFloats(1);
		}

		const int32 LintelCount = DoorLintelInstancedMesh->GetInstanceCount();
		bool bUpdatedLintelISM = false;

		for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
		{
			const float FadeAmount = FMath::Clamp(1.0f - DirectionWallOpacities[DirIdx], 0.0f, 1.0f);
			for (int32 InstanceIdx : DirectionLintelInstanceIndices[DirIdx])
			{
				if (InstanceIdx >= 0 && InstanceIdx < LintelCount)
				{
					DoorLintelInstancedMesh->SetCustomDataValue(InstanceIdx, 0, FadeAmount, false);
					bUpdatedLintelISM = true;
				}
			}
		}

		if (bUpdatedLintelISM || bForceUpdate)
		{
			DoorLintelInstancedMesh->MarkRenderStateDirty();
		}
	}

	// Legacy spawned AFCWallBase support (when bUseInstancedWalls == false)
	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		const float DirOpacity = DirectionWallOpacities[DirIdx];
		const float FadeAmount = FMath::Clamp(1.0f - DirOpacity, 0.0f, 1.0f);
		const bool bHideWall = DirOpacity <= 0.05f;
		for (const TWeakObjectPtr<AFCWallBase>& WallPtr : DirectionSpawnedWalls[DirIdx])
		{
			if (AFCWallBase* Wall = WallPtr.Get())
			{
				if (UStaticMeshComponent* WallComp = Wall->GetWallMeshComponent())
				{
					WallComp->SetCustomPrimitiveDataFloat(0, FadeAmount);
					const bool bHideLintel = bCeilingHiddenForTopDown && SpawnedLintelWalls.Contains(Wall);
					WallComp->SetHiddenInGame(bHideWall || bHideLintel);
				}
			}
		}
	}

	for (int32 CornerIdx = 0; CornerIdx < 4; ++CornerIdx)
	{
		if (AFCWallBase* CornerWall = CornerSpawnedWalls[CornerIdx].Get())
		{
			if (UStaticMeshComponent* WallComp = CornerWall->GetWallMeshComponent())
			{
				const float FadeAmount = FMath::Clamp(1.0f - CornerOpacities[CornerIdx], 0.0f, 1.0f);
				WallComp->SetCustomPrimitiveDataFloat(0, FadeAmount);
				WallComp->SetHiddenInGame(CornerOpacities[CornerIdx] <= 0.05f);
			}
		}
	}

	// Connected doors along faded directions (include both server ConnectedDoors and client-replicated RoomVisibilitySubsystem doors)
	TArray<AFCDoorBase*> RoomDoors;
	for (TObjectPtr<AFCDoorBase>& Door : ConnectedDoors)
	{
		if (IsValid(Door))
		{
			RoomDoors.AddUnique(Door.Get());
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
		{
			VisibilitySubsystem->GetDoorsConnectedToRoom(this, RoomDoors);
		}
	}
	for (AFCDoorBase* Door : RoomDoors)
	{
		if (IsValid(Door))
		{
			const int32 DirIdx = ResolveDirectionIndexFromLocation(Door->GetActorLocation());
			Door->SetCameraFadeOpacity(DirectionWallOpacities[DirIdx]);
		}
	}

	// Secret walls along faded directions
	for (TObjectPtr<AFCDestructibleWall>& SecretWall : SecretWalls)
	{
		if (IsValid(SecretWall) && !SecretWall->IsWallDestroyed())
		{
			if (UStaticMeshComponent* IntactComp = SecretWall->GetIntactWallMeshComponent())
			{
				const int32 DirIdx = ResolveDirectionIndexFromLocation(SecretWall->GetActorLocation());
				const float DirOpacity = DirectionWallOpacities[DirIdx];
				IntactComp->SetCustomPrimitiveDataFloat(0, FMath::Clamp(1.0f - DirOpacity, 0.0f, 1.0f));
				IntactComp->SetHiddenInGame(DirOpacity <= 0.05f);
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
	if (WallInstancedMesh->NumCustomDataFloats < 1)
	{
		WallInstancedMesh->SetNumCustomDataFloats(1);
	}
	if (DoorLintelInstancedMesh)
	{
		DoorLintelInstancedMesh->ClearInstances();
		if (DoorLintelInstancedMesh->NumCustomDataFloats < 1)
		{
			DoorLintelInstancedMesh->SetNumCustomDataFloats(1);
		}
	}

	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		DirectionWallInstanceIndices[DirIdx].Reset();
		DirectionLintelInstanceIndices[DirIdx].Reset();
		CornerPillarInstanceIndices[DirIdx] = INDEX_NONE;
	}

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

	if (DoorLintelInstancedMesh)
	{
		if (UStaticMesh* WallStaticMesh = WallInstancedMesh->GetStaticMesh())
		{
			DoorLintelInstancedMesh->SetStaticMesh(WallStaticMesh);
		}
		const int32 NumMaterials = WallInstancedMesh->GetNumMaterials();
		for (int32 MatIdx = 0; MatIdx < NumMaterials; ++MatIdx)
		{
			if (UMaterialInterface* Mat = WallInstancedMesh->GetMaterial(MatIdx))
			{
				DoorLintelInstancedMesh->SetMaterial(MatIdx, Mat);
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

	auto AddSizedWallInstance = [&](const FVector& LocalPos, const FRotator& LocalRot, const FVector& Dimensions, float BaseZOffset, UInstancedStaticMeshComponent* TargetISM = nullptr) -> int32
	{
		UInstancedStaticMeshComponent* DestISM = TargetISM ? TargetISM : WallInstancedMesh.Get();
		if (!DestISM || Dimensions.X <= KINDA_SMALL_NUMBER || Dimensions.Y <= KINDA_SMALL_NUMBER || Dimensions.Z <= KINDA_SMALL_NUMBER)
		{
			return INDEX_NONE;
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
		return DestISM->AddInstance(InstanceLocalTransform, false);
	};

	// 4 non-overlapping corner pillars strictly filling [+-DoorOffset, +-(DoorOffset + WallThickness)]
	// Corner order: [0:NE (+X,+Y)], [1:NW (-X,+Y)], [2:SE (+X,-Y)], [3:SW (-X,-Y)]
	const FVector PillarDimensions(EffectiveWallThickness, EffectiveWallThickness, EffectiveWallHeight);
	CornerPillarInstanceIndices[0] = AddSizedWallInstance(FVector(WallCenterDist,  WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerPillarInstanceIndices[1] = AddSizedWallInstance(FVector(-WallCenterDist, WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerPillarInstanceIndices[2] = AddSizedWallInstance(FVector(WallCenterDist, -WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerPillarInstanceIndices[3] = AddSizedWallInstance(FVector(-WallCenterDist,-WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);

	auto AddBoundaryInstances = [&](uint8 DirectionBit, const FVector& OutwardDir, const FVector& LateralDir, const FRotator& FaceRot)
	{
		const int32 DirIdx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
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
				const int32 LeftIdx = AddSizedWallInstance(WallCenter - LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				const int32 RightIdx = AddSizedWallInstance(WallCenter + LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				if (DirIdx >= 0 && DirIdx < 4)
				{
					if (LeftIdx != INDEX_NONE) { DirectionWallInstanceIndices[DirIdx].Add(LeftIdx); }
					if (RightIdx != INDEX_NONE) { DirectionWallInstanceIndices[DirIdx].Add(RightIdx); }
				}
			}

			// Header/lintel wall above the doorway opening (kept in separate ISM so top-down mode can hide it cleanly)
			if (LintelHeight > KINDA_SMALL_NUMBER)
			{
				const FVector LintelDimensions(EffectiveWallThickness, OpeningWidth, LintelHeight);
				const int32 LintelIdx = AddSizedWallInstance(WallCenter, FaceRot, LintelDimensions, LintelBottomZ, DoorLintelInstancedMesh.Get());
				if (DirIdx >= 0 && DirIdx < 4 && LintelIdx != INDEX_NONE)
				{
					DirectionLintelInstanceIndices[DirIdx].Add(LintelIdx);
				}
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
			const int32 WallIdx = AddSizedWallInstance(WallCenter, FaceRot, WallDimensions, 0.0f);
			if (DirIdx >= 0 && DirIdx < 4 && WallIdx != INDEX_NONE)
			{
				DirectionWallInstanceIndices[DirIdx].Add(WallIdx);
			}
		}
	};

	AddBoundaryInstances(EFCDungeonDoor::North, FVector(0.0f,  1.0f, 0.0f), FVector(-1.0f,  0.0f, 0.0f), FRotator(0.0f,  90.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::South, FVector(0.0f, -1.0f, 0.0f), FVector( 1.0f,  0.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::East,  FVector( 1.0f, 0.0f, 0.0f), FVector( 0.0f,  1.0f, 0.0f), FRotator(0.0f,   0.0f, 0.0f));
	AddBoundaryInstances(EFCDungeonDoor::West,  FVector(-1.0f, 0.0f, 0.0f), FVector( 0.0f, -1.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f));

	ApplyWallOpacitiesToVisuals(true);

	if (DoorLintelInstancedMesh)
	{
		DoorLintelInstancedMesh->SetHiddenInGame(bCeilingHiddenForTopDown);
		DoorLintelInstancedMesh->SetVisibility(!bCeilingHiddenForTopDown, false);
	}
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
	SpawnedLintelWalls.Empty();
	for (int32 DirIdx = 0; DirIdx < 4; ++DirIdx)
	{
		DirectionSpawnedWalls[DirIdx].Reset();
		CornerSpawnedWalls[DirIdx].Reset();
	}

	TSubclassOf<AFCDoorBase> DoorClassToSpawn = DefaultDoorClass ? DefaultDoorClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
	TSubclassOf<AFCWallBase> WallClassToSpawn = DefaultWallClass ? DefaultWallClass : TSubclassOf<AFCWallBase>(AFCWallBase::StaticClass());

	const FTransform ActorWorldTransform = GetActorTransform();
	const float RoomSpan = DoorOffset * 2.0f;
	const float EffectiveWallThickness = FMath::Max(10.0f, WallThickness);
	const float EffectiveWallHeight = FMath::Max(100.0f, WallHeight);
	const float WallCenterDist = DoorOffset + EffectiveWallThickness * 0.5f;
	const float LintelBottomZ = FloorThickness + DoorOpeningHeight;
	const float LintelHeight = FMath::Max(0.0f, EffectiveWallHeight - LintelBottomZ);

	auto SpawnSizedWall = [&](const FVector& LocalPos, const FRotator& LocalRot, const FVector& Dimensions, float BaseZOffset, bool bIsLintel = false) -> AFCWallBase*
	{
		if (Dimensions.X <= KINDA_SMALL_NUMBER || Dimensions.Y <= KINDA_SMALL_NUMBER || Dimensions.Z <= KINDA_SMALL_NUMBER)
		{
			return nullptr;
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
			if (bIsLintel)
			{
				SpawnedLintelWalls.Add(NewWall);
				NewWall->SetActorHiddenInGame(bCeilingHiddenForTopDown || !bIsVisuallyActive);
			}
		}
		return NewWall;
	};

	// Spawn 4 non-overlapping corner pillars strictly filling [+-DoorOffset, +-(DoorOffset + WallThickness)]
	const FVector PillarDimensions(EffectiveWallThickness, EffectiveWallThickness, EffectiveWallHeight);
	CornerSpawnedWalls[0] = SpawnSizedWall(FVector(WallCenterDist,  WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerSpawnedWalls[1] = SpawnSizedWall(FVector(-WallCenterDist, WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerSpawnedWalls[2] = SpawnSizedWall(FVector(WallCenterDist, -WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);
	CornerSpawnedWalls[3] = SpawnSizedWall(FVector(-WallCenterDist,-WallCenterDist, 0.0f), FRotator::ZeroRotator, PillarDimensions, 0.0f);

	auto SpawnBoundary = [&](uint8 DirectionBit, const FVector& OutwardDir, const FVector& LateralDir, const FRotator& FaceRot)
	{
		const int32 DirIdx = EFCDungeonDoor::DirectionBitToIndex(DirectionBit);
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
				AFCWallBase* LeftWall = SpawnSizedWall(WallCenter - LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				AFCWallBase* RightWall = SpawnSizedWall(WallCenter + LateralDir * SideCenterOffset, FaceRot, SideDimensions, 0.0f);
				if (DirIdx >= 0 && DirIdx < 4)
				{
					if (LeftWall) { DirectionSpawnedWalls[DirIdx].Add(LeftWall); }
					if (RightWall) { DirectionSpawnedWalls[DirIdx].Add(RightWall); }
				}
			}

			// Header/lintel wall above the doorway opening
			if (LintelHeight > KINDA_SMALL_NUMBER)
			{
				const FVector LintelDimensions(EffectiveWallThickness, OpeningWidth, LintelHeight);
				AFCWallBase* LintelWall = SpawnSizedWall(WallCenter, FaceRot, LintelDimensions, LintelBottomZ, true);
				if (DirIdx >= 0 && DirIdx < 4 && LintelWall)
				{
					DirectionSpawnedWalls[DirIdx].Add(LintelWall);
				}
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
			AFCWallBase* SolidWall = SpawnSizedWall(WallCenter, FaceRot, WallDimensions, 0.0f);
			if (DirIdx >= 0 && DirIdx < 4 && SolidWall)
			{
				DirectionSpawnedWalls[DirIdx].Add(SolidWall);
			}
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
