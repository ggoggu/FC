#include "Map/FCDungeonManager.h"
#include "Data/FCGameplayTags.h"
#include "Containers/Queue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Game/FCGameMode.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCDoorBase.h"
#include "Map/FCRoomBase.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "Math/RandomStream.h"
#include "Net/UnrealNetwork.h"

AFCDungeonManager::AFCDungeonManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // Pure server-authoritative manager; rooms and contents replicate individually

	DefaultRooms.Add(FFCDungeonRoomWeight(AFCRoomBase::StaticClass(), 1.0f));
	SecretWallClass = AFCDestructibleWall::StaticClass();

	DefaultDoorPool.Add(FFCDungeonDoorWeight(AFCDoorBase::StaticClass(), 1.0f));
	BossDoorClass = AFCDoorBase::StaticClass();
	ShopDoorClass = AFCDoorBase::StaticClass();
	TreasureDoorClass = AFCDoorBase::StaticClass();
}

void AFCDungeonManager::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	if (HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			if (AFCGameMode* GM = World->GetAuthGameMode<AFCGameMode>())
			{
				GM->SetDungeonManager(this);
			}
		}
	}
}

void AFCDungeonManager::BeginPlay()
{
	Super::BeginPlay();

	// Dungeon generation must execute only on the authoritative server
	if (HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			if (AFCGameMode* GM = World->GetAuthGameMode<AFCGameMode>())
			{
				GM->SetDungeonManager(this);
			}
		}

		if (SpawnedRooms.Num() == 0)
		{
			GenerateDungeon();
		}
		else
		{
			TeleportPlayersToStartRoom();
		}
	}
}

void AFCDungeonManager::GenerateDungeon()
{
	if (!HasAuthority())
	{
		return;
	}

	ClearDungeon();

	// Step 1: 2D Logical Grid & Skeleton
	BuildSkeleton();

	// Step 2: Role Assignment & Secret Room Filter
	AssignRoomRoles();
	CalculateDoorMasks();

	// Step 3: Resolve Edge Door Classes (Special Rooms vs Random Pool)
	ResolveEdgeDoorways();

	// Step 4: 3D World Instantiation
	SpawnDungeonRooms();
	SpawnSharedDoorways();

	// Step 5: Secret Wall connections
	SetupSecretPassages();

	// Step 6: Setup PlayerStart in Start Room
	SetupStartRoomPlayerStart();

	// Step 7: Initial Discovery around Start Room
	RevealAdjacentRooms(StartRoomCoord);

	// Step 8: Teleport existing players to Start Room
	TeleportPlayersToStartRoom();

	OnDungeonGenerated.Broadcast();
}

void AFCDungeonManager::ClearDungeon()
{
	if (!HasAuthority())
	{
		return;
	}

	if (bSpawnedOwnPlayerStart && StartRoomPlayerStart.IsValid())
	{
		StartRoomPlayerStart->Destroy();
	}
	StartRoomPlayerStart = nullptr;
	bSpawnedOwnPlayerStart = false;

	for (TObjectPtr<AFCRoomBase>& Room : SpawnedRooms)
	{
		if (IsValid(Room))
		{
			Room->OnRoomStateChanged.RemoveAll(this);
			Room->CleanupSpawnedActors();
			if (!Room->IsActorBeingDestroyed())
			{
				Room->Destroy();
			}
		}
	}

	for (TObjectPtr<AFCDoorBase>& Door : SpawnedSharedDoors)
	{
		if (IsValid(Door) && !Door->IsActorBeingDestroyed())
		{
			Door->Destroy();
		}
	}

	SpawnedRooms.Empty();
	SpawnedRoomMap.Empty();
	SpawnedSharedDoors.Empty();
	EdgeDoorMap.Empty();
	RoomGrid.Empty();
}

void AFCDungeonManager::SetupStartRoomPlayerStart()
{
	AFCRoomBase* StartRoom = GetStartRoom();
	if (!StartRoom)
	{
		return;
	}

	const FTransform SpawnTransform = StartRoom->GetPlayerSpawnTransform();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// If we already hold a reference to an active start spot, reposition it
	if (StartRoomPlayerStart.IsValid())
	{
		if (USceneComponent* RootComp = StartRoomPlayerStart->GetRootComponent())
		{
			RootComp->SetMobility(EComponentMobility::Movable);
		}
		StartRoomPlayerStart->SetActorTransform(SpawnTransform);
		return;
	}

	// Check if there is an existing APlayerStart placed in the level
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		APlayerStart* LevelStart = *It;
		if (IsValid(LevelStart))
		{
			StartRoomPlayerStart = LevelStart;
			bSpawnedOwnPlayerStart = false;
			if (USceneComponent* RootComp = LevelStart->GetRootComponent())
			{
				RootComp->SetMobility(EComponentMobility::Movable);
			}
			LevelStart->SetActorTransform(SpawnTransform);
			return;
		}
	}

	// Otherwise spawn a dedicated APlayerStart actor at the Start Room's spawn transform
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APlayerStart* NewStart = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), SpawnTransform.GetLocation(), SpawnTransform.GetRotation().Rotator(), SpawnParams);
	if (NewStart)
	{
		StartRoomPlayerStart = NewStart;
		bSpawnedOwnPlayerStart = true;
	}
}

void AFCDungeonManager::TeleportPlayersToStartRoom()
{
	if (!HasAuthority())
	{
		return;
	}

	AFCRoomBase* StartRoom = GetStartRoom();
	if (!StartRoom)
	{
		return;
	}

	const FTransform BaseTransform = StartRoom->GetPlayerSpawnTransform();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	static const FVector PlayerOffsets[4] = {
		FVector(0.0f, 0.0f, 0.0f),
		FVector(150.0f, 0.0f, 0.0f),
		FVector(-150.0f, 0.0f, 0.0f),
		FVector(0.0f, 150.0f, 0.0f)
	};

	int32 PlayerIndex = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get())
		{
			if (APawn* PlayerPawn = PC->GetPawn())
			{
				const FVector Offset = PlayerOffsets[PlayerIndex % 4];
				const FVector TargetLocation = BaseTransform.GetLocation() + Offset;

				PlayerPawn->TeleportTo(TargetLocation, BaseTransform.GetRotation().Rotator(), false, true);
				PC->SetControlRotation(BaseTransform.GetRotation().Rotator());
				PlayerIndex++;
			}
		}
	}

	if (UFCRoomVisibilitySubsystem* VisibilitySubsystem = World->GetSubsystem<UFCRoomVisibilitySubsystem>())
	{
		VisibilitySubsystem->RefreshVisibilityForLocalPlayer();
	}
}

