#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Map/FCDungeonTypes.h"
#include "FCRoomBase.generated.h"

class UBoxComponent;
class USceneComponent;
class UPrimitiveComponent;
class UInstancedStaticMeshComponent;
class AFCDoorBase;
class AFCDestructibleWall;
class AFCWallBase;
class AFCMobSpawnerBase;
class AFCMobCharacter;
class AFCFloorHazardZone;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFCRoomStateChanged, AFCRoomBase*, Room, EFCRoomState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFCRoomDiscoveryChanged, AFCRoomBase*, Room, bool, bDiscovered);

UCLASS()
class FC_API AFCRoomBase : public AActor
{
	GENERATED_BODY()

public:
	AFCRoomBase();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Server-side initialization
	UFUNCTION(BlueprintCallable, Category = "FC|Room")
	void InitializeRoom(const FFCRoomData& InRoomData);

	// Server-side state transition
	UFUNCTION(BlueprintCallable, Category = "FC|Room")
	void SetRoomState(EFCRoomState NewState);

	// Exploration State Mutation (Server)
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Exploration")
	void SetDiscovered(bool bNewDiscovered);

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Exploration")
	void SetVisited(bool bNewVisited);

	// Door Control (Server)
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void LockAllDoors(bool bLock);

	// Spawner Registration & Management
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Combat")
	void RegisterChildSpawner(AFCMobSpawnerBase* Spawner);

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Combat")
	void FindAndRegisterChildSpawners();

	const TArray<TObjectPtr<AFCMobSpawnerBase>>& GetChildSpawners() const { return ChildSpawners; }

	// Sockets accessors
	UFUNCTION(BlueprintPure, Category = "FC|Room|Sockets")
	FTransform GetDoorSocketTransform(uint8 DirectionBit) const;

