#pragma once

#include "CoreMinimal.h"
#include "Containers/StaticArray.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Map/FCDungeonTypes.h"
#include "FCDungeonManager.generated.h"

class AFCRoomBase;
class AFCDestructibleWall;
class APlayerStart;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnFCDungeonGenerated);

UCLASS()
class FC_API AFCDungeonManager : public AActor
{
	GENERATED_BODY()

public:
	AFCDungeonManager();

	// Server-side generation of both logic grid and 3D world actors
	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void GenerateDungeon();

	// Clear previously spawned rooms
	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void ClearDungeon();

	const TArray<TObjectPtr<AFCRoomBase>>& GetSpawnedRooms() const { return SpawnedRooms; }

	const TArray<TObjectPtr<AFCDoorBase>>& GetSpawnedSharedDoors() const { return SpawnedSharedDoors; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	AFCRoomBase* GetRoomAt(const FIntPoint& Coord) const;

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void RevealAdjacentRooms(const FIntPoint& CenterCoord);

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetLayoutPattern(EFCDungeonLayoutPattern NewPattern) { LayoutPattern = NewPattern; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	EFCDungeonLayoutPattern GetLayoutPattern() const { return LayoutPattern; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetStartLocationMode(EFCDungeonStartLocation NewMode) { StartLocationMode = NewMode; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	EFCDungeonStartLocation GetStartLocationMode() const { return StartLocationMode; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	FIntPoint GetStartRoomCoordinate() const { return StartRoomCoord; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	AFCRoomBase* GetStartRoom() const { return GetRoomAt(StartRoomCoord); }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	APlayerStart* GetStartRoomPlayerStart() const { return StartRoomPlayerStart.Get(); }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	float GetCellSize() const { return CellSize; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetCellSize(float NewCellSize) { CellSize = FMath::Max(500.0f, NewCellSize); }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	bool IsAutoSyncDoorOffsetToCellSize() const { return bAutoSyncDoorOffsetToCellSize; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetAutoSyncDoorOffsetToCellSize(bool bEnable) { bAutoSyncDoorOffsetToCellSize = bEnable; }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	bool IsAvoidAdjacentDuplicateNormalRooms() const { return bAvoidAdjacentDuplicateNormalRooms; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetAvoidAdjacentDuplicateNormalRooms(bool bEnable) { bAvoidAdjacentDuplicateNormalRooms = bEnable; }

	/** Returns a randomly chosen room class from DefaultRooms based on weights */
	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	TSubclassOf<AFCRoomBase> GetRandomDefaultRoomClass() const;

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	const TArray<FFCDungeonRoomWeight>& GetDefaultRooms() const { return DefaultRooms; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetDefaultRooms(const TArray<FFCDungeonRoomWeight>& InDefaultRooms) { DefaultRooms = InDefaultRooms; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void AddDefaultRoom(TSubclassOf<AFCRoomBase> RoomClass, float Weight = 1.0f)
	{
		DefaultRooms.Add(FFCDungeonRoomWeight(RoomClass, Weight));
	}

	/** Returns a randomly chosen door class from DefaultDoorPool based on weights (fallbacks safely to AFCDoorBase) */
	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	TSubclassOf<AFCDoorBase> GetRandomDoorFromPool() const;

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	const TArray<FFCDungeonDoorWeight>& GetDefaultDoorPool() const { return DefaultDoorPool; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon|Doors")
	void SetDefaultDoorPool(const TArray<FFCDungeonDoorWeight>& InPool) { DefaultDoorPool = InPool; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon|Doors")
	void AddDefaultDoor(TSubclassOf<AFCDoorBase> DoorClass, float Weight = 1.0f)
	{
		DefaultDoorPool.Add(FFCDungeonDoorWeight(DoorClass, Weight));
	}

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	float GetDoorWidth() const { return DoorWidth; }

	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon|Doors")
	void SetDoorWidth(float NewDoorWidth) { DoorWidth = FMath::Max(0.0f, NewDoorWidth); }

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	float GetDoorWidthForEdge(const FIntPoint& RoomA, const FIntPoint& RoomB) const;

	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	TSubclassOf<AFCDoorBase> ResolveDoorClassBetween(const FIntPoint& RoomA, const FIntPoint& RoomB) const;

	/** Resolves room actor class for an open-ended Dungeon.Room.* GameplayTag */
	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	TSubclassOf<AFCRoomBase> GetRoomClassForTag(FGameplayTag RoomTag) const;

	/** Resolves special door actor class for an open-ended Dungeon.Room.* GameplayTag */
	UFUNCTION(BlueprintPure, Category = "FC|Dungeon|Doors")
	TSubclassOf<AFCDoorBase> GetDoorClassForTag(FGameplayTag RoomTag) const;

	/** Maps EFCRoomType to its canonical Dungeon.Room.* GameplayTag */
	UFUNCTION(BlueprintPure, Category = "FC|Dungeon")
	static FGameplayTag GetRoomTypeTag(EFCRoomType Type);

	/** Teleport all existing player pawns into the Start Room */
	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void TeleportPlayersToStartRoom();

	/** Ensure APlayerStart exists and is aligned with the Start Room */
	UFUNCTION(BlueprintCallable, Category = "FC|Dungeon")
	void SetupStartRoomPlayerStart();

public:
	UPROPERTY(BlueprintAssignable, Category = "FC|Dungeon|Events")
	FOnFCDungeonGenerated OnDungeonGenerated;

protected:
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;

	UFUNCTION()
	virtual void HandleRoomStateChanged(AFCRoomBase* Room, EFCRoomState NewState);

	UFUNCTION()
	virtual void HandleSecretWallDestroyed(AFCDestructibleWall* Wall);

	// Grid configuration
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Dungeon|Config")
	EFCDungeonLayoutPattern LayoutPattern = EFCDungeonLayoutPattern::Asymmetric;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Dungeon|Config")
	EFCDungeonStartLocation StartLocationMode = EFCDungeonStartLocation::Center;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Dungeon|Config")
	bool bPreventClustering = true;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Config")
	int32 TargetRoomCount = 15;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Config")
	int32 MaxSecretRooms = 1;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Config", meta = (ClampMin = "500.0"))
	float CellSize = 2600.0f;

	/** Longitudinal passage gap allocated between adjacent room boundaries in cm (sockets are separated by this gap; each room's outer wall thickness is half of this gap). Defaults to 200 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "FC|Dungeon|Config", meta = (ClampMin = "0.0"))
	float DoorWidth = 200.0f;

	/** If true, automatically synchronizes spawned rooms' DoorOffset to (CellSize - DoorWidth) * 0.5f for seamless room-to-room door alignment. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|Config")
	bool bAutoSyncDoorOffsetToCellSize = true;

	/** If true, normal rooms prefer unused variants and avoid repeating the same class as orthogonal neighboring rooms. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|Config")
	bool bAvoidAdjacentDuplicateNormalRooms = true;

	// Modular Room Classes
	/** Open-ended tag-to-room class map (Dungeon.Room.*) for parallel room archetype additions without C++ switches */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|Classes")
	TMap<FGameplayTag, TSubclassOf<AFCRoomBase>> RoomTagClassMap;

	/** Weighted list of room classes for default/normal rooms. One is randomly selected per room spawn based on weight. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|Classes", meta = (DisplayName = "Default Rooms"))
	TArray<FFCDungeonRoomWeight> DefaultRooms;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCRoomBase> StartRoomClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCRoomBase> BossRoomClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCRoomBase> ShopRoomClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCRoomBase> TreasureRoomClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCRoomBase> SecretRoomClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|Classes")
	TSubclassOf<AFCDestructibleWall> SecretWallClass;

	// Modular Door Classes & Pools
	/** Open-ended tag-to-special-door map (Dungeon.Room.*) for custom room doorway overrides */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|SpecialDoors")
	TMap<FGameplayTag, TSubclassOf<AFCDoorBase>> DoorTagClassMap;
	/** Weighted list of door classes for default/normal room connections. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "FC|Dungeon|Doors", meta = (DisplayName = "Default Doors"))
	TArray<FFCDungeonDoorWeight> DefaultDoorPool;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|SpecialDoors")
	TSubclassOf<AFCDoorBase> BossDoorClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|SpecialDoors")
	TSubclassOf<AFCDoorBase> ShopDoorClass;

	UPROPERTY(EditDefaultsOnly, Category = "FC|Dungeon|SpecialDoors")
	TSubclassOf<AFCDoorBase> TreasureDoorClass;

	// Local cached list of spawned room actors (Actors replicate themselves individually)
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "FC|Dungeon")
	TArray<TObjectPtr<AFCRoomBase>> SpawnedRooms;

	// Local cached list of spawned shared door actors
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "FC|Dungeon|Doors")
	TArray<TObjectPtr<AFCDoorBase>> SpawnedSharedDoors;

private:
	// In-memory 2D grid of rooms (Server Authority)
	TMap<FIntPoint, FFCRoomData> RoomGrid;

	// Canonical mapping from edge connecting RoomA and RoomB to assigned DoorClass
	TMap<FFCDungeonEdgeKey, TSubclassOf<AFCDoorBase>> EdgeDoorMap;

	// Core Generation Steps (Logic)
	void BuildSkeleton();
	void AssignRoomRoles();
	void CalculateDoorMasks();
	void ResolveEdgeDoorways();

	// Step 4 & 5: World Spawner & Connectors
	void SpawnDungeonRooms();
	void SpawnSharedDoorways();
	void SetupSecretPassages();
	TSubclassOf<AFCRoomBase> GetRoomClassForType(EFCRoomType Type) const;
	TSubclassOf<AFCRoomBase> SelectNormalRoomClassForCoord(
		const FIntPoint& Coord,
		const TMap<FIntPoint, TSubclassOf<AFCRoomBase>>& AssignedNormalClasses,
		const TMap<TSubclassOf<AFCRoomBase>, int32>& UsageCounts) const;

	// O(1) coordinate-to-room lookup cache synchronized with SpawnedRooms
	UPROPERTY(Transient)
	TMap<FIntPoint, TObjectPtr<AFCRoomBase>> SpawnedRoomMap;

	// Helper functions
	TStaticArray<FIntPoint, 4> GetAdjacentCoordinates(const FIntPoint& Coord) const;
	int32 CountAdjacentRooms(const FIntPoint& Coord) const;
	bool HasAdjacentRoomOfType(const FIntPoint& Coord, EFCRoomType Type) const;
	void RecalculateDistancesFrom(const FIntPoint& OriginCoord);

	FIntPoint StartRoomCoord = FIntPoint::ZeroValue;

	UPROPERTY(Transient)
	TWeakObjectPtr<APlayerStart> StartRoomPlayerStart;

	UPROPERTY(Transient)
	bool bSpawnedOwnPlayerStart = false;
};