AFCRoomBase* AFCDungeonManager::GetRoomAt(const FIntPoint& Coord) const
{
	if (const TObjectPtr<AFCRoomBase>* FoundRoom = SpawnedRoomMap.Find(Coord))
	{
		if (IsValid(*FoundRoom))
		{
			return FoundRoom->Get();
		}
	}

	for (const TObjectPtr<AFCRoomBase>& Room : SpawnedRooms)
	{
		if (Room && Room->GetRoomData().Coordinates == Coord)
		{
			return Room.Get();
		}
	}
	return nullptr;
}

void AFCDungeonManager::RevealAdjacentRooms(const FIntPoint& CenterCoord)
{
	if (!HasAuthority())
	{
		return;
	}

	const TStaticArray<FIntPoint, 4> Adjacents = GetAdjacentCoordinates(CenterCoord);
	for (const FIntPoint& Adj : Adjacents)
	{
		AFCRoomBase* NeighborRoom = GetRoomAt(Adj);
		if (NeighborRoom && NeighborRoom->GetRoomData().RoomType != EFCRoomType::Secret)
		{
			NeighborRoom->SetDiscovered(true);
		}
	}
}

void AFCDungeonManager::HandleRoomStateChanged(AFCRoomBase* Room, EFCRoomState NewState)
{
	if (!HasAuthority() || !Room)
	{
		return;
	}

	if (NewState == EFCRoomState::Active || NewState == EFCRoomState::Cleared)
	{
		RevealAdjacentRooms(Room->GetRoomData().Coordinates);
	}
}

void AFCDungeonManager::HandleSecretWallDestroyed(AFCDestructibleWall* Wall)
{
	if (!HasAuthority() || !Wall)
	{
		return;
	}

	AFCRoomBase* SecretRoom = GetRoomAt(Wall->GetLinkedSecretRoomCoord());
	if (SecretRoom)
	{
		SecretRoom->SetDiscovered(true);
	}
}

void AFCDungeonManager::BuildSkeleton()
{
	StartRoomCoord = FIntPoint::ZeroValue;
	FIntPoint CurrentPos(0, 0);

	FFCRoomData StartRoom;
	StartRoom.Coordinates = CurrentPos;
	StartRoom.RoomType = EFCRoomType::Start;
	StartRoom.DistanceFromStart = 0;

	RoomGrid.Add(CurrentPos, StartRoom);

	TArray<FIntPoint> RoomQueue;
	RoomQueue.Add(CurrentPos);

	int32 CurrentRoomCount = 1;

	// Pick a random asymmetry bias per generation for non-compact patterns
	// 0: Vertical tendency, 1: Horizontal tendency, 2: Diagonal/L-shape tendency
	const int32 AsymmetryAxis = FMath::RandRange(0, 2);
	int32 SafetyAttempts = 2000;

	while (CurrentRoomCount < TargetRoomCount && RoomQueue.Num() > 0 && --SafetyAttempts > 0)
	{
		int32 SelectedIndex = 0;

		// 1. Choose room to expand from based on StartLocationMode and LayoutPattern
		const int32 OriginQueueIndex = RoomQueue.IndexOfByKey(FIntPoint::ZeroValue);
		if (StartLocationMode == EFCDungeonStartLocation::Center && OriginQueueIndex != INDEX_NONE && CountAdjacentRooms(FIntPoint::ZeroValue) < 3 && FMath::FRand() < 0.6f)
		{
			// In Center mode, force branches to sprout outward from (0,0) early on to ensure it is a central hub
			SelectedIndex = OriginQueueIndex;
		}
		else if (LayoutPattern == EFCDungeonLayoutPattern::Compact)
		{
			// Uniform selection produces an isotropic, roughly square/circular cluster
			SelectedIndex = FMath::RandRange(0, RoomQueue.Num() - 1);
		}
		else if (LayoutPattern == EFCDungeonLayoutPattern::Asymmetric)
		{
			// 70% chance to expand from recently added rooms (creates outward branches instead of filling center)
			if (FMath::FRand() < 0.7f && RoomQueue.Num() > 1)
			{
				const int32 RecentWindow = FMath::Min(3, RoomQueue.Num());
				SelectedIndex = RoomQueue.Num() - 1 - FMath::RandRange(0, RecentWindow - 1);
			}
			else
			{
				SelectedIndex = FMath::RandRange(0, RoomQueue.Num() - 1);
			}
		}
		else // Sprawling (Long winding arms)
		{
			// 85% chance to continue from the newest room (DFS snake)
			if (FMath::FRand() < 0.85f && RoomQueue.Num() > 1)
			{
				SelectedIndex = RoomQueue.Num() - 1;
			}
			else
			{
				SelectedIndex = FMath::RandRange(0, RoomQueue.Num() - 1);
			}
		}

		const FIntPoint ExpandPos = RoomQueue[SelectedIndex];
		const TStaticArray<FIntPoint, 4> Adjacents = GetAdjacentCoordinates(ExpandPos);

		TArray<FIntPoint> ValidEmptyAdjacents;
		for (const FIntPoint& Adj : Adjacents)
		{
			if (RoomGrid.Contains(Adj))
			{
				continue;
			}

			// Anti-Clustering: if candidate touches 2 or more existing rooms, it forms a square block loop
			if (LayoutPattern != EFCDungeonLayoutPattern::Compact && bPreventClustering)
			{
				const int32 TouchingRooms = CountAdjacentRooms(Adj);
				if (TouchingRooms > 1 && FMath::FRand() < 0.8f)
				{
					continue; // Penalize/skip to prevent square clumping
				}
			}

			ValidEmptyAdjacents.Add(Adj);
		}

		// Fallback: If anti-clustering filtered all neighbors, relax filter to keep generation moving
		if (ValidEmptyAdjacents.Num() == 0)
		{
			for (const FIntPoint& Adj : Adjacents)
			{
				if (!RoomGrid.Contains(Adj))
				{
					ValidEmptyAdjacents.Add(Adj);
				}
			}
		}

		if (ValidEmptyAdjacents.Num() > 0)
		{
			int32 ChosenIndex = 0;

			// Weighted selection for directional asymmetry
			if (LayoutPattern != EFCDungeonLayoutPattern::Compact && ValidEmptyAdjacents.Num() > 1)
			{
				TArray<float> Weights;
				for (const FIntPoint& Candidate : ValidEmptyAdjacents)
				{
					float Weight = 1.0f;
					const int32 DeltaX = FMath::Abs(Candidate.X - ExpandPos.X);
					const int32 DeltaY = FMath::Abs(Candidate.Y - ExpandPos.Y);

					if (AsymmetryAxis == 0)
					{
						// Favor vertical elongation (North / South)
						if (DeltaY > 0) Weight += 2.0f;
					}
					else if (AsymmetryAxis == 1)
					{
						// Favor horizontal elongation (East / West)
						if (DeltaX > 0) Weight += 2.0f;
					}
					else
					{
						// Favor outward growth away from Start room
						const int32 DistFromOrigin = FMath::Abs(Candidate.X) + FMath::Abs(Candidate.Y);
						Weight += (DistFromOrigin * 0.5f);
					}

					// Strongly discourage square corners
					const int32 Touching = CountAdjacentRooms(Candidate);
					if (Touching > 1)
					{
						Weight *= 0.2f;
					}

					Weights.Add(Weight);
				}

				float TotalWeight = 0.0f;
				for (float W : Weights) TotalWeight += W;
				float RandWeight = FMath::FRandRange(0.0f, TotalWeight);

				for (int32 i = 0; i < Weights.Num(); ++i)
				{
					RandWeight -= Weights[i];
					if (RandWeight <= 0.0f)
					{
						ChosenIndex = i;
						break;
					}
				}
			}
			else
			{
				ChosenIndex = FMath::RandRange(0, ValidEmptyAdjacents.Num() - 1);
			}

			const FIntPoint NewPos = ValidEmptyAdjacents[ChosenIndex];

			FFCRoomData NewRoom;
			NewRoom.Coordinates = NewPos;
			NewRoom.RoomType = EFCRoomType::Normal;
			NewRoom.DistanceFromStart = RoomGrid[ExpandPos].DistanceFromStart + 1;

			RoomGrid.Add(NewPos, NewRoom);
			RoomQueue.Add(NewPos);
			CurrentRoomCount++;
		}
		else
		{
			RoomQueue.RemoveAt(SelectedIndex);
		}
	}
}

