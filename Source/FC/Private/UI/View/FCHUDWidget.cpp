#include "UI/View/FCHUDWidget.h"
#include "UI/View/FCHandWidget.h"
#include "UI/View/FCStatusToggleContainerWidget.h"
#include "UI/View/FCCardPileWidget.h"
#include "UI/ViewModel/FCHUDViewModel.h"
#include "UI/ViewModel/FCHandViewModel.h"
#include "UI/ViewModel/FCStatusToggleContainerViewModel.h"
#include "UI/ViewModel/FCCardPileViewModel.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Rendering/DrawElements.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Card/FCCardDeckComponent.h"
#include "View/MVVMView.h"

UFCHUDWidget::UFCHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, HandWidget(nullptr)
	, StatusToggleContainerWidget(nullptr)
	, CardPileWidget(nullptr)
	, Btn_DrawPile(nullptr)
	, Btn_DiscardPile(nullptr)
	, AimReticleWidget(nullptr)
	, HUDViewModel(nullptr)
{
}

void UFCHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (Btn_DrawPile)
	{
		Btn_DrawPile->OnClicked.RemoveDynamic(this, &UFCHUDWidget::HandleDrawPileButtonClicked);
		Btn_DrawPile->OnClicked.AddDynamic(this, &UFCHUDWidget::HandleDrawPileButtonClicked);
	}

	if (Btn_DiscardPile)
	{
		Btn_DiscardPile->OnClicked.RemoveDynamic(this, &UFCHUDWidget::HandleDiscardPileButtonClicked);
		Btn_DiscardPile->OnClicked.AddDynamic(this, &UFCHUDWidget::HandleDiscardPileButtonClicked);
	}

	if (AimReticleWidget)
	{
		AimReticleWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (HUDViewModel)
	{
		if (UMVVMView* View = GetExtension<UMVVMView>())
		{
			if (!View->SetViewModel(TEXT("FCHUDViewModel"), HUDViewModel))
			{
				View->SetViewModelByClass(HUDViewModel);
			}

			if (View->IsConstructed())
			{
				View->ExecuteViewModelBindings(TEXT("FCHUDViewModel"));
			}
		}

		if (HandWidget)
		{
			HandWidget->SetHandViewModel(HUDViewModel->GetOrCreateHandViewModel());
		}

		if (StatusToggleContainerWidget)
		{
			StatusToggleContainerWidget->SetContainerViewModel(HUDViewModel->GetOrCreateStatusContainerViewModel());
		}

		if (CardPileWidget)
		{
			CardPileWidget->SetPileViewModel(HUDViewModel->GetOrCreatePileViewerViewModel());
		}
	}
}

void UFCHUDWidget::SetHUDViewModel(UFCHUDViewModel* InViewModel)
{
	HUDViewModel = InViewModel;

	if (UMVVMView* View = GetExtension<UMVVMView>())
	{
		if (!View->SetViewModel(TEXT("FCHUDViewModel"), InViewModel))
		{
			View->SetViewModelByClass(InViewModel);
		}

		if (View->IsConstructed())
		{
			View->ExecuteViewModelBindings(TEXT("FCHUDViewModel"));
		}
	}

	if (HUDViewModel)
	{
		if (HandWidget)
		{
			HandWidget->SetHandViewModel(HUDViewModel->GetOrCreateHandViewModel());
		}

		if (StatusToggleContainerWidget)
		{
			StatusToggleContainerWidget->SetContainerViewModel(HUDViewModel->GetOrCreateStatusContainerViewModel());
		}

		if (CardPileWidget)
		{
			CardPileWidget->SetPileViewModel(HUDViewModel->GetOrCreatePileViewerViewModel());
		}
	}

	OnHUDViewModelAssigned(InViewModel);
}

bool UFCHUDWidget::IsPileViewerOpen() const
{
	return HUDViewModel && HUDViewModel->IsPileViewerOpen();
}

void UFCHUDWidget::HandleDrawPileButtonClicked()
{
	if (HandWidget && HandWidget->HasHeldCard())
	{
		HandWidget->ClearHeldCard();
	}

	if (HUDViewModel)
	{
		HUDViewModel->TogglePileViewer(EFCCardZone::DrawPile);
	}
}

void UFCHUDWidget::HandleDiscardPileButtonClicked()
{
	if (HandWidget && HandWidget->HasHeldCard())
	{
		HandWidget->ClearHeldCard();
	}

	if (HUDViewModel)
	{
		HUDViewModel->TogglePileViewer(EFCCardZone::DiscardPile);
	}
}

