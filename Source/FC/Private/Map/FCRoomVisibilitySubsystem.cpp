#include "Map/FCRoomVisibilitySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCDoorBase.h"
#include "Map/FCRoomBase.h"

bool UFCRoomVisibilitySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(Outer);
	if (!World)
	{
		return false;
	}

	// Tier 4 Presentation: never run client visibility culling on dedicated servers
	return World->GetNetMode() != NM_DedicatedServer;
}

void UFCRoomVisibilitySubsystem::Deinitialize()
{
	RegisteredRooms.Empty();
	RegisteredDoors.Empty();
	RegisteredSecretWalls.Empty();
	ActiveOverlappingDoors.Empty();
	LocallyVisitedRooms.Empty();
	DestroyedSecretRevealedRooms.Empty();
	ActiveVisibleRooms.Empty();
	CurrentRoom.Reset();

	Super::Deinitialize();
}

bool UFCRoomVisibilitySubsystem::IsPresentationActive() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_DedicatedServer;
}

APawn* UFCRoomVisibilitySubsystem::FindLocalPlayerPawn(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APlayerController* PC = It->Get())
		{
			if (PC->IsLocalController())
			{
				if (APawn* LocalPawn = PC->GetPawn())
				{
					return LocalPawn;
				}
			}
		}
	}

	return nullptr;
}

bool UFCRoomVisibilitySubsystem::IsLocalPlayerPawn(const APawn* CandidatePawn)
{
	if (!IsValid(CandidatePawn))
	{
		return false;
	}

	return CandidatePawn->IsLocallyControlled() && CandidatePawn->IsPlayerControlled();
}

void UFCRoomVisibilitySubsystem::RegisterRoom(AFCRoomBase* Room)
{
	if (!IsPresentationActive() || !IsValid(Room))
	{
		return;
	}

	RegisteredRooms.Add(Room);

	// If no current room is assigned yet, try to match local pawn location or default to Start room
	if (!CurrentRoom.IsValid())
	{
		if (APawn* LocalPawn = FindLocalPlayerPawn(GetWorld()))
		{
			if (AFCRoomBase* ContainingRoom = FindRoomContainingLocation(LocalPawn->GetActorLocation()))
			{
				CurrentRoom = ContainingRoom;
				LocallyVisitedRooms.Add(ContainingRoom);
			}
		}
		else if (Room->GetRoomData().RoomType == EFCRoomType::Start)
		{
			CurrentRoom = Room;
			LocallyVisitedRooms.Add(Room);
		}
	}

	RebuildVisibilityState();
}

void UFCRoomVisibilitySubsystem::UnregisterRoom(AFCRoomBase* Room)
{
	if (!Room)
	{
		return;
	}

	RegisteredRooms.Remove(Room);
	LocallyVisitedRooms.Remove(Room);
	DestroyedSecretRevealedRooms.Remove(Room);
	ActiveVisibleRooms.Remove(Room);

	if (CurrentRoom.Get() == Room)
	{
		CurrentRoom.Reset();
	}
}

void UFCRoomVisibilitySubsystem::RegisterDoor(AFCDoorBase* Door)
{
	if (!IsPresentationActive() || !IsValid(Door))
	{
		return;
	}

	RegisteredDoors.Add(Door);
	UpdateDoorAndSecretWallVisibility();
}

void UFCRoomVisibilitySubsystem::UnregisterDoor(AFCDoorBase* Door)
{
	if (!Door)
	{
		return;
	}

	RegisteredDoors.Remove(Door);
	ActiveOverlappingDoors.Remove(Door);
}

void UFCRoomVisibilitySubsystem::RegisterSecretWall(AFCDestructibleWall* SecretWall)
{
	if (!IsPresentationActive() || !IsValid(SecretWall))
	{
		return;
	}

	RegisteredSecretWalls.Add(SecretWall);
	UpdateDoorAndSecretWallVisibility();
}

void UFCRoomVisibilitySubsystem::UnregisterSecretWall(AFCDestructibleWall* SecretWall)
{
	if (!SecretWall)
	{
		return;
	}

	RegisteredSecretWalls.Remove(SecretWall);
}

void UFCRoomVisibilitySubsystem::NotifyLocalPawnEnteredRoom(AFCRoomBase* Room, APawn* LocalPawn)
{
	if (!IsPresentationActive() || !IsValid(Room) || !IsLocalPlayerPawn(LocalPawn))
	{
		return;
	}

	RegisteredRooms.Add(Room);
	CurrentRoom = Room;
	LocallyVisitedRooms.Add(Room);
	RebuildVisibilityState();
}

void UFCRoomVisibilitySubsystem::NotifyLocalPawnEnteredDoor(AFCDoorBase* Door, APawn* LocalPawn)
{
	if (!IsPresentationActive() || !IsValid(Door) || !IsLocalPlayerPawn(LocalPawn))
	{
		return;
	}

	RegisteredDoors.Add(Door);
	ActiveOverlappingDoors.Add(Door);
	RebuildVisibilityState();
}

