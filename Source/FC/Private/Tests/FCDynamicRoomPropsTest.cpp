#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Map/FCDestructibleWall.h"
#include "Map/Props/FCElementalHazardProp.h"
#include "Map/Props/FCLaunchPad.h"
#include "Map/Props/FCFloorHazardZone.h"
#include "Components/StaticMeshComponent.h"
#include "Data/FCGameplayTags.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCDynamicRoomPropsTest, "FC.Map.DynamicRoomProps", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCDynamicRoomPropsTest::RunTest(const FString& Parameters)
{
	// =========================================================================
	// Test 1: Combat-Destructible Cover HP & Bomb-Only Secret Wall Preservation
	// =========================================================================
	{
		AFCDestructibleWall* SecretWall = NewObject<AFCDestructibleWall>();
		TestNotNull(TEXT("AFCDestructibleWall must be instantiable"), SecretWall);
		if (SecretWall)
		{
			TestFalse(TEXT("Secret wall defaults to bomb-only (not combat-destructible)"), SecretWall->IsDestructibleByCombatDamage());
			TestFalse(TEXT("ApplyCombatDamage must return false on bomb-only secret wall"), SecretWall->ApplyCombatDamage(20.0f));
			TestFalse(TEXT("Secret wall must remain intact after combat damage"), SecretWall->IsWallDestroyed());
		}

		AFCDestructibleWall* Cover = NewObject<AFCDestructibleWall>();
		if (Cover)
		{
			FProperty* CombatProp = AFCDestructibleWall::StaticClass()->FindPropertyByName(TEXT("bDestructibleByCombatDamage"));
			if (FBoolProperty* BoolProp = CastField<FBoolProperty>(CombatProp))
			{
				BoolProp->SetPropertyValue_InContainer(Cover, true);
			}
			TestTrue(TEXT("Cover must report combat destructibility enabled"), Cover->IsDestructibleByCombatDamage());

			// Chip damage below MaxHealth (30) should not destroy cover
			TestTrue(TEXT("First combat hit must apply damage"), Cover->ApplyCombatDamage(15.0f));
			TestFalse(TEXT("Cover must remain intact at 15/30 HP"), Cover->IsWallDestroyed());
			TestEqual(TEXT("Cover HP must drop to 15"), Cover->GetCurrentHealth(), 15.0f);

			// Low-damage bomb callback (e.g., regular projectile dual callback) must not double-damage/destroy
			TestFalse(TEXT("Sub-threshold bomb callback must not shatter combat cover"), Cover->ReceiveBombDamage_Implementation(15.0f, FVector::ZeroVector, nullptr));
			TestFalse(TEXT("Cover must still be intact after sub-threshold bomb callback"), Cover->IsWallDestroyed());

			// Lethal combat hit destroys cover
			TestTrue(TEXT("Second combat hit must apply lethal damage"), Cover->ApplyCombatDamage(15.0f));
			TestTrue(TEXT("Cover must be destroyed at 0 HP"), Cover->IsWallDestroyed());
			TestFalse(TEXT("Destroyed cover must not be combat-alive"), Cover->IsCombatTargetAlive());
		}
	}

	// =========================================================================
	// Test 2: Elemental Hazard Prop Detonation & State Transitions
	// =========================================================================
	{
		AFCElementalHazardProp* Barrel = NewObject<AFCElementalHazardProp>();
		TestNotNull(TEXT("AFCElementalHazardProp must be instantiable"), Barrel);
		if (Barrel)
		{
			TestFalse(TEXT("Barrel must start undetonated"), Barrel->IsDetonated());
			TestTrue(TEXT("Barrel must be alive combat target before detonation"), Barrel->IsCombatTargetAlive());
			TestEqual(TEXT("Default ElementTag must be Element.Fire"), Barrel->GetElementTag(), FGameplayTag(FCGameplayTags::Element_Fire));

			Barrel->Detonate(nullptr);
			TestTrue(TEXT("Barrel must be marked detonated after Detonate()"), Barrel->IsDetonated());
			TestFalse(TEXT("Detonated barrel must not be combat-alive"), Barrel->IsCombatTargetAlive());
			if (UStaticMeshComponent* Mesh = Barrel->GetPropMeshComponent())
			{
				TestEqual(TEXT("Detonated barrel mesh collision must be disabled"), Mesh->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
			}
		}
	}

	// =========================================================================
	// Test 3: Launch Pad Local-Space Velocity & Ready State
	// =========================================================================
	{
		AFCLaunchPad* LaunchPad = NewObject<AFCLaunchPad>();
		TestNotNull(TEXT("AFCLaunchPad must be instantiable"), LaunchPad);
		if (LaunchPad)
		{
			TestTrue(TEXT("LaunchPad must start ready"), LaunchPad->IsReady());
			LaunchPad->SetLaunchVelocity(FVector(500.0f, 0.0f, 800.0f));
			const FVector WorldVel = LaunchPad->GetWorldLaunchVelocity();
			TestEqual(TEXT("Launch velocity X must be 500"), WorldVel.X, 500.0);
			TestEqual(TEXT("Launch velocity Z must be 800"), WorldVel.Z, 800.0);
			TestFalse(TEXT("TryLaunchActor with nullptr must safely return false"), LaunchPad->TryLaunchActor(nullptr));
		}
	}

	// =========================================================================
	// Test 4: Floor Hazard Zone Phase Machine & Visual Feedback
	// =========================================================================
	{
		AFCFloorHazardZone* Hazard = NewObject<AFCFloorHazardZone>();
		TestNotNull(TEXT("AFCFloorHazardZone must be instantiable"), Hazard);
		if (Hazard)
		{
			TestEqual(TEXT("Hazard must start in Idle phase"), Hazard->GetCurrentPhase(), EFCFloorHazardPhase::Idle);
			TestFalse(TEXT("Idle hazard must not be active"), Hazard->IsHazardActive());

			Hazard->SetHazardPhase(EFCFloorHazardPhase::Telegraph);
			TestEqual(TEXT("Hazard phase must update to Telegraph"), Hazard->GetCurrentPhase(), EFCFloorHazardPhase::Telegraph);
			TestFalse(TEXT("Telegraph hazard must not deal damage"), Hazard->IsHazardActive());

			Hazard->SetHazardPhase(EFCFloorHazardPhase::Active);
			TestEqual(TEXT("Hazard phase must update to Active"), Hazard->GetCurrentPhase(), EFCFloorHazardPhase::Active);
			TestTrue(TEXT("Active hazard must report active"), Hazard->IsHazardActive());
		}
	}

	return true;
}

#endif