void AFCDungeonManager::AssignRoomRoles()
{
	// 1. Determine Start Room based on StartLocationMode
	int32 MinX = 0, MaxX = 0, MinY = 0, MaxY = 0;
	for (const auto& Pair : RoomGrid)
	{
		MinX = FMath::Min(MinX, Pair.Key.X);
		MaxX = FMath::Max(MaxX, Pair.Key.X);
		MinY = FMath::Min(MinY, Pair.Key.Y);
		MaxY = FMath::Max(MaxY, Pair.Key.Y);
	}
	const FVector2D BoundingCenter(static_cast<float>(MinX + MaxX) * 0.5f, static_cast<float>(MinY + MaxY) * 0.5f);

	if (StartLocationMode == EFCDungeonStartLocation::Edge)
	{
		// Find dead-end / leaf rooms on the outer perimeter
		TArray<FIntPoint> CandidateStarts;
		for (const auto& Pair : RoomGrid)
		{
			if (CountAdjacentRooms(Pair.Key) == 1)
			{
				CandidateStarts.Add(Pair.Key);
			}
		}

		// Fallback: If no dead-end leaf rooms exist, choose rooms with minimal degree
		if (CandidateStarts.Num() == 0)
		{
			int32 MinNeighbors = 4;
			for (const auto& Pair : RoomGrid)
			{
				MinNeighbors = FMath::Min(MinNeighbors, CountAdjacentRooms(Pair.Key));
			}
			for (const auto& Pair : RoomGrid)
			{
				if (CountAdjacentRooms(Pair.Key) == MinNeighbors)
				{
					CandidateStarts.Add(Pair.Key);
				}
			}
		}

		// Pick the candidate furthest from the geometric bounding center (outer perimeter leaf)
		FIntPoint BestEdgeStart = FIntPoint::ZeroValue;
		float MaxDistSqFromCenter = -1.0f;

		for (const FIntPoint& Candidate : CandidateStarts)
		{
			const float DistSq = FVector2D::DistSquared(FVector2D(Candidate.X, Candidate.Y), BoundingCenter);
			if (DistSq > MaxDistSqFromCenter)
			{
				MaxDistSqFromCenter = DistSq;
				BestEdgeStart = Candidate;
			}
		}

		// Reassign old start (0, 0) to Normal room
		if (RoomGrid.Contains(FIntPoint::ZeroValue))
		{
			RoomGrid[FIntPoint::ZeroValue].RoomType = EFCRoomType::Normal;
		}

		// Set selected edge leaf as Start Room
		StartRoomCoord = BestEdgeStart;
		RoomGrid[StartRoomCoord].RoomType = EFCRoomType::Start;
	}
	else
	{
		// Center mode: Keep (0, 0) as Start Room
		StartRoomCoord = FIntPoint::ZeroValue;
		if (RoomGrid.Contains(StartRoomCoord))
		{
			RoomGrid[StartRoomCoord].RoomType = EFCRoomType::Start;
		}
	}

	// Recalculate true BFS path distances from the chosen Start Room
	RecalculateDistancesFrom(StartRoomCoord);

	// 2. Collect leaf rooms (dead ends) excluding Start Room
	TArray<FIntPoint> LeafRooms;
	for (const auto& Pair : RoomGrid)
	{
		if (Pair.Key == StartRoomCoord || Pair.Value.RoomType == EFCRoomType::Start)
		{
			continue;
		}

		if (CountAdjacentRooms(Pair.Key) == 1)
		{
			LeafRooms.Add(Pair.Key);
		}
	}

	// 3. Assign Boss Room to the furthest leaf room from Start Room
	FIntPoint BossPos = FIntPoint::ZeroValue;
	int32 MaxDist = -1;

	for (const FIntPoint& Leaf : LeafRooms)
	{
		const int32 Dist = RoomGrid[Leaf].DistanceFromStart;
		if (Dist > MaxDist)
		{
			MaxDist = Dist;
			BossPos = Leaf;
		}
	}

	// Fallback if no leaf room found
	if (!RoomGrid.Contains(BossPos) || BossPos == StartRoomCoord)
	{
		for (const auto& Pair : RoomGrid)
		{
			if (Pair.Key != StartRoomCoord && Pair.Value.DistanceFromStart > MaxDist)
			{
				MaxDist = Pair.Value.DistanceFromStart;
				BossPos = Pair.Key;
			}
		}
	}

	if (RoomGrid.Contains(BossPos))
	{
		RoomGrid[BossPos].RoomType = EFCRoomType::Boss;
		LeafRooms.Remove(BossPos);
	}

	// 4. Assign Treasure and Shop
	auto PickSpecialRoom = [&](EFCRoomType Type)
	{
		if (LeafRooms.Num() > 0)
		{
			const int32 Idx = FMath::RandRange(0, LeafRooms.Num() - 1);
			RoomGrid[LeafRooms[Idx]].RoomType = Type;
			LeafRooms.RemoveAt(Idx);
		}
		else
		{
			TArray<FIntPoint> NormalCandidates;
			for (const auto& Pair : RoomGrid)
			{
				if (Pair.Value.RoomType == EFCRoomType::Normal && Pair.Key != StartRoomCoord && Pair.Value.DistanceFromStart >= 2)
				{
					NormalCandidates.Add(Pair.Key);
				}
			}
			if (NormalCandidates.Num() > 0)
			{
				const int32 Idx = FMath::RandRange(0, NormalCandidates.Num() - 1);
				RoomGrid[NormalCandidates[Idx]].RoomType = Type;
			}
		}
	};

	PickSpecialRoom(EFCRoomType::Treasure);
	PickSpecialRoom(EFCRoomType::Shop);

	// 5. Assign Secret Room (Isaac rule: adjacent to >=2 rooms, not adjacent to Boss)
	TArray<FIntPoint> SecretCandidates;

	const int32 SecretMinX = MinX - 1;
	const int32 SecretMaxX = MaxX + 1;
	const int32 SecretMinY = MinY - 1;
	const int32 SecretMaxY = MaxY + 1;

	for (int32 X = SecretMinX; X <= SecretMaxX; ++X)
	{
		for (int32 Y = SecretMinY; Y <= SecretMaxY; ++Y)
		{
			const FIntPoint CheckPos(X, Y);
			if (RoomGrid.Contains(CheckPos))
			{
				continue;
			}

			const int32 AdjCount = CountAdjacentRooms(CheckPos);
			if (AdjCount >= 2)
			{
				if (!HasAdjacentRoomOfType(CheckPos, EFCRoomType::Boss))
				{
					SecretCandidates.Add(CheckPos);
				}
			}
		}
	}

	int32 PlacedSecretRooms = 0;
	while (PlacedSecretRooms < MaxSecretRooms && SecretCandidates.Num() > 0)
	{
		const int32 SecretIdx = FMath::RandRange(0, SecretCandidates.Num() - 1);
		const FIntPoint SecretPos = SecretCandidates[SecretIdx];
		SecretCandidates.RemoveAt(SecretIdx);

		// Never place two secret rooms adjacent to each other
		if (HasAdjacentRoomOfType(SecretPos, EFCRoomType::Secret))
		{
			continue;
		}

		FFCRoomData SecretRoom;
		SecretRoom.Coordinates = SecretPos;
		SecretRoom.RoomType = EFCRoomType::Secret;
		SecretRoom.DistanceFromStart = 0;

		RoomGrid.Add(SecretPos, SecretRoom);
		PlacedSecretRooms++;
	}
}

