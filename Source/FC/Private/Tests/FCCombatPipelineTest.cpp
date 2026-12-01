#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "AbilitySystem/Effects/FCGE_Damage.h"
#include "AbilitySystem/Effects/FCGE_MagicShield.h"
#include "AbilitySystem/ExecCalc/FCExecCalc_Damage.h"
#include "AbilitySystem/Abilities/FCGA_Ignite.h"
#include "Character/Player/FCPlayerCharacter.h"
#include "Character/Mob/FCMobCharacter.h"
#include "Gameplay/FCChestActor.h"
#include "Map/FCDestructibleWall.h"
#include "Combat/FCCombatUtils.h"
#include "Combat/Element/FCElementComponent.h"
#include "Combat/Projectile/FCProjectileBase.h"
#include "Combat/Projectile/FCProjectileDataAsset.h"
#include "Combat/Projectile/Behaviors/FCProjectileBehaviors.h"
#include "Combat/Wall/FCSandWall.h"
#include "Components/SphereComponent.h"
#include "Data/FCGameplayTags.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffectExtension.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFCCombatPipelineTest, "FC.Combat.UnifiedPipeline", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFCCombatPipelineTest::RunTest(const FString& Parameters)
{
	// =========================================================================
	// Test 1: UFCGE_Damage Uses UFCExecCalc_Damage + IncomingDamage Meta-Attribute
	// =========================================================================
	{
		UFCGE_Damage* DamageCDO = GetMutableDefault<UFCGE_Damage>();
		TestNotNull(TEXT("UFCGE_Damage CDO must exist"), DamageCDO);
		if (DamageCDO)
		{
			TestEqual(TEXT("UFCGE_Damage must have 1 ExecutionCalculation"), DamageCDO->Executions.Num(), 1);
			TestEqual(TEXT("UFCGE_Damage must have 0 direct Health modifiers"), DamageCDO->Modifiers.Num(), 0);
			if (DamageCDO->Executions.Num() > 0)
			{
				TestTrue(TEXT("Execution class must be UFCExecCalc_Damage"),
					DamageCDO->Executions[0].CalculationClass == UFCExecCalc_Damage::StaticClass());
			}
		}

		AFCMobCharacter* TargetMob = NewObject<AFCMobCharacter>();
		UFCAttributeSet* AttrSet = TargetMob->GetAttributeSet();
		AttrSet->InitMaxHealth(100.0f);
		AttrSet->InitHealth(100.0f);
		AttrSet->InitMaxShield(50.0f);
		AttrSet->InitShield(25.0f);

		// Unified ApplyIncomingDamageValue absorbs 25 shield and deals 15 to health -> 85 HP
		AttrSet->ApplyIncomingDamageValue(40.0f, nullptr, nullptr);
		TestEqual(TEXT("Shield must deplete to 0 after 40 damage vs 25 shield"), AttrSet->GetShield(), 0.0f);
		TestEqual(TEXT("Health must reduce to 85 after 15 residual damage"), AttrSet->GetHealth(), 85.0f);

		// Fatal damage triggers Die() through unified pipeline
		AttrSet->ApplyIncomingDamageValue(90.0f, nullptr, nullptr);
		TestEqual(TEXT("Health must clamp to 0 on fatal damage"), AttrSet->GetHealth(), 0.0f);
		TestTrue(TEXT("TargetMob must be dead after fatal damage"), TargetMob->IsDead());

		// GAS Meta-Attribute PostGameplayEffectExecute (Shield absorption + meta reset) & PreAttributeChange clamping
		AActor* GasActor = NewObject<AActor>();
		UAbilitySystemComponent* GasASC = NewObject<UAbilitySystemComponent>(GasActor);
		UFCAttributeSet* GasAttr = NewObject<UFCAttributeSet>(GasActor);
		GasAttr->InitMaxHealth(100.0f);
		GasAttr->InitHealth(100.0f);
		GasAttr->InitMaxShield(100.0f);
		GasAttr->InitShield(20.0f);

		FGameplayEffectSpec DummyDamageSpec;
		FGameplayModifierEvaluatedData Eval1(UFCAttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, 15.0f);
		FGameplayEffectModCallbackData ModData1(DummyDamageSpec, Eval1, *GasASC);
		GasAttr->InitIncomingDamage(15.0f);
		GasAttr->PostGameplayEffectExecute(ModData1);
		TestEqual(TEXT("Shield absorbs 15 -> 5 remaining"), GasAttr->GetShield(), 5.0f);
		TestEqual(TEXT("Health stays 100 while shielded"), GasAttr->GetHealth(), 100.0f);
		TestEqual(TEXT("IncomingDamage meta-attribute resets to 0"), GasAttr->GetIncomingDamage(), 0.0f);

		FGameplayModifierEvaluatedData Eval2(UFCAttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, 10.0f);
		FGameplayEffectModCallbackData ModData2(DummyDamageSpec, Eval2, *GasASC);
		GasAttr->InitIncomingDamage(10.0f);
		GasAttr->PostGameplayEffectExecute(ModData2);
		TestEqual(TEXT("Shield depletes to 0 on overflow damage"), GasAttr->GetShield(), 0.0f);
		TestEqual(TEXT("Residual 5 damage reduces Health to 95"), GasAttr->GetHealth(), 95.0f);
		TestEqual(TEXT("IncomingDamage meta-attribute resets to 0 after overflow"), GasAttr->GetIncomingDamage(), 0.0f);

		float NegShield = -10.0f;
		GasAttr->PreAttributeChange(UFCAttributeSet::GetShieldAttribute(), NegShield);
		TestEqual(TEXT("Shield clamps at 0"), NegShield, 0.0f);

		float OverShield = 150.0f;
		GasAttr->PreAttributeChange(UFCAttributeSet::GetShieldAttribute(), OverShield);
		TestEqual(TEXT("Shield clamps at MaxShield"), OverShield, 100.0f);

		float NegAttack = -5.0f;
		GasAttr->PreAttributeChange(UFCAttributeSet::GetAttackPowerAttribute(), NegAttack);
		TestEqual(TEXT("AttackPower clamps at 0"), NegAttack, 0.0f);
	}

	// =========================================================================
	// Test 2: Polymorphic IFCCombatTargetInterface (Zero Cast/IsA Chains)
	// =========================================================================
	{
		AFCPlayerCharacter* PlayerA = NewObject<AFCPlayerCharacter>();
		AFCPlayerCharacter* PlayerB = NewObject<AFCPlayerCharacter>();
		AFCMobCharacter* Mob = NewObject<AFCMobCharacter>();
		AFCChestActor* Chest = NewObject<AFCChestActor>();
		AFCDestructibleWall* Wall = NewObject<AFCDestructibleWall>();

		TestTrue(TEXT("Player team tag must be Combat.Team.Player"), PlayerA->GetCombatTeamTag() == FCGameplayTags::Combat_Team_Player);
		TestTrue(TEXT("Mob team tag must be Combat.Team.Enemy"), Mob->GetCombatTeamTag() == FCGameplayTags::Combat_Team_Enemy);
		TestTrue(TEXT("Chest team tag must be Combat.Target.Destructible"), Chest->GetCombatTeamTag() == FCGameplayTags::Combat_Target_Destructible);
		TestTrue(TEXT("Wall team tag must be Combat.Target.Destructible"), Wall->GetCombatTeamTag() == FCGameplayTags::Combat_Target_Destructible);

		TestFalse(TEXT("Player must not attack friendly player"), UFCCombatUtils::IsAttackableTarget(PlayerA, PlayerB));
		TestFalse(TEXT("Player must not attack self"), UFCCombatUtils::IsAttackableTarget(PlayerA, PlayerA));
		TestFalse(TEXT("Null target must not be attackable"), UFCCombatUtils::IsAttackableTarget(PlayerA, nullptr));
		TestTrue(TEXT("Player must be able to attack alive Mob"), UFCCombatUtils::IsAttackableTarget(PlayerA, Mob));
		TestTrue(TEXT("Player must be able to attack unopened Chest"), UFCCombatUtils::IsAttackableTarget(PlayerA, Chest));
		TestTrue(TEXT("Player must be able to attack intact DestructibleWall"), UFCCombatUtils::IsAttackableTarget(PlayerA, Wall));

		Mob->Die();
		TestFalse(TEXT("Dead Mob must not be attackable"), UFCCombatUtils::IsAttackableTarget(PlayerA, Mob));
	}

	// =========================================================================
	// Test 3: IFCInterceptableAttack & Unblockable Tag Interaction on AFCSandWall
	// =========================================================================
	{
		AFCSandWall* SandWall = NewObject<AFCSandWall>();
		AFCPlayerCharacter* Player = NewObject<AFCPlayerCharacter>();
		AFCMobCharacter* Enemy = NewObject<AFCMobCharacter>();
		AFCProjectileBase* NormalEnemyProj = NewObject<AFCProjectileBase>();
		AFCProjectileBase* UnblockableEnemyProj = NewObject<AFCProjectileBase>();

		SandWall->SetInstigator(Player);
		NormalEnemyProj->SetInstigator(Enemy);
		UnblockableEnemyProj->SetInstigator(Enemy);

		FGameplayTagContainer UnblockableTags;
		UnblockableTags.AddTag(FCGameplayTags::Combat_Attack_Projectile);
		UnblockableTags.AddTag(FCGameplayTags::Combat_Attack_Unblockable);
		UnblockableEnemyProj->SetAttackTags(UnblockableTags);

		TestTrue(TEXT("Standard enemy projectile must be interceptable by SandWall"), SandWall->CanAbsorbAttackFrom(NormalEnemyProj));
		TestFalse(TEXT("Unblockable enemy projectile must bypass SandWall via IFCInterceptableAttack"), SandWall->CanAbsorbAttackFrom(UnblockableEnemyProj));
	}

	// =========================================================================
	// Test 4: Element-Agnostic Detonation (UFCGA_Ignite with Water/Lightning Tags)
	// =========================================================================
	{
		AFCMobCharacter* TargetMob = NewObject<AFCMobCharacter>();
		TargetMob->GetAttributeSet()->InitMaxHealth(100.0f);
		TargetMob->GetAttributeSet()->InitHealth(100.0f);
		TargetMob->GetElementComponent()->AddElementTagStack(FCGameplayTags::Element_Water, 2);

		const float WaterDetonateDmg = UFCGA_Ignite::ApplyIgniteToTarget(
			nullptr,
			TargetMob,
			15.0f,
			true,
			nullptr,
			FCGameplayTags::Element_Water);

		TestEqual(TEXT("Detonating 2 Water stacks at 15/stack must deal 30 damage"), WaterDetonateDmg, 30.0f);
		TestEqual(TEXT("TargetMob health must drop to 70"), TargetMob->GetAttributeSet()->GetHealth(), 70.0f);
		TestEqual(TEXT("Water stacks must be consumed to 0"), TargetMob->GetElementComponent()->GetElementTagCount(FCGameplayTags::Element_Water), 0);
	}

	// =========================================================================
	// Test 5: Projectile DataAsset Injection & Composable TInstancedStruct Behaviors
	// =========================================================================
	{
		UFCProjectileDataAsset* ProjData = NewObject<UFCProjectileDataAsset>();
		ProjData->Damage = 2.5f;
		ProjData->LaunchSpeed = 3200.0f;
		ProjData->MaxSpeed = 3200.0f;
		ProjData->GravityScale = 0.0f;
		ProjData->LifeSpan = 4.0f;

		AFCProjectileBase* Proj = NewObject<AFCProjectileBase>();
		AFCMobCharacter* Mob = NewObject<AFCMobCharacter>();

		if (Proj->GetCollisionComponent())
		{
			Proj->GetCollisionComponent()->InitSphereRadius(14.0f);
		}
		Proj->InitializeFromDataAsset(ProjData);
		TestEqual(TEXT("Injected projectile damage must be 2.5"), Proj->GetDamage(), 2.5f);
		TestTrue(TEXT("Projectile must replicate"), Proj->GetIsReplicated());
		if (Proj->GetCollisionComponent())
		{
			TestEqual(TEXT("Native BP collision radius must be preserved"), Proj->GetCollisionComponent()->GetUnscaledSphereRadius(), 14.0f);
		}
		if (Proj->GetProjectileMovement())
		{
			TestEqual(TEXT("Injected projectile speed must be 3200.0"), Proj->GetProjectileMovement()->InitialSpeed, 3200.0f);
		}

		FFCProjectileBehavior_Pierce Pierce;
		Pierce.MaxPierceCount = 2;
		Proj->AddProjectileBehavior(TInstancedStruct<FFCProjectileBehaviorBase>::Make<FFCProjectileBehavior_Pierce>(Pierce));

		FFCProjectileBehavior_ApplyElementTags ElemBehavior;
		ElemBehavior.ElementTags = { FCGameplayTags::Element_Lightning };
		Proj->AddProjectileBehavior(TInstancedStruct<FFCProjectileBehaviorBase>::Make<FFCProjectileBehavior_ApplyElementTags>(ElemBehavior));

		// Invoke hit actor behavior directly
		ElemBehavior.OnProjectileHitActor(Proj, Mob, FHitResult());
		TestEqual(TEXT("ApplyElementTags projectile behavior must apply 1 Lightning stack"),
			Mob->GetElementComponent()->GetElementTagCount(FCGameplayTags::Element_Lightning), 1);

		// Verify pierce counter allows 2 continues then stops
		bool bContinue1 = false;
		Pierce.OnProjectileImpact(Proj, Mob, FHitResult(), bContinue1);
		TestTrue(TEXT("1st pierce impact must continue flight"), bContinue1);

		bool bContinue2 = false;
		Pierce.OnProjectileImpact(Proj, Mob, FHitResult(), bContinue2);
		TestTrue(TEXT("2nd pierce impact must continue flight"), bContinue2);

		bool bContinue3 = false;
		Pierce.OnProjectileImpact(Proj, Mob, FHitResult(), bContinue3);
		TestFalse(TEXT("3rd impact beyond MaxPierceCount=2 must terminate flight"), bContinue3);
	}

	// =========================================================================
	// Test 4: UFCGE_MagicShield Blocks Any Single Attack Completely & Disappears
	// =========================================================================
	{
		UFCGE_MagicShield* ShieldCDO = GetMutableDefault<UFCGE_MagicShield>();
		TestNotNull(TEXT("UFCGE_MagicShield CDO must exist"), ShieldCDO);
		if (ShieldCDO)
		{
			TestEqual(TEXT("UFCGE_MagicShield must have Infinite duration until hit"),
				ShieldCDO->DurationPolicy, EGameplayEffectDurationType::Infinite);
		}

		UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
		TestNotNull(TEXT("TestWorld must be created for MagicShield test"), TestWorld);
		if (TestWorld)
		{
			FWorldContext& WorldCtx = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldCtx.SetCurrentWorld(TestWorld);

			AFCPlayerCharacter* ShieldedPlayer = TestWorld->SpawnActor<AFCPlayerCharacter>();
			TestNotNull(TEXT("ShieldedPlayer must spawn"), ShieldedPlayer);
			if (ShieldedPlayer)
			{
				UAbilitySystemComponent* PlayerASC = ShieldedPlayer->GetAbilitySystemComponent();
				UFCAttributeSet* PlayerAttr = ShieldedPlayer->GetAttributeSet();
				TestNotNull(TEXT("PlayerASC must exist"), PlayerASC);
				TestNotNull(TEXT("PlayerAttr must exist"), PlayerAttr);

				if (PlayerASC && PlayerAttr)
				{
					PlayerASC->AddAttributeSetSubobject(PlayerAttr);
					PlayerASC->InitAbilityActorInfo(ShieldedPlayer, ShieldedPlayer);
					PlayerAttr->InitMaxHealth(100.0f);
					PlayerAttr->InitHealth(100.0f);
					PlayerAttr->InitMaxShield(100.0f);
					PlayerAttr->InitShield(0.0f);

					auto ApplyMagicShield = [PlayerASC]()
					{
						FGameplayEffectContextHandle Ctx = PlayerASC->MakeEffectContext();
						FGameplayEffectSpecHandle Spec = PlayerASC->MakeOutgoingSpec(UFCGE_MagicShield::StaticClass(), 1.0f, Ctx);
						if (Spec.IsValid())
						{
							Spec.Data->SetSetByCallerMagnitude(FCGameplayTags::Data_Magnitude, 20.0f);
							PlayerASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
						}
					};

					// Case A: Massive attack (999 damage > 20 shield) is completely blocked and buff disappears
					ApplyMagicShield();
					TestTrue(TEXT("Player must have Status.Buff.MagicShield after applying FCGE_MagicShield"),
						PlayerASC->HasMatchingGameplayTag(FCGameplayTags::Status_Buff_MagicShield));
					TestEqual(TEXT("Shield attribute must be 20 while MagicShield active"), PlayerAttr->GetShield(), 20.0f);

					PlayerAttr->ApplyIncomingDamageValue(999.0f, nullptr, nullptr);
					TestEqual(TEXT("Health must remain 100 after MagicShield blocks massive attack"), PlayerAttr->GetHealth(), 100.0f);
					TestFalse(TEXT("Status.Buff.MagicShield must be removed after blocking 1 attack"),
						PlayerASC->HasMatchingGameplayTag(FCGameplayTags::Status_Buff_MagicShield));
					TestEqual(TEXT("Shield attribute must return to 0 after MagicShield consumed"), PlayerAttr->GetShield(), 0.0f);

					// Case B: Small attack (5 damage < 20 shield) is also completely blocked and buff STILL disappears
					ApplyMagicShield();
					TestTrue(TEXT("Player must have Status.Buff.MagicShield on second cast"),
						PlayerASC->HasMatchingGameplayTag(FCGameplayTags::Status_Buff_MagicShield));

					PlayerAttr->ApplyIncomingDamageValue(5.0f, nullptr, nullptr);
					TestEqual(TEXT("Health must remain 100 after MagicShield blocks small attack"), PlayerAttr->GetHealth(), 100.0f);
					TestFalse(TEXT("Status.Buff.MagicShield must be removed even after small 5-damage attack"),
						PlayerASC->HasMatchingGameplayTag(FCGameplayTags::Status_Buff_MagicShield));
					TestEqual(TEXT("Shield attribute must be 0 even after small 5-damage attack"), PlayerAttr->GetShield(), 0.0f);

					// Case C: Next attack after buff disappeared deals normal damage
					PlayerAttr->ApplyIncomingDamageValue(15.0f, nullptr, nullptr);
					TestEqual(TEXT("Subsequent attack after MagicShield consumed must deal 15 damage"), PlayerAttr->GetHealth(), 85.0f);
				}
			}

			TestWorld->DestroyWorld(false);
			GEngine->DestroyWorldContext(TestWorld);
		}
	}

	return true;
}

#endif
