#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Camera/FCCameraComponent.h"
#include "Camera/FCCameraModeDataAsset.h"
#include "Controller/Player/FCCardTargetingComponent.h"
#include "GameFramework/Pawn.h"
#include "Map/FCDestructibleWall.h"
#include "Map/FCDoorBase.h"
#include "Map/FCDungeonTypes.h"
#include "Map/FCRoomBase.h"
#include "Map/FCWallBase.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCCameraWallFadeTest, "FC.Camera.WallCollisionBypassAndFade", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCCameraWallFadeTest::RunTest(const FString& Parameters)
{
	// =========================================================================
	// Test 1: Wall & Door Components Ignore ECC_Camera While Blocking Gameplay
	// =========================================================================
	{
		AFCRoomBase* Room = NewObject<AFCRoomBase>();
		AFCWallBase* Wall = NewObject<AFCWallBase>();
		AFCDestructibleWall* DestructibleWall = NewObject<AFCDestructibleWall>();
		AFCDoorBase* Door = NewObject<AFCDoorBase>();
		UFCCameraModeDataAsset* CameraMode = NewObject<UFCCameraModeDataAsset>();

		TestNotNull(TEXT("AFCRoomBase must instantiate"), Room);
		TestNotNull(TEXT("AFCWallBase must instantiate"), Wall);
		TestNotNull(TEXT("AFCDestructibleWall must instantiate"), DestructibleWall);
		TestNotNull(TEXT("AFCDoorBase must instantiate"), Door);
		TestNotNull(TEXT("UFCCameraModeDataAsset must instantiate"), CameraMode);

		if (Room && Wall && DestructibleWall && Door && CameraMode)
		{
			UInstancedStaticMeshComponent* WallISM = Room->GetWallInstancedMeshComponent();
			UInstancedStaticMeshComponent* LintelISM = Room->GetDoorLintelInstancedMeshComponent();
			TestNotNull(TEXT("Room must have WallInstancedMesh"), WallISM);
			TestNotNull(TEXT("Room must have DoorLintelInstancedMesh"), LintelISM);

			if (WallISM && LintelISM)
			{
				TestEqual(TEXT("WallInstancedMesh must ignore ECC_Camera"), WallISM->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
				TestEqual(TEXT("WallInstancedMesh must still block ECC_Visibility"), WallISM->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
				TestEqual(TEXT("WallInstancedMesh must still block ECC_Pawn"), WallISM->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
				TestEqual(TEXT("DoorLintelInstancedMesh must ignore ECC_Camera"), LintelISM->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
				TestTrue(TEXT("WallInstancedMesh must allocate at least 1 custom data float"), WallISM->NumCustomDataFloats >= 1);
				TestTrue(TEXT("DoorLintelInstancedMesh must allocate at least 1 custom data float"), LintelISM->NumCustomDataFloats >= 1);
			}

			if (UStaticMeshComponent* WallMesh = Wall->GetWallMeshComponent())
			{
				TestEqual(TEXT("AFCWallBase::WallMesh must ignore ECC_Camera"), WallMesh->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
				TestEqual(TEXT("AFCWallBase::WallMesh must still block ECC_Pawn"), WallMesh->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
			}

			if (UStaticMeshComponent* IntactMesh = DestructibleWall->GetIntactWallMeshComponent())
			{
				TestEqual(TEXT("AFCDestructibleWall::IntactWallMesh must ignore ECC_Camera"), IntactMesh->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
			}

			if (UStaticMeshComponent* DoorMesh = Door->GetDoorMeshComponent())
			{
				TestEqual(TEXT("AFCDoorBase::DoorMesh must ignore ECC_Camera"), DoorMesh->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);
			}

			TestTrue(TEXT("CameraModeDataAsset defaults to bEnableWallOcclusionFade = true"), CameraMode->bEnableWallOcclusionFade);
			TestEqual(TEXT("CameraModeDataAsset defaults to WallFadeTargetOpacity = 0.0 (completely transparent)"), CameraMode->WallFadeTargetOpacity, 0.0f);
		}
	}

	// =========================================================================
	// Test 2: Directional Occlusion Mask & Per-Direction ISM Wall Fade + Reset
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

			AFCRoomBase* Room = TestWorld->SpawnActor<AFCRoomBase>(AFCRoomBase::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			AFCDoorBase* SouthDoor = TestWorld->SpawnActor<AFCDoorBase>(AFCDoorBase::StaticClass(), FVector(0.0f, -1200.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f), SpawnParams);

			TestNotNull(TEXT("Room must spawn in test world"), Room);
			TestNotNull(TEXT("SouthDoor must spawn in test world"), SouthDoor);

			if (Room && SouthDoor)
			{
				if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
				{
					if (UInstancedStaticMeshComponent* WallISM = Room->GetWallInstancedMeshComponent())
					{
						WallISM->SetStaticMesh(CubeMesh);
					}
				}

				FFCRoomData RoomData;
				RoomData.RoomType = EFCRoomType::Start;
				RoomData.DoorMask = EFCDungeonDoor::South;
				Room->SetManageDoorsExternally(true);
				Room->RegisterConnectedDoor(SouthDoor);
				Room->InitializeRoom(RoomData);

				const FVector PlayerCenter(0.0f, 0.0f, 100.0f);

				// Camera inside room -> no walls occluded
				TestEqual(TEXT("Camera inside room should not occlude any walls"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(0.0f, -400.0f, 200.0f), PlayerCenter),
					static_cast<uint8>(0));

				// Camera behind each cardinal wall looking inward
				TestEqual(TEXT("Camera behind South wall should occlude South"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(0.0f, -1400.0f, 200.0f), FVector(0.0f, -1000.0f, 100.0f)),
					static_cast<uint8>(EFCDungeonDoor::South));

				TestEqual(TEXT("Camera behind North wall should occlude North"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(0.0f, 1400.0f, 200.0f), FVector(0.0f, 1000.0f, 100.0f)),
					static_cast<uint8>(EFCDungeonDoor::North));

				TestEqual(TEXT("Camera behind East wall should occlude East"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(1400.0f, 0.0f, 200.0f), FVector(1000.0f, 0.0f, 100.0f)),
					static_cast<uint8>(EFCDungeonDoor::East));

				TestEqual(TEXT("Camera behind West wall should occlude West"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(-1400.0f, 0.0f, 200.0f), FVector(-1000.0f, 0.0f, 100.0f)),
					static_cast<uint8>(EFCDungeonDoor::West));

				// Camera behind SW corner looking NE -> South + West
				TestEqual(TEXT("Camera behind SW corner should occlude South and West"),
					UFCCameraComponent::ComputeOccludingWallMask(Room, FVector(-1350.0f, -1350.0f, 200.0f), FVector(-950.0f, -950.0f, 100.0f)),
					static_cast<uint8>(EFCDungeonDoor::South | EFCDungeonDoor::West));

				// Fade South wall to completely transparent (0.0)
				Room->SetWallDirectionOpacity(EFCDungeonDoor::South, 0.0f);
				TestEqual(TEXT("South wall opacity must be 0.0"), Room->GetWallDirectionOpacity(EFCDungeonDoor::South), 0.0f);
				TestEqual(TEXT("North wall opacity must remain 1.0"), Room->GetWallDirectionOpacity(EFCDungeonDoor::North), 1.0f);
				TestEqual(TEXT("East wall opacity must remain 1.0"), Room->GetWallDirectionOpacity(EFCDungeonDoor::East), 1.0f);
				TestEqual(TEXT("West wall opacity must remain 1.0"), Room->GetWallDirectionOpacity(EFCDungeonDoor::West), 1.0f);
				TestEqual(TEXT("SouthDoor camera fade opacity must sync to 0.0"), SouthDoor->GetCameraFadeOpacity(), 0.0f);

				if (UStaticMeshComponent* DoorMesh = SouthDoor->GetDoorMeshComponent())
				{
					TestTrue(TEXT("SouthDoor mesh must be hidden in game when opacity <= 0.05"), DoorMesh->bHiddenInGame != 0);
				}
				if (UStaticMeshComponent* CurtainMesh = SouthDoor->GetOcclusionCurtainMeshComponent())
				{
					TestTrue(TEXT("SouthDoor occlusion curtain must be hidden in game when opacity <= 0.05"), CurtainMesh->bHiddenInGame != 0);
				}
				if (UStaticMeshComponent* FloorMesh = SouthDoor->GetPassageFloorMeshComponent())
				{
					TestFalse(TEXT("SouthDoor passage floor must remain visible when door fades"), FloorMesh->bHiddenInGame != 0);
				}

				// Client-side discovery test: door linked via SetConnectedRooms without Room->RegisterConnectedDoor
				AFCDoorBase* NorthDoor = TestWorld->SpawnActor<AFCDoorBase>(AFCDoorBase::StaticClass(), FVector(0.0f, 1200.0f, 0.0f), FRotator(0.0f, 90.0f, 0.0f), SpawnParams);
				if (NorthDoor)
				{
					NorthDoor->SetConnectedRooms(Room, nullptr);
					Room->SetWallDirectionOpacity(EFCDungeonDoor::North, 0.0f);
					TestEqual(TEXT("Subsystem-discovered NorthDoor must fade to 0.0 without ConnectedDoors entry"), NorthDoor->GetCameraFadeOpacity(), 0.0f);
					Room->SetWallDirectionOpacity(EFCDungeonDoor::North, 1.0f);
					TestEqual(TEXT("Subsystem-discovered NorthDoor must restore to 1.0"), NorthDoor->GetCameraFadeOpacity(), 1.0f);
				}

				// =========================================================================
				// Test 3: Card Targeting Ray Pierces Faded & Back-Occluding Walls
				// =========================================================================
				APawn* TestPawn = TestWorld->SpawnActor<APawn>(APawn::StaticClass(), FVector(500.0f, -1050.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), SpawnParams);
				TestNotNull(TEXT("TestPawn must spawn for card targeting raycast verification"), TestPawn);

				if (TestPawn)
				{
					const FVector CamBehindSouthWall(500.0f, -1450.0f, 200.0f);
					const FVector AimForwardNorth(0.0f, 1.0f, 0.0f);

					// Confirm a raw visibility trace hits the faded South wall first
					FHitResult RawSouthHit;
					FCollisionQueryParams RawParams(SCENE_QUERY_STAT(TestRawSouthWall), true, TestPawn);
					const bool bRawHit = TestWorld->LineTraceSingleByChannel(
						RawSouthHit,
						CamBehindSouthWall,
						CamBehindSouthWall + AimForwardNorth * 5000.0f,
						ECC_Visibility,
						RawParams);

					TestTrue(TEXT("Raw visibility trace from behind South wall should hit South wall"), bRawHit && RawSouthHit.bBlockingHit);
					if (bRawHit)
					{
						TestTrue(TEXT("Raw hit must be on South wall (Y < -1000)"), RawSouthHit.ImpactPoint.Y < -1000.0f);
						TestTrue(TEXT("AFCRoomBase::IsWallComponentInstanceFaded must report faded South wall ISM instance as faded"),
							Room->IsWallComponentInstanceFaded(RawSouthHit.GetComponent(), RawSouthHit.Item));
					}

					// Piercing trace must skip the faded South wall ISM instance and hit the opaque opposite North wall
					FHitResult PiercedHit;
					const bool bPiercedHit = UFCCardTargetingComponent::TraceCardTargetRay(
						TestWorld,
						TestPawn,
						nullptr,
						CamBehindSouthWall,
						AimForwardNorth,
						AimForwardNorth,
						5000.0f,
						true,
						PiercedHit);

					TestTrue(TEXT("Card target ray from behind faded South wall must pierce through to opposite wall"), bPiercedHit && PiercedHit.bBlockingHit);
					if (bPiercedHit)
					{
						TestTrue(TEXT("Pierced hit must reach opposite North wall (Y > 1000), not South wall"), PiercedHit.ImpactPoint.Y > 1000.0f);
						TestFalse(TEXT("Opposite opaque North wall ISM instance must NOT be reported as faded"),
							Room->IsWallComponentInstanceFaded(PiercedHit.GetComponent(), PiercedHit.Item));
					}
				}

				// Reset all wall opacities back to 1.0
				Room->ResetAllWallOpacities();
				TestEqual(TEXT("South wall opacity must reset to 1.0"), Room->GetWallDirectionOpacity(EFCDungeonDoor::South), 1.0f);
				TestEqual(TEXT("SouthDoor camera fade opacity must reset to 1.0"), SouthDoor->GetCameraFadeOpacity(), 1.0f);

				if (UStaticMeshComponent* DoorMesh = SouthDoor->GetDoorMeshComponent())
				{
					TestFalse(TEXT("SouthDoor mesh must unhide when opacity resets to 1.0"), DoorMesh->bHiddenInGame != 0);
				}

				if (TestPawn)
				{
					const FVector CamBehindSouthWall(500.0f, -1450.0f, 200.0f);
					const FVector AimForwardNorth(0.0f, 1.0f, 0.0f);

					// Even before wall fade completes (opacity == 1.0), shoulder-view guard skips non-attackable vertical wall between camera and pawn
					FHitResult ShoulderGuardHit;
					const bool bShoulderHit = UFCCardTargetingComponent::TraceCardTargetRay(
						TestWorld,
						TestPawn,
						nullptr,
						CamBehindSouthWall,
						AimForwardNorth,
						AimForwardNorth,
						5000.0f,
						true,
						ShoulderGuardHit);

					TestTrue(TEXT("Shoulder-view back-wall guard must still pierce opaque wall between camera and pawn"), bShoulderHit && ShoulderGuardHit.bBlockingHit);
					if (bShoulderHit)
					{
						TestTrue(TEXT("Shoulder-view guard hit must land on opposite North wall (Y > 1000)"), ShoulderGuardHit.ImpactPoint.Y > 1000.0f);
					}

					// When NOT in shoulder view (e.g. first-person) and wall is opaque, trace must hit the South wall normally
					FHitResult NonShoulderHit;
					const bool bNonShoulderHit = UFCCardTargetingComponent::TraceCardTargetRay(
						TestWorld,
						TestPawn,
						nullptr,
						CamBehindSouthWall,
						AimForwardNorth,
						AimForwardNorth,
						5000.0f,
						false,
						NonShoulderHit);

					TestTrue(TEXT("Non-shoulder trace against opaque South wall must hit South wall normally"), bNonShoulderHit && NonShoulderHit.bBlockingHit);
					if (bNonShoulderHit)
					{
						TestTrue(TEXT("Non-shoulder opaque hit must stay on South wall (Y < -1000)"), NonShoulderHit.ImpactPoint.Y < -1000.0f);
					}
				}
			}

			GEngine->DestroyWorldContext(TestWorld);
			TestWorld->DestroyWorld(false);
		}
	}

	return true;
}

#endif