void UFCRoomVisibilitySubsystem::NotifyLocalPawnExitedDoor(AFCDoorBase* Door, APawn* LocalPawn)
{
	if (!IsPresentationActive() || !IsValid(Door) || !IsLocalPlayerPawn(LocalPawn))
	{
		return;
	}

	ActiveOverlappingDoors.Remove(Door);

	// Re-evaluate which room the pawn settled in (handles both full crossings and backing out)
	if (AFCRoomBase* SettledRoom = FindRoomContainingLocation(LocalPawn->GetActorLocation()))
	{
		CurrentRoom = SettledRoom;
		LocallyVisitedRooms.Add(SettledRoom);
	}

	RebuildVisibilityState();
}

void UFCRoomVisibilitySubsystem::NotifySecretWallDestroyed(AFCDestructibleWall* SecretWall)
{
	if (!IsPresentationActive() || !IsValid(SecretWall))
	{
		return;
	}

	const FIntPoint SecretCoord = SecretWall->GetLinkedSecretRoomCoord();
	for (const TWeakObjectPtr<AFCRoomBase>& RoomPtr : RegisteredRooms)
	{
		if (AFCRoomBase* Room = RoomPtr.Get())
		{
			if (Room->GetRoomData().Coordinates == SecretCoord)
			{
				DestroyedSecretRevealedRooms.Add(Room);
				LocallyVisitedRooms.Add(Room);
				break;
			}
		}
	}

	RebuildVisibilityState();
}

void UFCRoomVisibilitySubsystem::SyncVisibilityToPawnLocation(APawn* LocalPawn)
{
	if (!IsPresentationActive() || !IsValid(LocalPawn))
	{
		return;
	}

	if (AFCRoomBase* ContainingRoom = FindRoomContainingLocation(LocalPawn->GetActorLocation()))
	{
		CurrentRoom = ContainingRoom;
		LocallyVisitedRooms.Add(ContainingRoom);
		ActiveOverlappingDoors.Empty();
		RebuildVisibilityState();
	}
}

void UFCRoomVisibilitySubsystem::RefreshVisibilityForLocalPlayer()
{
	if (!IsPresentationActive())
	{
		return;
	}

	if (APawn* LocalPawn = FindLocalPlayerPawn(GetWorld()))
	{
		SyncVisibilityToPawnLocation(LocalPawn);
	}
	else
	{
		RebuildVisibilityState();
	}
}

void UFCRoomVisibilitySubsystem::SetVisibilityMode(EFCRoomVisibilityMode NewMode)
{
	if (VisibilityMode == NewMode)
	{
		return;
	}

	VisibilityMode = NewMode;
	RebuildVisibilityState();
}

bool UFCRoomVisibilitySubsystem::IsRoomCurrentlyVisible(const AFCRoomBase* Room) const
{
	if (!IsValid(Room))
	{
		return false;
	}

	return ActiveVisibleRooms.Contains(const_cast<AFCRoomBase*>(Room));
}

void UFCRoomVisibilitySubsystem::GetDoorsConnectedToRoom(const AFCRoomBase* Room, TArray<AFCDoorBase*>& OutDoors) const
{
	if (!Room)
	{
		return;
	}

	for (const TWeakObjectPtr<AFCDoorBase>& DoorPtr : RegisteredDoors)
	{
		AFCDoorBase* Door = DoorPtr.Get();
		if (!IsValid(Door))
		{
			continue;
		}

		if (Door->GetConnectedRoomA() == Room || Door->GetConnectedRoomB() == Room)
		{
			OutDoors.AddUnique(Door);
		}
	}
}

AFCRoomBase* UFCRoomVisibilitySubsystem::FindRoomContainingLocation(const FVector& WorldLocation) const
{
	AFCRoomBase* BestRoom = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();

	for (const TWeakObjectPtr<AFCRoomBase>& RoomPtr : RegisteredRooms)
	{
		AFCRoomBase* Room = RoomPtr.Get();
		if (!IsValid(Room))
		{
			continue;
		}

		const FVector RoomCenter = Room->GetActorLocation();
		const double HalfExtent = static_cast<double>(Room->GetDoorOffset() + Room->GetWallThickness());
		const double DeltaX = FMath::Abs(WorldLocation.X - RoomCenter.X);
		const double DeltaY = FMath::Abs(WorldLocation.Y - RoomCenter.Y);

		if (DeltaX <= HalfExtent && DeltaY <= HalfExtent)
		{
			const double DistSq = FVector::DistSquared2D(WorldLocation, RoomCenter);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestRoom = Room;
			}
		}
	}

	return BestRoom;
}

