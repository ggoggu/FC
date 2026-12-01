#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCDoorBase.h"
#include "Map/FCDungeonManager.h"
#include "Map/FCDungeonTypes.h"
#include "Map/FCRoomBase.h"
#include "Map/FCRoomVisibilitySubsystem.h"
#include "Map/Props/FCFloorHazardZone.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCRoomVisibilityAndOptimizationTest, "FC.Map.RoomVisibilityAndOptimization", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCRoomVisibilityAndOptimizationTest::RunTest(const FString& Parameters)
{
	// =========================================================================
	// Test 1: NetDormancy & ISM Defaults on Room, Door, Wall, and Props
	// =========================================================================
	{
		AFCRoomBase* Room = NewObject<AFCRoomBase>();
		AFCDoorBase* Door = NewObject<AFCDoorBase>();
		AFCDestructibleWall* SecretWall = NewObject<AFCDestructibleWall>();
		AFCFloorHazardZone* Hazard = NewObject<AFCFloorHazardZone>();

		TestNotNull(TEXT("AFCRoomBase must be instantiable"), Room);
		TestNotNull(TEXT("AFCDoorBase must be instantiable"), Door);
		TestNotNull(TEXT("AFCDestructibleWall must be instantiable"), SecretWall);
		TestNotNull(TEXT("AFCFloorHazardZone must be instantiable"), Hazard);

		if (Room && Door && SecretWall && Hazard)
		{
			TestEqual(TEXT("AFCRoomBase must default to DORM_DormantAll"), Room->NetDormancy.GetValue(), DORM_DormantAll);
			TestEqual(TEXT("AFCDoorBase must default to DORM_DormantAll"), Door->NetDormancy.GetValue(), DORM_DormantAll);
			TestEqual(TEXT("AFCDestructibleWall must default to DORM_DormantAll"), SecretWall->NetDormancy.GetValue(), DORM_DormantAll);
			TestEqual(TEXT("AFCFloorHazardZone must default to DORM_DormantAll"), Hazard->NetDormancy.GetValue(), DORM_DormantAll);

			TestTrue(TEXT("AFCRoomBase must default to instanced walls"), Room->IsUsingInstancedWalls());
			TestNotNull(TEXT("AFCRoomBase must have WallInstancedMesh component"), Room->GetWallInstancedMeshComponent());
			TestNotNull(TEXT("AFCDoorBase must have OcclusionCurtainMesh component"), Door->GetOcclusionCurtainMeshComponent());

			// Standalone hazard remains enabled by default; room-registered empty hazard hibernates
			TestTrue(TEXT("Standalone hazard defaults to simulation enabled"), Hazard->IsSimulationEnabled());
			Room->RegisterChildHazardZone(Hazard);
			TestFalse(TEXT("Hazard registered to empty room must hibernate"), Hazard->IsSimulationEnabled());
		}
	}

	// =========================================================================
	// Test 2: Live World Room Visibility Isolation, Doorway Curtains & ISM Walls
	// =========================================================================
	if (GEngine)
	{
		UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (TestWorld)
		{
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(TestWorld);
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AFCDungeonManager* DungeonMgr = TestWorld->SpawnActor<AFCDungeonManager>(AFCDungeonManager::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			UFCRoomVisibilitySubsystem* VisibilitySubsystem = TestWorld->GetSubsystem<UFCRoomVisibilitySubsystem>();

			TestNotNull(TEXT("DungeonManager must spawn in test world"), DungeonMgr);
			TestNotNull(TEXT("UFCRoomVisibilitySubsystem must exist in Game world"), VisibilitySubsystem);

			if (DungeonMgr && VisibilitySubsystem)
			{
				DungeonMgr->GenerateDungeon();

				AFCRoomBase* StartRoom = DungeonMgr->GetStartRoom();
				TestNotNull(TEXT("StartRoom must exist after GenerateDungeon"), StartRoom);

				const TArray<TObjectPtr<AFCRoomBase>>& Rooms = DungeonMgr->GetSpawnedRooms();
				const TArray<TObjectPtr<AFCDoorBase>>& Doors = DungeonMgr->GetSpawnedSharedDoors();
				TestTrue(TEXT("Dungeon must generate multiple rooms"), Rooms.Num() >= 5);
				TestTrue(TEXT("Dungeon must generate shared doors"), Doors.Num() >= 4);

				// 1. Verify StartRoom is visible and all other rooms are hidden before crossing
				int32 HiddenRoomCount = 0;
				for (const TObjectPtr<AFCRoomBase>& Room : Rooms)
				{
					if (!Room)
					{
						continue;
					}

					// Verify O(1) GetRoomAt lookup matches spawned room
					TestEqual(TEXT("GetRoomAt must return exact room for coordinate"), DungeonMgr->GetRoomAt(Room->GetRoomData().Coordinates), Room.Get());

					// Verify ISM wall consolidation: 0 spawned wall actors, >= 8 ISM wall instances
					TestEqual(TEXT("Room with ISM walls must spawn 0 AFCWallBase actors"), Room->GetSpawnedWalls().Num(), 0);
					UInstancedStaticMeshComponent* WallISM = Room->GetWallInstancedMeshComponent();
					TestTrue(TEXT("Room WallInstancedMesh must have >= 8 instances"), WallISM && WallISM->GetInstanceCount() >= 8);

					if (Room.Get() == StartRoom)
					{
						TestTrue(TEXT("StartRoom must be visually active initially"), Room->IsRoomVisuallyActive());
						TestFalse(TEXT("StartRoom actor must not be hidden initially"), Room->IsHidden());
					}
					else
					{
						TestFalse(TEXT("Non-start rooms must be hidden until player crosses into them"), Room->IsRoomVisuallyActive());
						TestTrue(TEXT("Non-start room actors must be hidden in game initially"), Room->IsHidden());
						HiddenRoomCount++;
					}
				}
				TestEqual(TEXT("All non-start rooms must be hidden initially"), HiddenRoomCount, Rooms.Num() - 1);

				// 2. Verify shared doors connected to StartRoom are visible with active occlusion curtain,
				//    while doors connecting two hidden rooms are hidden
				AFCRoomBase* NeighborRoom = nullptr;
				AFCDoorBase* StartDoor = nullptr;
				int32 HiddenDoorCount = 0;

				for (const TObjectPtr<AFCDoorBase>& Door : Doors)
				{
					if (!Door)
					{
						continue;
					}

					TestNotNull(TEXT("Shared door ConnectedRoomA must be set"), Door->GetConnectedRoomA());
					TestNotNull(TEXT("Shared door ConnectedRoomB must be set"), Door->GetConnectedRoomB());

					const bool bTouchesStart = (Door->GetConnectedRoomA() == StartRoom || Door->GetConnectedRoomB() == StartRoom);
					if (bTouchesStart)
					{
						StartDoor = Door.Get();
						NeighborRoom = (Door->GetConnectedRoomA() == StartRoom) ? Door->GetConnectedRoomB() : Door->GetConnectedRoomA();
						TestFalse(TEXT("Door connected to StartRoom must be visible"), Door->IsHidden());
						TestTrue(TEXT("Open door leading to hidden neighbor must activate occlusion curtain"), Door->IsOcclusionCurtainActive());
					}
					else
					{
						TestTrue(TEXT("Door between two hidden rooms must be hidden"), Door->IsHidden());
						HiddenDoorCount++;
					}
				}
				TestNotNull(TEXT("StartRoom must have at least one connected door"), StartDoor);
				TestNotNull(TEXT("StartRoom must have at least one adjacent room"), NeighborRoom);
				TestTrue(TEXT("Remote doors between hidden rooms must be hidden"), HiddenDoorCount > 0);

				// 3. Simulate crossing into NeighborRoom via SyncVisibilityToPawnLocation
				if (StartRoom && NeighborRoom && StartDoor)
				{
					APawn* TestPawn = TestWorld->SpawnActor<APawn>(APawn::StaticClass(), NeighborRoom->GetActorLocation() + FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
					TestNotNull(TEXT("TestPawn must spawn"), TestPawn);

					if (TestPawn)
					{
						VisibilitySubsystem->SyncVisibilityToPawnLocation(TestPawn);
						TestEqual(TEXT("CurrentVisibleRoom must update to NeighborRoom"), VisibilitySubsystem->GetCurrentVisibleRoom(), NeighborRoom);
						TestTrue(TEXT("NeighborRoom must become visible after crossing"), NeighborRoom->IsRoomVisuallyActive());
						TestFalse(TEXT("NeighborRoom must not be hidden after crossing"), NeighborRoom->IsHidden());
						TestFalse(TEXT("StartRoom must hide in CurrentRoomOnly mode after crossing"), StartRoom->IsRoomVisuallyActive());
						TestTrue(TEXT("StartRoom actor must be hidden in CurrentRoomOnly mode"), StartRoom->IsHidden());

						// 4. Switch to VisitedRooms mode: both StartRoom and NeighborRoom become visible
						VisibilitySubsystem->SetVisibilityMode(EFCRoomVisibilityMode::VisitedRooms);
						TestTrue(TEXT("StartRoom must be visible in VisitedRooms mode"), StartRoom->IsRoomVisuallyActive());
						TestTrue(TEXT("NeighborRoom must remain visible in VisitedRooms mode"), NeighborRoom->IsRoomVisuallyActive());
						TestFalse(TEXT("Door between two visible rooms must deactivate occlusion curtain"), StartDoor->IsOcclusionCurtainActive());
					}
				}

				DungeonMgr->ClearDungeon();
			}

			TestWorld->DestroyWorld(false);
			GEngine->DestroyWorldContext(TestWorld);
		}
	}

	return true;
}

#endif