void AFCDungeonManager::CalculateDoorMasks()
{
	for (auto& Pair : RoomGrid)
	{
		const FIntPoint Pos = Pair.Key;
		const bool bIsCurrentSecret = (Pair.Value.RoomType == EFCRoomType::Secret);
		uint8 NormalMask = 0;
		uint8 SecretMask = 0;

		auto CheckRoom = [&](uint8 DirectionBit, const FIntPoint& NeighborCoord)
		{
			if (const FFCRoomData* Neighbor = RoomGrid.Find(NeighborCoord))
			{
				const bool bIsNeighborSecret = (Neighbor->RoomType == EFCRoomType::Secret);
				if (bIsNeighborSecret != bIsCurrentSecret)
				{
					SecretMask |= DirectionBit;
				}
				else if (!bIsCurrentSecret && !bIsNeighborSecret)
				{
					NormalMask |= DirectionBit;
				}
			}
		};

		CheckRoom(EFCDungeonDoor::North, FIntPoint(Pos.X, Pos.Y + 1));
		CheckRoom(EFCDungeonDoor::South, FIntPoint(Pos.X, Pos.Y - 1));
		CheckRoom(EFCDungeonDoor::East,  FIntPoint(Pos.X + 1, Pos.Y));
		CheckRoom(EFCDungeonDoor::West,  FIntPoint(Pos.X - 1, Pos.Y));

		Pair.Value.DoorMask = bIsCurrentSecret ? 0 : NormalMask;
		Pair.Value.SecretDoorMask = SecretMask;
	}
}