void UFCRoomVisibilitySubsystem::PruneInvalidEntries()
{
	for (auto It = RegisteredRooms.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = RegisteredDoors.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = RegisteredSecretWalls.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = ActiveOverlappingDoors.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = LocallyVisitedRooms.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = DestroyedSecretRevealedRooms.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UFCRoomVisibilitySubsystem::RebuildVisibilityState()
{
	if (!IsPresentationActive())
	{
		return;
	}

	PruneInvalidEntries();
	ActiveVisibleRooms.Empty();

	// 1. Current room is always visible
	if (AFCRoomBase* Current = CurrentRoom.Get())
	{
		ActiveVisibleRooms.Add(Current);
	}

	// 2. VisitedRooms mode keeps all previously visited rooms visible
	if (VisibilityMode == EFCRoomVisibilityMode::VisitedRooms)
	{
		for (const TWeakObjectPtr<AFCRoomBase>& VisitedPtr : LocallyVisitedRooms)
		{
			if (VisitedPtr.IsValid())
			{
				ActiveVisibleRooms.Add(VisitedPtr);
			}
		}
	}

	// 3. Doorway transition: reveal both rooms connected to any door the local pawn currently overlaps
	for (const TWeakObjectPtr<AFCDoorBase>& DoorPtr : ActiveOverlappingDoors)
	{
		if (AFCDoorBase* Door = DoorPtr.Get())
		{
			if (AFCRoomBase* RoomA = Door->GetConnectedRoomA())
			{
				ActiveVisibleRooms.Add(RoomA);
			}
			if (AFCRoomBase* RoomB = Door->GetConnectedRoomB())
			{
				ActiveVisibleRooms.Add(RoomB);
			}
		}
	}

	// 4. Destroyed secret wall: reveal linked secret room if currently adjacent to a visible room
	for (const TWeakObjectPtr<AFCDestructibleWall>& WallPtr : RegisteredSecretWalls)
	{
		if (AFCDestructibleWall* SecretWall = WallPtr.Get())
		{
			if (SecretWall->IsWallDestroyed())
			{
				if (AFCRoomBase* OwnerRoom = Cast<AFCRoomBase>(SecretWall->GetOwner()))
				{
					if (ActiveVisibleRooms.Contains(OwnerRoom))
					{
						const FIntPoint SecretCoord = SecretWall->GetLinkedSecretRoomCoord();
						for (const TWeakObjectPtr<AFCRoomBase>& RoomPtr : RegisteredRooms)
						{
							if (AFCRoomBase* Room = RoomPtr.Get())
							{
								if (Room->GetRoomData().Coordinates == SecretCoord)
								{
									ActiveVisibleRooms.Add(Room);
									break;
								}
							}
						}
					}
				}
			}
		}
	}

	// 5. Apply visibility to all registered rooms
	for (const TWeakObjectPtr<AFCRoomBase>& RoomPtr : RegisteredRooms)
	{
		if (AFCRoomBase* Room = RoomPtr.Get())
		{
			const bool bShouldBeVisible = ActiveVisibleRooms.Contains(Room);
			Room->SetRoomVisuallyActive(bShouldBeVisible);
		}
	}

	// 6. Update doors (visibility + doorway occlusion curtain) and secret walls
	UpdateDoorAndSecretWallVisibility();
}

void UFCRoomVisibilitySubsystem::UpdateDoorAndSecretWallVisibility()
{
	for (const TWeakObjectPtr<AFCDoorBase>& DoorPtr : RegisteredDoors)
	{
		AFCDoorBase* Door = DoorPtr.Get();
		if (!IsValid(Door))
		{
			continue;
		}

		AFCRoomBase* RoomA = Door->GetConnectedRoomA();
		AFCRoomBase* RoomB = Door->GetConnectedRoomB();

		// Standalone doors without explicit room links remain visible
		if (!RoomA && !RoomB)
		{
			Door->SetActorHiddenInGame(false);
			Door->SetOcclusionCurtainActive(false);
			continue;
		}

		const bool bRoomAVisible = RoomA && ActiveVisibleRooms.Contains(RoomA);
		const bool bRoomBVisible = RoomB && ActiveVisibleRooms.Contains(RoomB);
		const bool bAnySideVisible = bRoomAVisible || bRoomBVisible;
		const bool bBothSidesVisible = bRoomAVisible && bRoomBVisible;

		Door->SetActorHiddenInGame(!bAnySideVisible);

		// Show doorway occlusion curtain when one side is visible and the other is hidden,
		// preventing players from seeing the sky/void through an open doorway.
		const bool bShouldShowCurtain = bAnySideVisible && !bBothSidesVisible;
		Door->SetOcclusionCurtainActive(bShouldShowCurtain);
	}

	for (const TWeakObjectPtr<AFCDestructibleWall>& WallPtr : RegisteredSecretWalls)
	{
		AFCDestructibleWall* SecretWall = WallPtr.Get();
		if (!IsValid(SecretWall))
		{
			continue;
		}

		AFCRoomBase* OwnerRoom = Cast<AFCRoomBase>(SecretWall->GetOwner());
		if (!OwnerRoom)
		{
			continue;
		}

		const bool bOwnerVisible = ActiveVisibleRooms.Contains(OwnerRoom);
		SecretWall->SetActorHiddenInGame(!bOwnerVisible);
	}
}
