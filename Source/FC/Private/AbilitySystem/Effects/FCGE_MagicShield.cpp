#include "AbilitySystem/Effects/FCGE_MagicShield.h"
#include "AbilitySystem/FCAttributeSet.h"
#include "Data/FCGameplayTags.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"

UFCGE_MagicShield::UFCGE_MagicShield()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;

	StackingType = EGameplayEffectStackingType::AggregateByTarget;
	StackLimitCount = 1;
	StackDurationRefreshPolicy = EGameplayEffectStackingDurationPolicy::NeverRefresh;
	StackExpirationPolicy = EGameplayEffectStackingExpirationPolicy::ClearEntireStack;

	if (UTargetTagsGameplayEffectComponent* TargetTagsComponent = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("TargetTagsComponent")))
	{
		FInheritedTagContainer TagContainer;
		TagContainer.Added.AddTag(FCGameplayTags::Status_Buff_MagicShield);
		TargetTagsComponent->SetAndApplyTargetTagChanges(TagContainer);
		GEComponents.Add(TargetTagsComponent);
	}

	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = UFCAttributeSet::GetShieldAttribute();
	ModInfo.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat SetByCaller;
	SetByCaller.DataTag = FCGameplayTags::Data_Magnitude;
	ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);

	Modifiers.Add(ModInfo);
}