void AFCDungeonManager::SpawnDungeonRooms()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector OriginLocation = GetActorLocation();

	// Sort coordinates by DistanceFromStart ascending so rooms near the Start Room receive distinct variants first
	TArray<FIntPoint> OrderedCoords;
	RoomGrid.GetKeys(OrderedCoords);
	OrderedCoords.Sort([this](const FIntPoint& A, const FIntPoint& B)
	{
		const int32 DistA = RoomGrid[A].DistanceFromStart;
		const int32 DistB = RoomGrid[B].DistanceFromStart;
		if (DistA != DistB)
		{
			return DistA < DistB;
		}
		if (A.X != B.X)
		{
			return A.X < B.X;
		}
		return A.Y < B.Y;
	});

	TMap<FIntPoint, TSubclassOf<AFCRoomBase>> AssignedNormalClasses;
	TMap<TSubclassOf<AFCRoomBase>, int32> NormalRoomUsageCounts;
	const bool bHasNormalTagOverride = RoomTagClassMap.Contains(FCGameplayTags::Dungeon_Room_Normal.GetTag()) &&
		RoomTagClassMap[FCGameplayTags::Dungeon_Room_Normal.GetTag()] != nullptr;

	for (const FIntPoint& Coord : OrderedCoords)
	{
		const FFCRoomData& Data = RoomGrid[Coord];

		const FVector WorldLocation = OriginLocation + FVector(Coord.X * CellSize, Coord.Y * CellSize, 0.0f);
		const FTransform SpawnTransform(FRotator::ZeroRotator, WorldLocation, FVector::OneVector);

		TSubclassOf<AFCRoomBase> RoomClass = nullptr;
		if (Data.RoomType == EFCRoomType::Normal && bAvoidAdjacentDuplicateNormalRooms && !bHasNormalTagOverride)
		{
			RoomClass = SelectNormalRoomClassForCoord(Coord, AssignedNormalClasses, NormalRoomUsageCounts);
		}
		else
		{
			RoomClass = GetRoomClassForType(Data.RoomType);
		}
		if (!RoomClass)
		{
			RoomClass = GetRandomDefaultRoomClass();
		}

		if (Data.RoomType == EFCRoomType::Normal && RoomClass)
		{
			AssignedNormalClasses.Add(Coord, RoomClass);
			NormalRoomUsageCounts.FindOrAdd(RoomClass) += 1;
		}

		AFCRoomBase* SpawnedRoom = World->SpawnActorDeferred<AFCRoomBase>(
			RoomClass,
			SpawnTransform,
			this,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn
		);
		if (SpawnedRoom)
		{
			SpawnedRoom->SetManageDoorsExternally(true);

			if (bAutoSyncDoorOffsetToCellSize)
			{
				const float TargetDoorOffset = (CellSize - DoorWidth) * 0.5f;
				SpawnedRoom->SetDoorOffset(TargetDoorOffset);
			}

			const float InterRoomGap = FMath::Max(20.0f, CellSize - SpawnedRoom->GetDoorOffset() * 2.0f);
			SpawnedRoom->SetWallThickness(InterRoomGap * 0.5f);

			auto ConfigureDirectionDoor = [&](uint8 DirectionBit, const FIntPoint& NeighborCoord)
			{
				if (Data.DoorMask & DirectionBit)
				{
					const FFCDungeonEdgeKey EdgeKey(Coord, NeighborCoord);
					if (const TSubclassOf<AFCDoorBase>* FoundClass = EdgeDoorMap.Find(EdgeKey))
					{
						SpawnedRoom->SetDirectionDoorClass(DirectionBit, *FoundClass);
					}
				}
			};

			ConfigureDirectionDoor(EFCDungeonDoor::North, FIntPoint(Coord.X, Coord.Y + 1));
			ConfigureDirectionDoor(EFCDungeonDoor::South, FIntPoint(Coord.X, Coord.Y - 1));
			ConfigureDirectionDoor(EFCDungeonDoor::East,  FIntPoint(Coord.X + 1, Coord.Y));
			ConfigureDirectionDoor(EFCDungeonDoor::West,  FIntPoint(Coord.X - 1, Coord.Y));

			UGameplayStatics::FinishSpawningActor(SpawnedRoom, SpawnTransform);

			SpawnedRoom->UpdateDoorSockets();
			SpawnedRoom->InitializeRoom(Data);
			SpawnedRoom->OnRoomStateChanged.AddDynamic(this, &AFCDungeonManager::HandleRoomStateChanged);
			SpawnedRooms.Add(SpawnedRoom);
			SpawnedRoomMap.Add(Coord, SpawnedRoom);
		}
	}
}

void AFCDungeonManager::ResolveEdgeDoorways()
{
	EdgeDoorMap.Empty();

	auto CheckAndRegisterEdge = [&](const FIntPoint& Pos, uint8 DirectionBit, const FIntPoint& NeighborPos)
	{
		const FFCRoomData* CurrentData = RoomGrid.Find(Pos);
		if (!CurrentData || !(CurrentData->DoorMask & DirectionBit))
		{
			return;
		}

		const FFCDungeonEdgeKey EdgeKey(Pos, NeighborPos);
		if (!EdgeDoorMap.Contains(EdgeKey))
		{
			TSubclassOf<AFCDoorBase> ResolvedClass = ResolveDoorClassBetween(Pos, NeighborPos);
			EdgeDoorMap.Add(EdgeKey, ResolvedClass);
		}
	};

	for (const auto& Pair : RoomGrid)
	{
		const FIntPoint& Pos = Pair.Key;
		CheckAndRegisterEdge(Pos, EFCDungeonDoor::North, FIntPoint(Pos.X, Pos.Y + 1));
		CheckAndRegisterEdge(Pos, EFCDungeonDoor::South, FIntPoint(Pos.X, Pos.Y - 1));
		CheckAndRegisterEdge(Pos, EFCDungeonDoor::East,  FIntPoint(Pos.X + 1, Pos.Y));
		CheckAndRegisterEdge(Pos, EFCDungeonDoor::West,  FIntPoint(Pos.X - 1, Pos.Y));
	}
}

void AFCDungeonManager::SpawnSharedDoorways()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (const auto& Pair : EdgeDoorMap)
	{
		const FFCDungeonEdgeKey& Edge = Pair.Key;
		TSubclassOf<AFCDoorBase> DoorClass = Pair.Value ? Pair.Value : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());

		AFCRoomBase* RoomA = GetRoomAt(Edge.RoomA);
		AFCRoomBase* RoomB = GetRoomAt(Edge.RoomB);

		if (!RoomA || !RoomB)
		{
			continue;
		}

		// Determine direction from RoomA to RoomB, and opposite from RoomB to RoomA
		uint8 DirectionFromA = 0;
		uint8 DirectionFromB = 0;
		if (Edge.RoomB.Y > Edge.RoomA.Y)
		{
			DirectionFromA = EFCDungeonDoor::North;
			DirectionFromB = EFCDungeonDoor::South;
		}
		else if (Edge.RoomB.Y < Edge.RoomA.Y)
		{
			DirectionFromA = EFCDungeonDoor::South;
			DirectionFromB = EFCDungeonDoor::North;
		}
		else if (Edge.RoomB.X > Edge.RoomA.X)
		{
			DirectionFromA = EFCDungeonDoor::East;
			DirectionFromB = EFCDungeonDoor::West;
		}
		else if (Edge.RoomB.X < Edge.RoomA.X)
		{
			DirectionFromA = EFCDungeonDoor::West;
			DirectionFromB = EFCDungeonDoor::East;
		}

		const FTransform SocketTransformA = RoomA->GetDoorSocketTransform(DirectionFromA);
		const FTransform SocketTransformB = RoomB->GetDoorSocketTransform(DirectionFromB);

		// Door is placed at the exact midpoint bridging Room A's boundary and Room B's boundary
		const FVector DoorLocation = (SocketTransformA.GetLocation() + SocketTransformB.GetLocation()) * 0.5f;
		const FRotator DoorRotation = SocketTransformA.GetRotation().Rotator();
		const FTransform DoorTransform(DoorRotation, DoorLocation, FVector::OneVector);
		const float RoomGapDepth = FMath::Max(50.0f, static_cast<float>(FVector::Dist(SocketTransformA.GetLocation(), SocketTransformB.GetLocation())));

		AFCDoorBase* NewDoor = World->SpawnActorDeferred<AFCDoorBase>(
			DoorClass,
			DoorTransform,
			this,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn
		);
		if (NewDoor)
		{
			NewDoor->SetPassageDepth(RoomGapDepth);
			NewDoor->SetConnectedRooms(RoomA, RoomB);
			UGameplayStatics::FinishSpawningActor(NewDoor, DoorTransform);

			RoomA->RegisterConnectedDoor(NewDoor);
			RoomB->RegisterConnectedDoor(NewDoor);
			SpawnedSharedDoors.Add(NewDoor);
		}
	}
}

