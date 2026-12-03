#include "UI/ViewModel/FCCardViewModel.h"
#include "Data/Card/FCCardDataAsset.h"
#include "Data/Card/FCCardHandContainer.h"
#include "Data/Card/FCCardSubsystem.h"
#include "Data/FCGameplayTags.h"

void UFCCardViewModel::SetUpgradeLevel(int32 InLevel)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(UpgradeLevel, InLevel))
	{
		UE_MVVM_SET_PROPERTY_VALUE(bIsUpgraded, UpgradeLevel > 0);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetFormattedDisplayName);
	}
}

void UFCCardViewModel::SetIsLocked(bool bInLocked)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bIsLocked, bInLocked))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCanPlay);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetManaCostTextColor);
	}
}

void UFCCardViewModel::SetManaCost(int32 InCost)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(ManaCost, InCost))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetFormattedManaCost);
	}
}

void UFCCardViewModel::SetCardName(const FText& InName)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(CardName, InName))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetFormattedDisplayName);
	}
}

void UFCCardViewModel::SetCardType(EFCCardType InType)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(CardType, InType))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetFormattedCardType);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCardTypeBadgeColor);
	}
}

void UFCCardViewModel::SetHasKeywords(bool bInHasKeywords)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bHasKeywords, bInHasKeywords))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetKeywordsVisibility);
	}
}

void UFCCardViewModel::SetIsPlayable(bool bInPlayable)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bIsPlayable, bInPlayable))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCanPlay);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetManaCostTextColor);
	}
}

void UFCCardViewModel::InitializeFromCardItem(const FFCCardItem& InItem, const UFCCardDataAsset* InDataAsset)
{
	SetCardGuid(InItem.CardGuid);
	SetCardId(InItem.CardId);
	SetUpgradeLevel(InItem.UpgradeLevel);
	SetIsLocked(InItem.bIsLocked);

	// Static Data Asset Resolution: If InDataAsset was not passed in, look it up via Subsystem
	const UFCCardDataAsset* StaticData = InDataAsset;
	if (!StaticData && !InItem.CardId.IsNone())
	{
		if (UFCCardSubsystem* Subsystem = UFCCardSubsystem::GetCardSubsystem(this))
		{
			StaticData = Subsystem->GetCardDataAsset(InItem.CardId);
		}
	}

	if (StaticData)
	{
		const FText RealCardName = !StaticData->DisplayData.CardName.IsEmpty()
			? StaticData->DisplayData.CardName
			: FText::FromName(!StaticData->GetCardId().IsNone() ? StaticData->GetCardId() : StaticData->GetFName());

		SetCardName(RealCardName);
		SetCardDescription(StaticData->DisplayData.CardDescription);
		SetCardIcon(StaticData->DisplayData.CardIcon);
		SetCardType(StaticData->GameplayData.CardType);
		SetRarity(StaticData->DisplayData.Rarity);
		SetManaCost(StaticData->GameplayData.BaseManaCost);
		SetRequiredClassTag(StaticData->GameplayData.RequiredClassTag);
		SetElementTags(StaticData->GameplayData.ElementTags);
		SetIsNeutral(StaticData->GameplayData.IsNeutral());
		SetFormattedClassText(FCClassTraitUtils::GetClassDisplayName(StaticData->GameplayData.RequiredClassTag, this));
		SetClassTraitTypeName(FCClassTraitUtils::GetTraitCategoryName(StaticData->GameplayData.RequiredClassTag, this));

		const FText FormattedTrait = StaticData->GameplayData.GetFormattedTraitText(this);
		SetClassTraitFormattedText(FormattedTrait);
		SetHasClassTrait(!FormattedTrait.IsEmpty());

		SetExhaustsOnPlay(StaticData->GameplayData.DoesExhaustOnPlay());
		const FText KeywordsText = StaticData->GameplayData.GetFormattedKeywordsText();
		SetFormattedKeywords(KeywordsText);
		SetHasKeywords(!KeywordsText.IsEmpty());
	}
	else
	{
		SetCardName(FText::FromName(InItem.CardId));
		SetCardDescription(FText::GetEmpty());
		SetRequiredClassTag(FCGameplayTags::Class_Neutral);
		SetElementTags({});
		SetIsNeutral(true);
		SetFormattedClassText(FCClassTraitUtils::GetClassDisplayName(FCGameplayTags::Class_Neutral, this));
		SetClassTraitTypeName(FCClassTraitUtils::GetTraitCategoryName(FCGameplayTags::Class_Neutral, this));
		SetClassTraitFormattedText(FText::GetEmpty());
		SetHasClassTrait(false);
		SetExhaustsOnPlay(false);
		SetFormattedKeywords(FText::GetEmpty());
		SetHasKeywords(false);
	}
}

FText UFCCardViewModel::GetFormattedDisplayName() const
{
	if (UpgradeLevel > 0)
	{
		return FText::Format(NSLOCTEXT("FC_Card", "UpgradedName", "{0} +{1}"), CardName, FText::AsNumber(UpgradeLevel));
	}
	return CardName;
}

FText UFCCardViewModel::GetFormattedManaCost() const
{
	return FText::AsNumber(ManaCost);
}

FText UFCCardViewModel::GetFormattedCardType() const
{
	switch (CardType)
	{
	case EFCCardType::Attack:
		return NSLOCTEXT("FC_Card", "CardType_Attack", "공격");
	case EFCCardType::Skill:
		return NSLOCTEXT("FC_Card", "CardType_Skill", "스킬");
	case EFCCardType::Power:
		return NSLOCTEXT("FC_Card", "CardType_Power", "파워");
	case EFCCardType::Item:
		return NSLOCTEXT("FC_Card", "CardType_Item", "아이템");
	case EFCCardType::Curse:
		return NSLOCTEXT("FC_Card", "CardType_Curse", "저주");
	default:
		return FText::GetEmpty();
	}
}

FLinearColor UFCCardViewModel::GetCardTypeBadgeColor() const
{
	return FLinearColor::White;
}

FSlateColor UFCCardViewModel::GetManaCostTextColor() const
{
	if (!GetCanPlay())
	{
		return FSlateColor(FLinearColor(0.95f, 0.35f, 0.32f, 1.0f));
	}
	return FSlateColor(FLinearColor(0.98f, 0.97f, 0.94f, 1.0f));
}

ESlateVisibility UFCCardViewModel::GetKeywordsVisibility() const
{
	return bHasKeywords ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed;
}

bool UFCCardViewModel::GetCanPlay() const
{
	return bIsPlayable && !bIsLocked;
}
