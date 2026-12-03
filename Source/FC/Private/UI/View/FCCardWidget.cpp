#include "UI/View/FCCardWidget.h"
#include "UI/ViewModel/FCCardViewModel.h"
#include "UI/View/FCHandWidget.h"
#include "Controller/Player/FCPlayerController.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "View/MVVMView.h"

UFCCardWidget::UFCCardWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, CardViewModel(nullptr)
{
	SetIsFocusable(true);
}

void UFCCardWidget::NativeConstruct()
{
	Super::NativeConstruct();

	ApplyDescriptionWrapping();
	ApplyCardVisuals();

	if (CardViewModel)
	{
		BindViewModelFieldNotifications(CardViewModel);

		if (UMVVMView* View = GetExtension<UMVVMView>())
		{
			if (!View->SetViewModel(TEXT("FCCardViewModel"), CardViewModel))
			{
				View->SetViewModelByClass(CardViewModel);
			}

			if (View->IsConstructed())
			{
				View->ExecuteViewModelBindings(TEXT("FCCardViewModel"));
			}
		}
	}
}

void UFCCardWidget::NativeDestruct()
{
	UnbindViewModelFieldNotifications();
	Super::NativeDestruct();
}

void UFCCardWidget::SynchronizeProperties()
{
	Super::SynchronizeProperties();

	ApplyDescriptionWrapping();
}

void UFCCardWidget::SetCardViewModel(UFCCardViewModel* InViewModel)
{
	UnbindViewModelFieldNotifications();
	CardViewModel = InViewModel;

	ApplyDescriptionWrapping();
	ApplyCardVisuals();
	BindViewModelFieldNotifications(CardViewModel);

	if (UMVVMView* View = GetExtension<UMVVMView>())
	{
		if (!View->SetViewModel(TEXT("FCCardViewModel"), InViewModel))
		{
			View->SetViewModelByClass(InViewModel);
		}

		if (View->IsConstructed())
		{
			View->ExecuteViewModelBindings(TEXT("FCCardViewModel"));
		}
	}

	if (CardViewModel && CardViewModel->bIsHeld)
	{
		SetIsHeldByHotKey(true);
	}
	else
	{
		bIsHeldByHotKey = false;
	}

	SetAimingVisualState(false, true);

	OnCardViewModelAssigned(InViewModel);
}

void UFCCardWidget::ApplyCardVisuals()
{
	if (!CardViewModel)
	{
		return;
	}

	if (Image_CardArt && !CardViewModel->CardIcon.IsNull())
	{
		Image_CardArt->SetBrushFromSoftTexture(CardViewModel->CardIcon, false);
	}

	if (Text_ManaCost)
	{
		Text_ManaCost->SetText(CardViewModel->GetFormattedManaCost());
		Text_ManaCost->SetColorAndOpacity(CardViewModel->GetManaCostTextColor());
	}

	if (Text_CardType)
	{
		Text_CardType->SetText(CardViewModel->GetFormattedCardType());
	}

	if (Img_CardTypeBg)
	{
		Img_CardTypeBg->SetColorAndOpacity(CardViewModel->GetCardTypeBadgeColor());
	}

	if (Text_Keywords)
	{
		Text_Keywords->SetText(CardViewModel->FormattedKeywords);
		Text_Keywords->SetVisibility(CardViewModel->GetKeywordsVisibility());
	}
}

void UFCCardWidget::BindViewModelFieldNotifications(UFCCardViewModel* InViewModel)
{
	if (!InViewModel)
	{
		return;
	}

	UnbindViewModelFieldNotifications();

	const auto BindField = [this, InViewModel](const UE::FieldNotification::FFieldId& FieldId)
	{
		if (FieldId.IsValid())
		{
			InViewModel->AddFieldValueChangedDelegate(
				FieldId,
				INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &UFCCardWidget::HandleViewModelFieldChanged));
		}
	};

	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::CardIcon);
	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::ManaCost);
	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::CardType);
	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::GetCanPlay);
	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::FormattedKeywords);
	BindField(UFCCardViewModel::FFieldNotificationClassDescriptor::bHasKeywords);

	BoundFieldNotifyViewModel = InViewModel;
}

void UFCCardWidget::UnbindViewModelFieldNotifications()
{
	if (UFCCardViewModel* PreviousVM = BoundFieldNotifyViewModel.Get())
	{
		PreviousVM->RemoveAllFieldValueChangedDelegates(this);
	}
	BoundFieldNotifyViewModel.Reset();
}

void UFCCardWidget::HandleViewModelFieldChanged(UObject* Object, UE::FieldNotification::FFieldId FieldId)
{
	ApplyCardVisuals();
}