void AFCDungeonManager::SetupSecretPassages()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TSubclassOf<AFCDestructibleWall> WallClass = SecretWallClass ? SecretWallClass : TSubclassOf<AFCDestructibleWall>(AFCDestructibleWall::StaticClass());

	for (const auto& Pair : RoomGrid)
	{
		if (Pair.Value.RoomType != EFCRoomType::Secret)
		{
			continue;
		}

		const FIntPoint SecretCoord = Pair.Key;
		AFCRoomBase* SecretRoom = GetRoomAt(SecretCoord);
		if (!SecretRoom)
		{
			continue;
		}

		// Place bombable wall + permanent passage floor cleanly at the midpoint bridging Neighbor and Secret room
		auto CheckAndSpawnSecretWall = [&](const FIntPoint& NeighborCoord, uint8 NeighborToSecretDir, uint8 SecretToNeighborDir)
		{
			if (const FFCRoomData* NeighborData = RoomGrid.Find(NeighborCoord))
			{
				if (NeighborData->RoomType != EFCRoomType::Secret)
				{
					AFCRoomBase* NeighborRoom = GetRoomAt(NeighborCoord);
					if (NeighborRoom)
					{
						const FTransform NeighborSocket = NeighborRoom->GetDoorSocketTransform(NeighborToSecretDir);
						const FTransform SecretSocket = SecretRoom->GetDoorSocketTransform(SecretToNeighborDir);

						const FVector MidpointLocation = (NeighborSocket.GetLocation() + SecretSocket.GetLocation()) * 0.5f;
						const FRotator WallRotation = NeighborSocket.GetRotation().Rotator();
						const FTransform WallTransform(WallRotation, MidpointLocation, FVector::OneVector);

						const float GapDepth = FMath::Max(50.0f, static_cast<float>(FVector::Dist(NeighborSocket.GetLocation(), SecretSocket.GetLocation())));
						const float SpanLength = NeighborRoom->GetDoorOffset() * 2.0f;
						const float WallHeight = NeighborRoom->GetWallHeight();
						const float FloorThick = NeighborRoom->GetFloorThickness();

						AFCDestructibleWall* SecretWall = World->SpawnActorDeferred<AFCDestructibleWall>(
							WallClass,
							WallTransform,
							NeighborRoom,
							nullptr,
							ESpawnActorCollisionHandlingMethod::AlwaysSpawn
						);
						if (SecretWall)
						{
							SecretWall->SetLinkedSecretRoomCoord(SecretCoord);
							SecretWall->SetWallDimensions(FVector(GapDepth, SpanLength, WallHeight), FloorThick);
							UGameplayStatics::FinishSpawningActor(SecretWall, WallTransform);

							SecretWall->OnWallDestroyed.AddDynamic(this, &AFCDungeonManager::HandleSecretWallDestroyed);
							NeighborRoom->RegisterSecretWall(SecretWall);
						}
					}
				}
			}
		};

		CheckAndSpawnSecretWall(FIntPoint(SecretCoord.X, SecretCoord.Y - 1), EFCDungeonDoor::North, EFCDungeonDoor::South);
		CheckAndSpawnSecretWall(FIntPoint(SecretCoord.X, SecretCoord.Y + 1), EFCDungeonDoor::South, EFCDungeonDoor::North);
		CheckAndSpawnSecretWall(FIntPoint(SecretCoord.X - 1, SecretCoord.Y), EFCDungeonDoor::East,  EFCDungeonDoor::West);
		CheckAndSpawnSecretWall(FIntPoint(SecretCoord.X + 1, SecretCoord.Y), EFCDungeonDoor::West,  EFCDungeonDoor::East);
	}
}

TSubclassOf<AFCRoomBase> AFCDungeonManager::GetRandomDefaultRoomClass() const
{
	// Calculate total weight of valid entries
	float TotalWeight = 0.0f;
	int32 ValidCount = 0;
	TSubclassOf<AFCRoomBase> FirstValidClass = nullptr;

	for (const FFCDungeonRoomWeight& Entry : DefaultRooms)
	{
		if (Entry.RoomClass && Entry.Weight > 0.0f)
		{
			TotalWeight += Entry.Weight;
			ValidCount++;
			if (!FirstValidClass)
			{
				FirstValidClass = Entry.RoomClass;
			}
		}
	}

	// If no valid weighted entry exists, fallback to AFCRoomBase
	if (ValidCount == 0 || TotalWeight <= 0.0f)
	{
		return AFCRoomBase::StaticClass();
	}

	// Fast path for single option
	if (ValidCount == 1)
	{
		return FirstValidClass;
	}

	// Weighted random selection
	const float RandomRoll = FMath::FRandRange(0.0f, TotalWeight);
	float AccumulatedWeight = 0.0f;

	for (const FFCDungeonRoomWeight& Entry : DefaultRooms)
	{
		if (Entry.RoomClass && Entry.Weight > 0.0f)
		{
			AccumulatedWeight += Entry.Weight;
			if (RandomRoll <= AccumulatedWeight)
			{
				return Entry.RoomClass;
			}
		}
	}

	return FirstValidClass;
}