	UFUNCTION(BlueprintPure, Category = "FC|Room|Doors")
	float GetDoorOffset() const { return DoorOffset; }

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void SetDoorOffset(float NewDoorOffset);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Walls")
	float GetWallThickness() const { return WallThickness; }

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Walls")
	void SetWallThickness(float NewWallThickness);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Walls")
	float GetWallHeight() const { return WallHeight; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Walls")
	float GetDoorOpeningHeight() const { return DoorOpeningHeight; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Walls")
	float GetFloorThickness() const { return FloorThickness; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Doors")
	float GetTriggerBoundaryInset() const { return TriggerBoundaryInset; }

	UBoxComponent* GetRoomBoundsTrigger() const { return RoomBoundsTrigger; }
	UInstancedStaticMeshComponent* GetWallInstancedMeshComponent() const { return WallInstancedMesh; }
	UInstancedStaticMeshComponent* GetDoorLintelInstancedMeshComponent() const { return DoorLintelInstancedMesh; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Walls")
	bool IsUsingInstancedWalls() const { return bUseInstancedWalls; }

	/** Client-side presentation culling: toggles visibility of this room, its walls, child props, lights, VFX, and room mobs without altering server collision. */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SetRoomVisuallyActive(bool bVisible);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	bool IsRoomVisuallyActive() const { return bIsVisuallyActive; }

	/** Client-side presentation toggle hiding room ceiling/roof meshes during top-down camera mode. */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SetCeilingHiddenForTopDown(bool bHideCeiling);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	bool IsCeilingHiddenForTopDown() const { return bCeilingHiddenForTopDown; }

	/** Client-side presentation fade for a single cardinal perimeter wall (1.0 = opaque, 0.0 = completely transparent). */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SetWallDirectionOpacity(uint8 DirectionBit, float Opacity);

	/** Client-side presentation fade for all 4 cardinal perimeter walls simultaneously (1.0 = opaque, 0.0 = completely transparent). */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void SetAllWallDirectionOpacities(float NorthOpacity, float SouthOpacity, float EastOpacity, float WestOpacity);

	/** Restores all 4 perimeter walls, corner pillars, doors, and secret walls to fully opaque (1.0). */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Visibility")
	void ResetAllWallOpacities();

	UFUNCTION(BlueprintPure, Category = "FC|Room|Visibility")
	float GetWallDirectionOpacity(uint8 DirectionBit) const;

	/** Returns true if the given room wall/lintel ISM instance is currently faded transparent or hidden by camera occlusion/top-down mode. */
	bool IsWallComponentInstanceFaded(const UPrimitiveComponent* Component, int32 InstanceIndex, float OpacityThreshold = 0.5f) const;

	/** Registers a floor hazard zone owned by this room so it hibernates while no players occupy the room (Server authoritative). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "FC|Room|Optimization")
	void RegisterChildHazardZone(AFCFloorHazardZone* HazardZone);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Optimization")
	int32 GetOccupyingPlayerCount() const;

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void UpdateDoorSockets();

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void SetDirectionDoorClass(uint8 DirectionBit, TSubclassOf<AFCDoorBase> InDoorClass);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Doors")
	TSubclassOf<AFCDoorBase> GetDirectionDoorClass(uint8 DirectionBit) const;

	UFUNCTION(BlueprintPure, Category = "FC|Room|Doors")
	float GetDoorOffsetForDirection(uint8 DirectionBit) const;

	/** Register an externally spawned door actor (e.g. shared doorway) to this room's combat lock list */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void RegisterConnectedDoor(AFCDoorBase* Door);

	/** Register an externally spawned secret wall actor to this room for lifecycle tracking */
	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void RegisterSecretWall(AFCDestructibleWall* Wall);

	UFUNCTION(BlueprintPure, Category = "FC|Room|Doors")
	bool IsManagingDoorsExternally() const { return bManageDoorsExternally; }

	UFUNCTION(BlueprintCallable, Category = "FC|Room|Doors")
	void SetManageDoorsExternally(bool bEnable)
	{
		if (!HasAuthority())
		{
			return;
		}
		FlushNetDormancy();
		bManageDoorsExternally = bEnable;
	}

	UFUNCTION(BlueprintPure, Category = "FC|Room")
	const FFCRoomData& GetRoomData() const { return HasAuthority() ? ServerRoomData : RoomData; }

	UFUNCTION(BlueprintPure, Category = "FC|Room")
	EFCRoomState GetRoomState() const { return RoomState; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Exploration")
	bool IsDiscovered() const { return bIsDiscovered; }

	UFUNCTION(BlueprintPure, Category = "FC|Room|Exploration")
	bool IsVisited() const { return bIsVisited; }

	UFUNCTION(BlueprintPure, Category = "FC|Room")
	FTransform GetPlayerSpawnTransform() const;

	UFUNCTION(BlueprintPure, Category = "FC|Room")
	USceneComponent* GetPlayerSpawnPoint() const { return PlayerSpawnPoint; }

	const TArray<TObjectPtr<AFCDoorBase>>& GetConnectedDoors() const { return ConnectedDoors; }
	const TArray<TObjectPtr<AFCDestructibleWall>>& GetSecretWalls() const { return SecretWalls; }
	const TArray<TObjectPtr<AFCWallBase>>& GetSpawnedWalls() const { return SpawnedWalls; }

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Room|Events")
	FOnFCRoomStateChanged OnRoomStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "FC|Room|Events")
	FOnFCRoomDiscoveryChanged OnRoomDiscoveryChanged;

	UFUNCTION(BlueprintCallable, Category = "FC|Room")
	void CleanupSpawnedActors();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Destroyed() override;

	// Visual/Modular mesh setup in Blueprint or derived C++
	UFUNCTION(BlueprintNativeEvent, Category = "FC|Room")
	void OnSetupDoorsAndWalls(uint8 DoorMask);

	UFUNCTION()
	virtual void OnRoomBoundsBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	virtual void OnRoomBoundsEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	// Combat & Wave handling
	UFUNCTION(BlueprintNativeEvent, Category = "FC|Room|Combat")
	void HandleCombatTriggered();
	virtual void HandleCombatTriggered_Implementation();

	UFUNCTION(BlueprintNativeEvent, Category = "FC|Room|Combat")
	void SpawnMonsterWave();
	virtual void SpawnMonsterWave_Implementation();

	virtual void StartRoomSpawners();
	virtual void CheckWaveCleared();

	UFUNCTION()
	virtual void OnMonsterDestroyed(AActor* DestroyedActor);

	UFUNCTION()
	virtual void OnMonsterDeath(AActor* DeadActor, AActor* Killer);

	UFUNCTION()
	virtual void OnChildSpawnerAllMobsDefeated(AFCMobSpawnerBase* Spawner);

	UFUNCTION()
	virtual void OnChildSpawnerMobSpawned(AFCMobCharacter* Mob);

	UFUNCTION()
	virtual void OnRep_RoomData();

	UFUNCTION()
	virtual void OnRep_RoomState(EFCRoomState OldState);

	UFUNCTION()
	virtual void OnRep_IsDiscovered();

	UFUNCTION()
	virtual void OnRep_IsVisited();

	UFUNCTION()
	virtual void OnRep_DoorOffset();

protected:
	// Scene components
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> NorthDoorSocket;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> SouthDoorSocket;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> EastDoorSocket;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> WestDoorSocket;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<USceneComponent> PlayerSpawnPoint;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UBoxComponent> RoomBoundsTrigger;

	/** Consolidated instanced static mesh rendering all static perimeter walls, pillars, and flanking segments in 1 draw call with 0 replicated wall actors. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UInstancedStaticMeshComponent> WallInstancedMesh;

	/** Separate instanced static mesh for doorway lintel headers above openings so top-down mode can hide them without altering collision. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FC|Components")
	TObjectPtr<UInstancedStaticMeshComponent> DoorLintelInstancedMesh;

	// Modular Assets Classes
	UPROPERTY(EditDefaultsOnly, Category = "FC|Room|Classes")
	TSubclassOf<AFCDoorBase> DefaultDoorClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Room|Classes")
	TSubclassOf<AFCDestructibleWall> DefaultSecretWallClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Room|Classes")
	TSubclassOf<AFCWallBase> DefaultWallClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Room|Combat")
	TArray<TSubclassOf<APawn>> MonsterClasses;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Room|Combat")
	int32 MonsterWaveCount = 3;

	// Spawners attached to or managed by this room
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Room|Combat")
	TArray<TObjectPtr<AFCMobSpawnerBase>> ChildSpawners;

	// Replicated State (RoomData stays masked until bIsDiscovered == true to prevent client memory leaks)
	UPROPERTY(ReplicatedUsing = OnRep_RoomData, BlueprintReadOnly, Category = "FC|Room")
	FFCRoomData RoomData;

	/** Authoritative server room topology/type/secret mask (never replicated prior to discovery) */
	UPROPERTY(Transient)
	FFCRoomData ServerRoomData;

	UPROPERTY(ReplicatedUsing = OnRep_RoomState, BlueprintReadOnly, Category = "FC|Room")
	EFCRoomState RoomState = EFCRoomState::Unvisited;

	UPROPERTY(ReplicatedUsing = OnRep_IsDiscovered, BlueprintReadOnly, Category = "FC|Room|Exploration")
	bool bIsDiscovered = false;

	UPROPERTY(ReplicatedUsing = OnRep_IsVisited, BlueprintReadOnly, Category = "FC|Room|Exploration")
	bool bIsVisited = false;

	/** Distance from room center to door/wall sockets (half-width of room). Defaults to 1200 cm (half of 2400x2400 cm Isaac-proportioned TPS room). */
	UPROPERTY(ReplicatedUsing = OnRep_DoorOffset, EditAnywhere, BlueprintReadWrite, BlueprintSetter = SetDoorOffset, Category = "FC|Room|Doors", meta = (ClampMin = "100.0"))
	float DoorOffset = 1200.0f;

	/** If true, automatically synchronizes DoorOffset to RoomBoundsTrigger's extent */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Room|Doors")
	bool bSyncDoorOffsetToTrigger = true;

	/** If true, doorway actors are managed and spawned externally (e.g. by AFCDungeonManager for canonical shared edges) */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, BlueprintSetter = SetManageDoorsExternally, Category = "FC|Room|Doors")
	bool bManageDoorsExternally = false;

	/** Outer wall thickness in cm extending outward from DoorOffset (half of the inter-room gap so adjacent rooms never overlap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Room|Walls", BlueprintSetter = SetWallThickness, meta = (ClampMin = "10.0"))
	float WallThickness = 100.0f;

	/** Total wall height from Z=0 in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Room|Walls", meta = (ClampMin = "100.0"))
	float WallHeight = 900.0f;

	/** Clear doorway opening height above FloorThickness in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Room|Walls", meta = (ClampMin = "100.0"))
	float DoorOpeningHeight = 360.0f;

	/** Height of the room floor top surface in cm (Z in [0, FloorThickness]). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Room|Walls", meta = (ClampMin = "0.0"))
	float FloorThickness = 100.0f;

	/** Distance in cm that RoomBoundsTrigger is inset from DoorOffset at runtime so players step fully inside before combat locks doors. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "FC|Room|Doors", meta = (ClampMin = "0.0"))
	float TriggerBoundaryInset = 140.0f;

	/** If true, renders perimeter walls via WallInstancedMesh (1 draw call, 0 wall actors) instead of spawning separate AFCWallBase actors. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Room|Walls")
	bool bUseInstancedWalls = true;

	/** Replicated doorway opening widths [X=North, Y=South, Z=East, W=West] in cm (InitialOnly) for deterministic client/server ISM wall generation. */
	UPROPERTY(Replicated)
	FVector4f DirectionOpeningWidths = FVector4f(300.0f, 300.0f, 300.0f, 300.0f);

	/** Server-authoritative assigned door classes [0: North, 1: South, 2: East, 3: West]. Transient, not replicated. */
	UPROPERTY(Transient)
	TArray<TSubclassOf<AFCDoorBase>> DirectionDoorClasses;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "FC|Room|Doors")
	TArray<TObjectPtr<AFCDoorBase>> ConnectedDoors;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "FC|Room|Doors")
	TArray<TObjectPtr<AFCDestructibleWall>> SecretWalls;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "FC|Room|Doors")
	TArray<TObjectPtr<AFCWallBase>> SpawnedWalls;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AFCWallBase>> SpawnedLintelWalls;

private:
	void ApplyTriggerBoundaryInset();
	void RebuildInstancedWalls(uint8 DoorMask, uint8 SecretDoorMask);
	void ApplyWallOpacitiesToVisuals(bool bForceUpdate = false);
	int32 ResolveDirectionIndexFromLocation(const FVector& WorldLocation) const;
	void UpdateRoomPropSimulation();
	float GetOpeningWidthForDirection(uint8 DirectionBit) const;