void UFCCardWidget::ApplyDescriptionWrapping()
{
	if (Text_Description)
	{
		Text_Description->SetAutoWrapText(bAutoWrapDescription);
		if (bAutoWrapDescription && DescriptionWrapWidth > 0.0f)
		{
			Text_Description->SetWrapTextAt(DescriptionWrapWidth);
		}
	}

	if (Text_Keywords)
	{
		Text_Keywords->SetAutoWrapText(bAutoWrapDescription);
		if (bAutoWrapDescription && DescriptionWrapWidth > 0.0f)
		{
			Text_Keywords->SetWrapTextAt(DescriptionWrapWidth);
		}
	}
}

void UFCCardWidget::SetAutoWrapDescription(bool bInAutoWrap)
{
	bAutoWrapDescription = bInAutoWrap;
	ApplyDescriptionWrapping();
}

void UFCCardWidget::SetDescriptionWrapWidth(float InWrapWidth)
{
	DescriptionWrapWidth = InWrapWidth;
	ApplyDescriptionWrapping();
}

float UFCCardWidget::GetDescriptionWrapWidth() const
{
	if (DescriptionWrapWidth > 0.0f)
	{
		return DescriptionWrapWidth;
	}
	if (Text_Description)
	{
		return Text_Description->GetWrapTextAt();
	}
	return 0.0f;
}

bool UFCCardWidget::IsHeldByHotKey() const
{
	if (CardViewModel)
	{
		return CardViewModel->bIsHeld;
	}
	return bIsHeldByHotKey;
}

void UFCCardWidget::SetIsHeldByHotKey(bool bInHeld)
{
	bIsHeldByHotKey = bInHeld;
	if (CardViewModel)
	{
		CardViewModel->SetIsHeld(bInHeld);
	}

	if (bInHeld)
	{
		TargetAngle = 0.0f;
		TargetZOrder = 1000;
	}
}

void UFCCardWidget::SetAimingVisualState(bool bInIsAiming, bool bImmediate)
{
	const bool bStateChanged = (bIsAimingVisual != bInIsAiming);
	bIsAimingVisual = bInIsAiming;
	TargetCardOpacity = bIsAimingVisual ? FMath::Clamp(AimingRenderOpacity, 0.0f, 1.0f) : 1.0f;

	if (bImmediate || OpacityInterpSpeed <= 0.0f)
	{
		CurrentCardOpacity = TargetCardOpacity;
		SetRenderOpacity(CurrentCardOpacity);
	}

	if (bStateChanged)
	{
		OnCardAimingStateChanged(bIsAimingVisual);
	}
}

void UFCCardWidget::UpdateCardOpacity(float DeltaTime)
{
	if (FMath::IsNearlyEqual(CurrentCardOpacity, TargetCardOpacity, 0.005f))
	{
		if (CurrentCardOpacity != TargetCardOpacity)
		{
			CurrentCardOpacity = TargetCardOpacity;
			SetRenderOpacity(CurrentCardOpacity);
		}
		return;
	}

	if (OpacityInterpSpeed <= 0.0f || DeltaTime <= 0.0f)
	{
		CurrentCardOpacity = TargetCardOpacity;
	}
	else
	{
		CurrentCardOpacity = FMath::FInterpTo(CurrentCardOpacity, TargetCardOpacity, DeltaTime, OpacityInterpSpeed);
	}

	SetRenderOpacity(CurrentCardOpacity);
}

void UFCCardWidget::CancelDrag()
{
	if (!bIsDragging)
	{
		return;
	}

	const bool bWasMoved = bHasMovedDuringDrag;
	bIsDragging = false;
	bHasMovedDuringDrag = false;

	if (bWasMoved)
	{
		OnCardDragEnded.Broadcast(this, false);
	}
}

void UFCCardWidget::SetDisplayOnly(bool bInDisplayOnly)
{
	bDisplayOnly = bInDisplayOnly;
	if (bDisplayOnly)
	{
		CancelDrag();
		SetAimingVisualState(false, true);
	}
}

void UFCCardWidget::SetCardTargetTransform(
	const FVector2D& InTranslation,
	float InAngle,
	const FVector2D& InScale,
	const FVector2D& InPivot,
	int32 InZOrder,
	bool bImmediate)
{
	TargetTranslation = InTranslation;
	TargetAngle = InAngle;
	TargetScale = InScale;
	TargetPivot = InPivot;
	TargetZOrder = InZOrder;

	if (bImmediate)
	{
		CurrentTranslation = InTranslation;
		CurrentAngle = InAngle;
		CurrentScale = InScale;
		ApplyCurrentTransform();
	}
}