TSubclassOf<AFCRoomBase> AFCDungeonManager::SelectNormalRoomClassForCoord(
	const FIntPoint& Coord,
	const TMap<FIntPoint, TSubclassOf<AFCRoomBase>>& AssignedNormalClasses,
	const TMap<TSubclassOf<AFCRoomBase>, int32>& UsageCounts) const
{
	TArray<const FFCDungeonRoomWeight*> ValidEntries;
	ValidEntries.Reserve(DefaultRooms.Num());
	for (const FFCDungeonRoomWeight& Entry : DefaultRooms)
	{
		if (Entry.RoomClass && Entry.Weight > 0.0f)
		{
			ValidEntries.Add(&Entry);
		}
	}

	if (ValidEntries.Num() == 0)
	{
		return AFCRoomBase::StaticClass();
	}
	if (ValidEntries.Num() == 1)
	{
		return ValidEntries[0]->RoomClass;
	}

	// Gather classes already assigned to orthogonal neighbors
	TSet<UClass*> NeighborClasses;
	for (const FIntPoint& AdjCoord : GetAdjacentCoordinates(Coord))
	{
		if (const TSubclassOf<AFCRoomBase>* AdjClass = AssignedNormalClasses.Find(AdjCoord))
		{
			if (*AdjClass)
			{
				NeighborClasses.Add(AdjClass->Get());
			}
		}
	}

	// Prefer entries not used by any orthogonal neighbor
	TArray<const FFCDungeonRoomWeight*> NonNeighborEntries;
	NonNeighborEntries.Reserve(ValidEntries.Num());
	for (const FFCDungeonRoomWeight* Entry : ValidEntries)
	{
		if (!NeighborClasses.Contains(Entry->RoomClass.Get()))
		{
			NonNeighborEntries.Add(Entry);
		}
	}

	const TArray<const FFCDungeonRoomWeight*>& ActivePool = (NonNeighborEntries.Num() > 0) ? NonNeighborEntries : ValidEntries;

	// Prefer unused variants first so every configured normal room appears before repeating
	int32 MinUsage = TNumericLimits<int32>::Max();
	for (const FFCDungeonRoomWeight* Entry : ActivePool)
	{
		const int32* FoundCount = UsageCounts.Find(Entry->RoomClass);
		const int32 Count = FoundCount ? *FoundCount : 0;
		if (Count < MinUsage)
		{
			MinUsage = Count;
		}
	}

	TArray<TPair<TSubclassOf<AFCRoomBase>, float>> WeightedCandidates;
	WeightedCandidates.Reserve(ActivePool.Num());
	float TotalWeight = 0.0f;

	for (const FFCDungeonRoomWeight* Entry : ActivePool)
	{
		const int32* FoundCount = UsageCounts.Find(Entry->RoomClass);
		const int32 Count = FoundCount ? *FoundCount : 0;
		if (MinUsage == 0 && Count > 0)
		{
			continue;
		}

		const float EffectiveWeight = Entry->Weight / static_cast<float>(1 + Count);
		if (EffectiveWeight > 0.0f)
		{
			WeightedCandidates.Emplace(Entry->RoomClass, EffectiveWeight);
			TotalWeight += EffectiveWeight;
		}
	}

	if (WeightedCandidates.Num() == 0 || TotalWeight <= 0.0f)
	{
		return ActivePool[0]->RoomClass;
	}

	const float RandomRoll = FMath::FRandRange(0.0f, TotalWeight);
	float AccumulatedWeight = 0.0f;
	for (const TPair<TSubclassOf<AFCRoomBase>, float>& Candidate : WeightedCandidates)
	{
		AccumulatedWeight += Candidate.Value;
		if (RandomRoll <= AccumulatedWeight)
		{
			return Candidate.Key;
		}
	}

	return WeightedCandidates.Last().Key;
}

TSubclassOf<AFCDoorBase> AFCDungeonManager::GetRandomDoorFromPool() const
{
	float TotalWeight = 0.0f;
	int32 ValidCount = 0;
	TSubclassOf<AFCDoorBase> FirstValidClass = nullptr;

	for (const FFCDungeonDoorWeight& Entry : DefaultDoorPool)
	{
		if (Entry.DoorClass && Entry.Weight > 0.0f)
		{
			TotalWeight += Entry.Weight;
			ValidCount++;
			if (!FirstValidClass)
			{
				FirstValidClass = Entry.DoorClass;
			}
		}
	}

	if (ValidCount == 0 || TotalWeight <= 0.0f)
	{
		return FirstValidClass ? FirstValidClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
	}

	if (ValidCount == 1)
	{
		return FirstValidClass;
	}

	const float RandomRoll = FMath::FRandRange(0.0f, TotalWeight);
	float AccumulatedWeight = 0.0f;

	for (const FFCDungeonDoorWeight& Entry : DefaultDoorPool)
	{
		if (Entry.DoorClass && Entry.Weight > 0.0f)
		{
			AccumulatedWeight += Entry.Weight;
			if (RandomRoll <= AccumulatedWeight)
			{
				return Entry.DoorClass;
			}
		}
	}

	return FirstValidClass ? FirstValidClass : TSubclassOf<AFCDoorBase>(AFCDoorBase::StaticClass());
}

float AFCDungeonManager::GetDoorWidthForEdge(const FIntPoint& RoomA, const FIntPoint& RoomB) const
{
	const FFCDungeonEdgeKey EdgeKey(RoomA, RoomB);
	if (const TSubclassOf<AFCDoorBase>* FoundClass = EdgeDoorMap.Find(EdgeKey))
	{
		if (*FoundClass)
		{
			if (const AFCDoorBase* DoorCDO = GetDefault<AFCDoorBase>(*FoundClass))
			{
				return DoorCDO->GetDoorWidth();
			}
		}
	}
	return DoorWidth;
}

FGameplayTag AFCDungeonManager::GetRoomTypeTag(EFCRoomType Type)
{
	static const TMap<EFCRoomType, FGameplayTag> TypeToTagMap = {
		{ EFCRoomType::Normal,   FCGameplayTags::Dungeon_Room_Normal.GetTag() },
		{ EFCRoomType::Start,    FCGameplayTags::Dungeon_Room_Start.GetTag() },
		{ EFCRoomType::Boss,     FCGameplayTags::Dungeon_Room_Boss.GetTag() },
		{ EFCRoomType::Shop,     FCGameplayTags::Dungeon_Room_Shop.GetTag() },
		{ EFCRoomType::Treasure, FCGameplayTags::Dungeon_Room_Treasure.GetTag() },
		{ EFCRoomType::Secret,   FCGameplayTags::Dungeon_Room_Secret.GetTag() }
	};

	if (const FGameplayTag* FoundTag = TypeToTagMap.Find(Type))
	{
		return *FoundTag;
	}
	return FCGameplayTags::Dungeon_Room_Normal.GetTag();
}