	TArray<TWeakObjectPtr<APawn>> ActiveMonsters;
	TArray<TWeakObjectPtr<AFCMobSpawnerBase>> ActiveSpawnersRemaining;
	TArray<TWeakObjectPtr<AFCFloorHazardZone>> ChildHazardZones;
	TSet<TWeakObjectPtr<APawn>> OccupyingPlayers;
	bool bTriggerInsetApplied = false;
	bool bIsVisuallyActive = true;
	bool bCeilingHiddenForTopDown = false;

	/** Client-side per-direction wall opacity cache [0:North, 1:South, 2:East, 3:West] (1.0 = opaque, 0.0 = transparent). */
	float DirectionWallOpacities[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

	/** Cached WallInstancedMesh instance indices grouped by direction [0:North, 1:South, 2:East, 3:West]. */
	TArray<int32> DirectionWallInstanceIndices[4];

	/** Cached DoorLintelInstancedMesh instance indices grouped by direction [0:North, 1:South, 2:East, 3:West]. */
	TArray<int32> DirectionLintelInstanceIndices[4];

	/** Cached WallInstancedMesh corner pillar indices [0:NE, 1:NW, 2:SE, 3:SW]. */
	int32 CornerPillarInstanceIndices[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };

	/** Cached legacy AFCWallBase actors grouped by direction [0:North, 1:South, 2:East, 3:West] and corners [0:NE, 1:NW, 2:SE, 3:SW]. */
	TArray<TWeakObjectPtr<AFCWallBase>> DirectionSpawnedWalls[4];
	TWeakObjectPtr<AFCWallBase> CornerSpawnedWalls[4];
};
