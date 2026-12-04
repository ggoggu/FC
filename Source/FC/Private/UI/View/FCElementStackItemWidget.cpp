#include "UI/View/FCElementStackItemWidget.h"
#include "Data/Class/FCClassSubsystem.h"
#include "Data/FCGameplayTags.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"

UFCElementStackItemWidget::UFCElementStackItemWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UFCElementStackItemWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (CurrentElementTag.IsValid() && CurrentElementTag != FCGameplayTags::Element_None)
	{
		SetElement(CurrentElementTag, CurrentSlotIndex);
	}
}

void UFCElementStackItemWidget::SetElement(FGameplayTag InElementTag, int32 InSlotIndex)
{
	CurrentElementTag = InElementTag;
	CurrentSlotIndex = InSlotIndex;

	const FLinearColor ElementColor = GetColorForElement(InElementTag, this);
	const bool bHasMedallionFrame = (Img_RingBorder != nullptr) || (Img_ElementGlow != nullptr);

	if (Img_RingBorder)
	{
		Img_RingBorder->SetColorAndOpacity(ElementColor);
	}

	if (Img_ElementGlow)
	{
		FLinearColor GlowColor = ElementColor;
		GlowColor.A *= ElementGlowAlpha;
		Img_ElementGlow->SetColorAndOpacity(GlowColor);
	}

	if (Border_Background && !bHasMedallionFrame)
	{
		Border_Background->SetBrushColor(ElementColor);
	}

	UTexture2D* IconTex = nullptr;
	if (Img_ElementIcon)
	{
		if (const UFCClassSubsystem* ClassSub = UFCClassSubsystem::GetClassSubsystem(this))
		{
			if (const FFCElementDefinitionRow* Row = ClassSub->FindElementRowPtr(InElementTag))
			{
				if (!Row->Icon.IsNull())
				{
					IconTex = Row->Icon.LoadSynchronous();
				}
			}
		}

		if (IconTex)
		{
			Img_ElementIcon->SetBrushFromTexture(IconTex, false);
			Img_ElementIcon->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			Img_ElementIcon->SetBrushFromTexture(nullptr);
			Img_ElementIcon->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (Text_ElementInitial)
	{
		Text_ElementInitial->SetText(FText::FromString(GetShortNameForElement(InElementTag, this)));
		Text_ElementInitial->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		Text_ElementInitial->SetVisibility(IconTex ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}

	OnElementUpdated(InElementTag, InSlotIndex);
	OnPlayStackAddedAnimation();
}

void UFCElementStackItemWidget::ClearElement()
{
	CurrentElementTag = FGameplayTag::EmptyTag;
	CurrentSlotIndex = 0;

	const FLinearColor NeutralColor = GetColorForElement(FCGameplayTags::Element_None, this);
	const bool bHasMedallionFrame = (Img_RingBorder != nullptr) || (Img_ElementGlow != nullptr);

	if (Img_RingBorder)
	{
		Img_RingBorder->SetColorAndOpacity(NeutralColor);
	}

	if (Img_ElementGlow)
	{
		Img_ElementGlow->SetColorAndOpacity(FLinearColor(NeutralColor.R, NeutralColor.G, NeutralColor.B, 0.0f));
	}

	if (Border_Background && !bHasMedallionFrame)
	{
		Border_Background->SetBrushColor(NeutralColor);
	}

	if (Text_ElementInitial)
	{
		Text_ElementInitial->SetText(FText::GetEmpty());
	}

	if (Img_ElementIcon)
	{
		Img_ElementIcon->SetBrushFromTexture(nullptr);
		Img_ElementIcon->SetVisibility(ESlateVisibility::Collapsed);
	}

	OnElementUpdated(FGameplayTag::EmptyTag, 0);
}

FLinearColor UFCElementStackItemWidget::GetColorForElement(FGameplayTag InElementTag, const UObject* WorldContextObject)
{
	return FCClassTraitUtils::GetElementColor(InElementTag, WorldContextObject);
}

FText UFCElementStackItemWidget::GetDisplayNameForElement(FGameplayTag InElementTag, const UObject* WorldContextObject)
{
	return FCClassTraitUtils::GetElementDisplayName(InElementTag, WorldContextObject);
}

FString UFCElementStackItemWidget::GetShortNameForElement(FGameplayTag InElementTag, const UObject* WorldContextObject)
{
	return FCClassTraitUtils::GetElementShortCode(InElementTag, WorldContextObject);
}