TSubclassOf<AFCRoomBase> AFCDungeonManager::GetRoomClassForTag(FGameplayTag RoomTag) const
{
	if (const TSubclassOf<AFCRoomBase>* MappedClass = RoomTagClassMap.Find(RoomTag))
	{
		if (*MappedClass)
		{
			return *MappedClass;
		}
	}

	const TMap<FGameplayTag, TSubclassOf<AFCRoomBase>> LegacyRoomMap = {
		{ FCGameplayTags::Dungeon_Room_Start.GetTag(),    StartRoomClass },
		{ FCGameplayTags::Dungeon_Room_Boss.GetTag(),     BossRoomClass },
		{ FCGameplayTags::Dungeon_Room_Shop.GetTag(),     ShopRoomClass },
		{ FCGameplayTags::Dungeon_Room_Treasure.GetTag(), TreasureRoomClass },
		{ FCGameplayTags::Dungeon_Room_Secret.GetTag(),   SecretRoomClass }
	};

	if (const TSubclassOf<AFCRoomBase>* FallbackClass = LegacyRoomMap.Find(RoomTag))
	{
		if (*FallbackClass)
		{
			return *FallbackClass;
		}
	}

	return GetRandomDefaultRoomClass();
}

TSubclassOf<AFCDoorBase> AFCDungeonManager::GetDoorClassForTag(FGameplayTag RoomTag) const
{
	if (const TSubclassOf<AFCDoorBase>* MappedDoor = DoorTagClassMap.Find(RoomTag))
	{
		if (*MappedDoor)
		{
			return *MappedDoor;
		}
	}

	const TMap<FGameplayTag, TSubclassOf<AFCDoorBase>> LegacyDoorMap = {
		{ FCGameplayTags::Dungeon_Room_Boss.GetTag(),     BossDoorClass },
		{ FCGameplayTags::Dungeon_Room_Shop.GetTag(),     ShopDoorClass },
		{ FCGameplayTags::Dungeon_Room_Treasure.GetTag(), TreasureDoorClass }
	};

	if (const TSubclassOf<AFCDoorBase>* FallbackDoor = LegacyDoorMap.Find(RoomTag))
	{
		if (*FallbackDoor)
		{
			return *FallbackDoor;
		}
	}

	return nullptr;
}

TSubclassOf<AFCDoorBase> AFCDungeonManager::ResolveDoorClassBetween(const FIntPoint& RoomA, const FIntPoint& RoomB) const
{
	const FFCRoomData* DataA = RoomGrid.Find(RoomA);
	const FFCRoomData* DataB = RoomGrid.Find(RoomB);

	const FGameplayTag TagA = GetRoomTypeTag(DataA ? DataA->RoomType : EFCRoomType::Normal);
	const FGameplayTag TagB = GetRoomTypeTag(DataB ? DataB->RoomType : EFCRoomType::Normal);

	// Priority order for special doorway overrides (Boss > Shop > Treasure > custom RoomTag)
	const TArray<FGameplayTag, TInlineAllocator<3>> PriorityTags = {
		FCGameplayTags::Dungeon_Room_Boss.GetTag(),
		FCGameplayTags::Dungeon_Room_Shop.GetTag(),
		FCGameplayTags::Dungeon_Room_Treasure.GetTag()
	};

	for (const FGameplayTag& PriorityTag : PriorityTags)
	{
		if (TagA == PriorityTag || TagB == PriorityTag)
		{
			if (TSubclassOf<AFCDoorBase> SpecialDoor = GetDoorClassForTag(PriorityTag))
			{
				return SpecialDoor;
			}
		}
	}

	if (TSubclassOf<AFCDoorBase> CustomDoorA = GetDoorClassForTag(TagA))
	{
		return CustomDoorA;
	}
	if (TSubclassOf<AFCDoorBase> CustomDoorB = GetDoorClassForTag(TagB))
	{
		return CustomDoorB;
	}

	return GetRandomDoorFromPool();
}

TSubclassOf<AFCRoomBase> AFCDungeonManager::GetRoomClassForType(EFCRoomType Type) const
{
	return GetRoomClassForTag(GetRoomTypeTag(Type));
}

TStaticArray<FIntPoint, 4> AFCDungeonManager::GetAdjacentCoordinates(const FIntPoint& Coord) const
{
	TStaticArray<FIntPoint, 4> Adjacents;
	Adjacents[0] = FIntPoint(Coord.X, Coord.Y + 1); // North
	Adjacents[1] = FIntPoint(Coord.X, Coord.Y - 1); // South
	Adjacents[2] = FIntPoint(Coord.X + 1, Coord.Y); // East
	Adjacents[3] = FIntPoint(Coord.X - 1, Coord.Y); // West
	return Adjacents;
}

int32 AFCDungeonManager::CountAdjacentRooms(const FIntPoint& Coord) const
{
	int32 Count = 0;
	const TStaticArray<FIntPoint, 4> Adjacents = GetAdjacentCoordinates(Coord);
	for (const FIntPoint& Adj : Adjacents)
	{
		if (RoomGrid.Contains(Adj))
		{
			Count++;
		}
	}
	return Count;
}

bool AFCDungeonManager::HasAdjacentRoomOfType(const FIntPoint& Coord, EFCRoomType Type) const
{
	const TStaticArray<FIntPoint, 4> Adjacents = GetAdjacentCoordinates(Coord);
	for (const FIntPoint& Adj : Adjacents)
	{
		if (const FFCRoomData* Room = RoomGrid.Find(Adj))
		{
			if (Room->RoomType == Type)
			{
				return true;
			}
		}
	}
	return false;
}

void AFCDungeonManager::RecalculateDistancesFrom(const FIntPoint& OriginCoord)
{
	for (auto& Pair : RoomGrid)
	{
		Pair.Value.DistanceFromStart = -1;
	}

	if (!RoomGrid.Contains(OriginCoord))
	{
		return;
	}

	RoomGrid[OriginCoord].DistanceFromStart = 0;

	TQueue<FIntPoint> Queue;
	Queue.Enqueue(OriginCoord);

	while (!Queue.IsEmpty())
	{
		FIntPoint Current;
		Queue.Dequeue(Current);

		const int32 CurrentDist = RoomGrid[Current].DistanceFromStart;
		const TStaticArray<FIntPoint, 4> Neighbors = GetAdjacentCoordinates(Current);

		for (const FIntPoint& Neighbor : Neighbors)
		{
			if (FFCRoomData* NeighborData = RoomGrid.Find(Neighbor))
			{
				if (NeighborData->RoomType != EFCRoomType::Secret && NeighborData->DistanceFromStart == -1)
				{
					NeighborData->DistanceFromStart = CurrentDist + 1;
					Queue.Enqueue(Neighbor);
				}
			}
		}
	}
}