FReply UFCHUDWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (HandWidget && HandWidget->HasHeldCard())
		{
			HandWidget->PlayHeldCard();
			return FReply::Handled();
		}
	}
	else if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		if (HandWidget && HandWidget->HasHeldCard())
		{
			HandWidget->ClearHeldCard();
			return FReply::Handled();
		}
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void UFCHUDWidget::UpdateCardAimDisplay(const FFCCardAimDisplayData& InAimData)
{
	const bool bStateChanged =
		(CardAimDisplayData.bIsAiming != InAimData.bIsAiming) ||
		(CardAimDisplayData.bHasLockedTarget != InAimData.bHasLockedTarget) ||
		(CardAimDisplayData.bIsAligned != InAimData.bIsAligned);

	CardAimDisplayData = InAimData;

	if (AimReticleWidget)
	{
		const bool bShowCustomReticle = CardAimDisplayData.bIsAiming && CardAimDisplayData.bTargetOnScreen;
		AimReticleWidget->SetVisibility(bShowCustomReticle ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShowCustomReticle)
		{
			if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(AimReticleWidget->Slot))
			{
				CanvasSlot->SetPosition(CardAimDisplayData.TargetWidgetPos);
			}
		}
	}

	if (bStateChanged)
	{
		OnCardAimStateChanged(CardAimDisplayData.bIsAiming, CardAimDisplayData.bHasLockedTarget, CardAimDisplayData.bIsAligned);
	}
}

void UFCHUDWidget::ClearCardAimDisplay()
{
	const bool bStateChanged =
		CardAimDisplayData.bIsAiming ||
		CardAimDisplayData.bHasLockedTarget ||
		CardAimDisplayData.bIsAligned;

	CardAimDisplayData.ResetForFrame();

	if (AimReticleWidget)
	{
		AimReticleWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (bStateChanged)
	{
		OnCardAimStateChanged(false, false, false);
	}
}

int32 UFCHUDWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	const int32 BaseLayerId = Super::NativePaint(
		Args,
		AllottedGeometry,
		MyCullingRect,
		OutDrawElements,
		LayerId,
		InWidgetStyle,
		bParentEnabled);

	if (!bDrawProceduralAimLines || !CardAimDisplayData.bIsAiming)
	{
		return BaseLayerId;
	}

	const int32 ShadowLayerId = BaseLayerId + 1;
	const int32 StrokeLayerId = BaseLayerId + 2;

	const FLinearColor PrimaryColor = CardAimDisplayData.bUseCustomTint
		? CardAimDisplayData.PrimaryTint
		: (CardAimDisplayData.bHasLockedTarget
			? AimLockedColor
			: (CardAimDisplayData.bIsAligned ? AimAlignedColor : AimLineColor));

	const FLinearColor CoreColor = CardAimDisplayData.bUseCustomTint
		? CardAimDisplayData.CoreTint
		: AimCoreColor;

	const float CoreBlend = CardAimDisplayData.bHasLockedTarget ? 0.22f : 0.42f;
	FLinearColor StrokeColor = FMath::Lerp(PrimaryColor, CoreColor, CoreBlend);
	StrokeColor.A = FMath::Clamp(PrimaryColor.A, 0.78f, 0.96f);

	const FLinearColor SoftShadowColor(
		AimShadowColor.R,
		AimShadowColor.G,
		AimShadowColor.B,
		AimShadowColor.A * StrokeColor.A * 0.65f);

	auto DrawPoly = [&](int32 TargetLayer, const TArray<FVector2D>& Pts, const FLinearColor& Color, float Thickness)
	{
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			TargetLayer,
			AllottedGeometry.ToPaintGeometry(),
			Pts,
			ESlateDrawEffect::None,
			Color,
			true,
			Thickness);
	};

	// Target lock-on ring and first-person center dot (3D straight ground lane is rendered in world space by AFCPlayerController)
	if (!AimReticleWidget && CardAimDisplayData.bTargetOnScreen)
	{
		const FVector2D Center = CardAimDisplayData.TargetWidgetPos;
		if (CardAimDisplayData.bHasLockedTarget)
		{
			const float RingRadius = FMath::Clamp(AimReticleRadius * 0.75f, 9.0f, 15.0f);
			constexpr int32 RingSegments = 28;
			TArray<FVector2D> RingPts;
			RingPts.Reserve(RingSegments + 1);
			for (int32 i = 0; i <= RingSegments; ++i)
			{
				const float Angle = (static_cast<float>(i) / static_cast<float>(RingSegments)) * 2.0f * PI;
				RingPts.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RingRadius);
			}
			const float RingThickness = FMath::Clamp(AimLineThickness * 0.72f, 1.4f, 2.4f);
			DrawPoly(ShadowLayerId, RingPts, SoftShadowColor, RingThickness + 2.0f);
			DrawPoly(StrokeLayerId, RingPts, StrokeColor, RingThickness);
		}
		else if (CardAimDisplayData.bIsFirstPerson)
		{
			constexpr float DotRadius = 3.5f;
			constexpr int32 DotSegments = 16;
			TArray<FVector2D> DotPts;
			DotPts.Reserve(DotSegments + 1);
			for (int32 i = 0; i <= DotSegments; ++i)
			{
				const float Angle = (static_cast<float>(i) / static_cast<float>(DotSegments)) * 2.0f * PI;
				DotPts.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * DotRadius);
			}
			DrawPoly(ShadowLayerId, DotPts, SoftShadowColor, 3.2f);
			DrawPoly(StrokeLayerId, DotPts, StrokeColor, 1.6f);
		}
	}

	return StrokeLayerId;
}
