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

	const int32 AimLayerId = BaseLayerId + 1;
	const FLinearColor ActiveColor = CardAimDisplayData.bHasLockedTarget
		? AimLockedColor
		: (CardAimDisplayData.bIsAligned ? AimAlignedColor : AimLineColor);

	auto DrawSegment = [&](const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2D> Pts;
		Pts.Add(A);
		Pts.Add(B);
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			AimLayerId,
			AllottedGeometry.ToPaintGeometry(),
			Pts,
			ESlateDrawEffect::None,
			Color,
			true,
			Thickness);
	};

	// 1. Third-person trajectory dashed line + directional arrowhead along character's actual facing
	if (!CardAimDisplayData.bIsFirstPerson && CardAimDisplayData.bOriginOnScreen && CardAimDisplayData.bForwardEndOnScreen)
	{
		const FVector2D Start = CardAimDisplayData.AimOriginWidgetPos;
		const FVector2D End = CardAimDisplayData.ForwardEndWidgetPos;
		const FVector2D Delta = End - Start;
		const float TotalLen = Delta.Size();

		if (TotalLen > 6.0f)
		{
			const FVector2D Dir = Delta / TotalLen;
			const float Step = FMath::Max(6.0f, AimDashLength + AimDashGap);
			for (float Dist = 0.0f; Dist < TotalLen; Dist += Step)
			{
				const float SegEnd = FMath::Min(Dist + AimDashLength, TotalLen);
				DrawSegment(Start + Dir * Dist, Start + Dir * SegEnd, ActiveColor, AimLineThickness);
			}

			// Directional chevron arrowhead at trajectory end
			const FVector2D Perp(-Dir.Y, Dir.X);
			const float ArrowLen = 12.0f;
			const float ArrowHalfWidth = 6.5f;
			const FVector2D ArrowBase = End - Dir * ArrowLen;
			DrawSegment(ArrowBase + Perp * ArrowHalfWidth, End, ActiveColor, AimLineThickness);
			DrawSegment(ArrowBase - Perp * ArrowHalfWidth, End, ActiveColor, AimLineThickness);
		}
	}

	// 2. Target / cursor reticle (skipped if a custom AimReticleWidget is bound in WBP_HUD)
	if (!AimReticleWidget && CardAimDisplayData.bTargetOnScreen)
	{
		const FVector2D Center = CardAimDisplayData.TargetWidgetPos;
		if (CardAimDisplayData.bHasLockedTarget)
		{
			// Four corner lock-on brackets
			const float Half = AimLockBracketSize;
			const float Arm = AimLockBracketSize * 0.42f;
			const float Thickness = AimLineThickness + 0.5f;

			// Top-Left
			DrawSegment(Center + FVector2D(-Half, -Half + Arm), Center + FVector2D(-Half, -Half), ActiveColor, Thickness);
			DrawSegment(Center + FVector2D(-Half, -Half), Center + FVector2D(-Half + Arm, -Half), ActiveColor, Thickness);
			// Top-Right
			DrawSegment(Center + FVector2D(Half - Arm, -Half), Center + FVector2D(Half, -Half), ActiveColor, Thickness);
			DrawSegment(Center + FVector2D(Half, -Half), Center + FVector2D(Half, -Half + Arm), ActiveColor, Thickness);
			// Bottom-Left
			DrawSegment(Center + FVector2D(-Half, Half - Arm), Center + FVector2D(-Half, Half), ActiveColor, Thickness);
			DrawSegment(Center + FVector2D(-Half, Half), Center + FVector2D(-Half + Arm, Half), ActiveColor, Thickness);
			// Bottom-Right
			DrawSegment(Center + FVector2D(Half - Arm, Half), Center + FVector2D(Half, Half), ActiveColor, Thickness);
			DrawSegment(Center + FVector2D(Half, Half), Center + FVector2D(Half, Half - Arm), ActiveColor, Thickness);

			// Center cross dot
			DrawSegment(Center + FVector2D(-4.0f, 0.0f), Center + FVector2D(4.0f, 0.0f), ActiveColor, AimLineThickness);
			DrawSegment(Center + FVector2D(0.0f, -4.0f), Center + FVector2D(0.0f, 4.0f), ActiveColor, AimLineThickness);
		}
		else
		{
			// Free-aim crosshair ring + 4 ticks
			constexpr int32 RingSegments = 16;
			TArray<FVector2D> RingPts;
			RingPts.Reserve(RingSegments + 1);
			for (int32 i = 0; i <= RingSegments; ++i)
			{
				const float Angle = (static_cast<float>(i) / static_cast<float>(RingSegments)) * 2.0f * PI;
				RingPts.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * AimReticleRadius);
			}
			FSlateDrawElement::MakeLines(
				OutDrawElements,
				AimLayerId,
				AllottedGeometry.ToPaintGeometry(),
				RingPts,
				ESlateDrawEffect::None,
				ActiveColor,
				true,
				AimLineThickness);

			const float TickInner = AimReticleRadius * 0.65f;
			const float TickOuter = AimReticleRadius * 1.35f;
			DrawSegment(Center + FVector2D(-TickOuter, 0.0f), Center + FVector2D(-TickInner, 0.0f), ActiveColor, AimLineThickness);
			DrawSegment(Center + FVector2D(TickInner, 0.0f), Center + FVector2D(TickOuter, 0.0f), ActiveColor, AimLineThickness);
			DrawSegment(Center + FVector2D(0.0f, -TickOuter), Center + FVector2D(0.0f, -TickInner), ActiveColor, AimLineThickness);
			DrawSegment(Center + FVector2D(0.0f, TickInner), Center + FVector2D(0.0f, TickOuter), ActiveColor, AimLineThickness);
		}
	}

	return AimLayerId;
}
