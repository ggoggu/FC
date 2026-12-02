#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Map/FCDungeonTypes.h"
#include "FCRoomVisibilitySubsystem.generated.h"

class AFCRoomBase;
class AFCDoorBase;
class AFCDestructibleWall;
class APawn;

/**
 * UFCRoomVisibilitySubsystem
 *
 * Client-side Presentation (Tier 4) subsystem controlling per-local-player room visibility.
 * Ensures other rooms remain hidden until the local player crosses into them via doorways
 * or destroyed secret walls, without ever mutating authoritative server collision or
 * interfering with other players in multiplayer sessions.
 */
UCLASS()
class FC_API UFCRoomVisibilitySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	/** Registers a room actor for client-local visibility culling. */
	void RegisterRoom(AFCRoomBase* Room);
	void UnregisterRoom(AFCRoomBase* Room);

	/** Registers a shared door actor for doorway transition & occlusion curtain updates. */
	void RegisterDoor(AFCDoorBase* Door);
	void UnregisterDoor(AFCDoorBase* Door);

	/** Registers a destructible secret wall so its visibility and destruction reveal are synchronized. */
	void RegisterSecretWall(AFCDestructibleWall* SecretWall);
	void UnregisterSecretWall(AFCDestructibleWall* SecretWall);

	/** Called when the local player's pawn enters a room bounds trigger. */
	void NotifyLocalPawnEnteredRoom(AFCRoomBase* Room, APawn* LocalPawn);

	/** Called when the local player's pawn enters a doorway passage trigger. */
	void NotifyLocalPawnEnteredDoor(AFCDoorBase* Door, APawn* LocalPawn);

	/** Called when the local player's pawn exits a doorway passage trigger. */
	void NotifyLocalPawnExitedDoor(AFCDoorBase* Door, APawn* LocalPawn);

	/** Called when a destructible secret wall is destroyed so the linked secret room can be revealed. */
	void NotifySecretWallDestroyed(AFCDestructibleWall* SecretWall);

	/** Synchronizes room visibility immediately based on the given pawn's world location (e.g. spawn/teleport/late-join). */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SyncVisibilityToPawnLocation(APawn* LocalPawn);

	/** Synchronizes room visibility using the first local player controller's current pawn. */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void RefreshVisibilityForLocalPlayer();

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SetVisibilityMode(EFCRoomVisibilityMode NewMode);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	EFCRoomVisibilityMode GetVisibilityMode() const { return VisibilityMode; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	AFCRoomBase* GetCurrentVisibleRoom() const { return CurrentRoom.Get(); }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	bool IsRoomCurrentlyVisible(const AFCRoomBase* Room) const;

	/** Finds the room whose outer bounds contain WorldLocation, or nullptr if none matches. */
	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	AFCRoomBase* FindRoomContainingLocation(const FVector& WorldLocation) const;

	/** Populates OutDoors with all registered doors connected to Room (works on both listen server and remote clients). */
	void GetDoorsConnectedToRoom(const AFCRoomBase* Room, TArray<AFCDoorBase*>& OutDoors) const;

	/** Returns true when this world runs a presentation client (Standalone, ListenServer, or Client — never DedicatedServer). */
	bool IsPresentationActive() const;

	/** Static helper returning the first locally controlled pawn in World without using GetPlayerController(World, 0). */
	static APawn* FindLocalPlayerPawn(const UWorld* World);

	/** Static helper returning true if CandidatePawn is locally controlled on this client. */
	static bool IsLocalPlayerPawn(const APawn* CandidatePawn);

private:
	void RebuildVisibilityState();
	void UpdateDoorAndSecretWallVisibility();
	void PruneInvalidEntries();

	UPROPERTY(Transient)
	EFCRoomVisibilityMode VisibilityMode = EFCRoomVisibilityMode::CurrentRoomOnly;

	TSet<TWeakObjectPtr<AFCRoomBase>> RegisteredRooms;
	TSet<TWeakObjectPtr<AFCDoorBase>> RegisteredDoors;
	TSet<TWeakObjectPtr<AFCDestructibleWall>> RegisteredSecretWalls;

	/** Room currently occupied by the local player. */
	TWeakObjectPtr<AFCRoomBase> CurrentRoom;

	/** Rooms temporarily kept visible while the local player stands inside a connecting doorway. */
	TSet<TWeakObjectPtr<AFCDoorBase>> ActiveOverlappingDoors;

	/** Rooms revealed permanently for this local client when VisibilityMode == VisitedRooms. */
	TSet<TWeakObjectPtr<AFCRoomBase>> LocallyVisitedRooms;

	/** Secret rooms whose barrier wall was destroyed while adjacent to the current room. */
	TSet<TWeakObjectPtr<AFCRoomBase>> DestroyedSecretRevealedRooms;

	/** Cached set of rooms currently visible on this client. */
	TSet<TWeakObjectPtr<AFCRoomBase>> ActiveVisibleRooms;
};