void UFCCardWidget::UpdateCardTransform(float DeltaTime, float InterpSpeed)
{
	if (CurrentTranslation.Equals(TargetTranslation, 0.05f) &&
		FMath::IsNearlyEqual(CurrentAngle, TargetAngle, 0.05f) &&
		CurrentScale.Equals(TargetScale, 0.001f))
	{
		return;
	}

	if (InterpSpeed <= 0.0f || DeltaTime <= 0.0f)
	{
		CurrentTranslation = TargetTranslation;
		CurrentAngle = TargetAngle;
		CurrentScale = TargetScale;
	}
	else
	{
		CurrentTranslation = FMath::Vector2DInterpTo(CurrentTranslation, TargetTranslation, DeltaTime, InterpSpeed);
		CurrentAngle = FMath::FInterpTo(CurrentAngle, TargetAngle, DeltaTime, InterpSpeed);
		CurrentScale = FMath::Vector2DInterpTo(CurrentScale, TargetScale, DeltaTime, InterpSpeed);
	}

	ApplyCurrentTransform();
}

void UFCCardWidget::ApplyCurrentTransform()
{
	SetRenderTranslation(CurrentTranslation);
	SetRenderTransformAngle(CurrentAngle);
	SetRenderScale(CurrentScale);
	SetRenderTransformPivot(TargetPivot);

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
	{
		CanvasSlot->SetZOrder(TargetZOrder);
	}
}

void UFCCardWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	if (CardViewModel)
	{
		CardViewModel->SetIsHovered(true);
	}

	OnCardHovered.Broadcast(this, true);
	OnCardHoverStateChanged(true);
}

void UFCCardWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);

	if (CardViewModel)
	{
		CardViewModel->SetIsHovered(false);
	}

	OnCardHovered.Broadcast(this, false);
	OnCardHoverStateChanged(false);
}

FReply UFCCardWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDisplayOnly)
	{
		return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (bIsHeldByHotKey)
		{
			if (APlayerController* PC = GetOwningPlayer())
			{
				if (AFCPlayerController* FCPC = Cast<AFCPlayerController>(PC))
				{
					FCPC->OnLeftMouseButtonPressed();
					return FReply::Handled();
				}
			}

			if (UFCHandWidget* HandWidget = GetTypedOuter<UFCHandWidget>())
			{
				HandWidget->PlayHeldCard();
				return FReply::Handled();
			}
		}

		bIsDragging = true;
		bHasMovedDuringDrag = false;
		DragStartScreenPos = InMouseEvent.GetScreenSpacePosition();
		DragStartCardTranslation = CurrentTranslation;

		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	else if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		if (bIsDragging)
		{
			CancelDrag();
			return FReply::Handled().ReleaseMouseCapture();
		}

		if (bIsHeldByHotKey)
		{
			if (APlayerController* PC = GetOwningPlayer())
			{
				if (AFCPlayerController* FCPC = Cast<AFCPlayerController>(PC))
				{
					FCPC->OnRightMouseButtonPressed();
					return FReply::Handled();
				}
			}

			if (UFCHandWidget* HandWidget = GetTypedOuter<UFCHandWidget>())
			{
				HandWidget->ClearHeldCard();
				return FReply::Handled();
			}
		}
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UFCCardWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDisplayOnly)
	{
		return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
	}

	if (bIsDragging && HasMouseCapture())
	{
		const FVector2D CurrentScreenPos = InMouseEvent.GetScreenSpacePosition();
		const float DragDistance = FVector2D::Distance(CurrentScreenPos, DragStartScreenPos);
		if (!bHasMovedDuringDrag)
		{
			if (DragDistance <= 3.0f)
			{
				return FReply::Handled();
			}

			bHasMovedDuringDrag = true;
			TargetAngle = 0.0f;
			CurrentAngle = 0.0f;
			TargetZOrder = 1000;
			ApplyCurrentTransform();
			OnCardDragStarted.Broadcast(this);
		}

		const FVector2D StartLocalPos = InGeometry.AbsoluteToLocal(DragStartScreenPos);
		const FVector2D CurrentLocalPos = InGeometry.AbsoluteToLocal(CurrentScreenPos);
		const FVector2D LocalDelta = CurrentLocalPos - StartLocalPos;

		CurrentTranslation = DragStartCardTranslation + LocalDelta;
		TargetTranslation = CurrentTranslation;
		CurrentAngle = 0.0f;
		TargetAngle = 0.0f;
		TargetZOrder = 1000;

		ApplyCurrentTransform();

		OnCardDragged.Broadcast(this, CurrentTranslation);
		return FReply::Handled();
	}

	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

FReply UFCCardWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bDisplayOnly)
	{
		return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
	}

	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && bIsDragging)
	{
		bIsDragging = false;
		const bool bWasDragged = bHasMovedDuringDrag;
		bHasMovedDuringDrag = false;

		if (bWasDragged)
		{
			OnCardDragEnded.Broadcast(this, true);
		}
		else
		{
			OnCardClicked.Broadcast(this);
		}

		return FReply::Handled().ReleaseMouseCapture();
	}

	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UFCCardWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);

	CancelDrag();
}
