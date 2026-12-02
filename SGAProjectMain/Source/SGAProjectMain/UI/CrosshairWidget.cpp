// Fill out your copyright notice in the Description page of Project Settings.


#include "CrosshairWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"

void UCrosshairWidget::SetAimDisplay(APlayerController* PlayerController, const FTransform& Muzzle,
	const FVector& HitPoint, float SpreadDegrees, bool bDrawMuzzlePoint)
{
	FVector2D Center;
	bHasMuzzlePoint = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PlayerController, HitPoint, Center, false);
	bShowMuzzlePoint = bDrawMuzzlePoint;
	SpreadExtent = FVector2D::ZeroVector;
	if (bHasMuzzlePoint)
	{
		MuzzlePoint = Center;
		// Project the same cone used by FireShot at the distance of the muzzle trace.
		const double Radius = FVector::Distance(HitPoint, Muzzle.GetLocation())
			* FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(SpreadDegrees, 0.f, 89.f)));
		if (Radius > UE_SMALL_NUMBER)
		{
			FVector2D Side;
			FVector2D Top;
			if (UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
				PlayerController, HitPoint + Muzzle.GetRotation().GetRightVector() * Radius, Side, false)
				&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
					PlayerController, HitPoint + Muzzle.GetRotation().GetUpVector() * Radius, Top, false))
			{
				const FVector2D RightOffset = Side - Center;
				const FVector2D UpOffset = Top - Center;
				SpreadExtent = FVector2D(FVector2D(RightOffset.X, UpOffset.X).Size(),
					FVector2D(RightOffset.Y, UpOffset.Y).Size());
			}
		}
	}
	if (const TSharedPtr<SWidget> Widget = GetCachedWidget())
	{
		Widget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

int32 UCrosshairWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& CullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const
{
	if (bHasMuzzlePoint)
	{
		const FGeometry ViewportGeometry = UWidgetLayoutLibrary::GetViewportWidgetGeometry(GetWorld());
		const FVector2D Center = AllottedGeometry.AbsoluteToLocal(ViewportGeometry.LocalToAbsolute(MuzzlePoint));
		const auto DrawLine = [&](const FVector2D& Start, const FVector2D& End)
		{
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2D>{Center + Start, Center + End}, ESlateDrawEffect::None,
				FLinearColor(1.f, 1.f, 1.f, 0.85f), true, 1.5f);
		};

		if (bShowMuzzlePoint)
		{
			DrawLine(FVector2D(-1.5, 0), FVector2D(1.5, 0));
		}
		// A fixed gap keeps the closed reticle visible. The projected spread adds to that gap.
		const double X = SpreadExtent.X + 7.0;
		const double Y = SpreadExtent.Y + 7.0;
		DrawLine(FVector2D(-X - 5.0, 0), FVector2D(-X, 0));
		DrawLine(FVector2D(X, 0), FVector2D(X + 5.0, 0));
		DrawLine(FVector2D(0, -Y - 5.0), FVector2D(0, -Y));
		DrawLine(FVector2D(0, Y), FVector2D(0, Y + 5.0));
		++LayerId;
	}
	return Super::NativePaint(Args, AllottedGeometry, CullingRect, OutDrawElements, LayerId, WidgetStyle, bParentEnabled);
}

void UCrosshairWidget::ShowHitMarker(EHitOutcome hitOutcome)
{
	UTexture2D* icon = _fullDmgIcon;
	FVector2D offset = FVector2D::ZeroVector;

	if (hitOutcome == EHitOutcome::Penetrate)
		icon = _weakDmgIcon;

	if (hitOutcome == EHitOutcome::Ricochet)
	{
		icon = _ricochetIcon;
		offset = _ricochetOffset;
	}

	if (UCanvasPanelSlot* slot = Cast<UCanvasPanelSlot>(_hitMarker->Slot))
		slot->SetPosition(offset);
	_hitMarker->SetBrushFromTexture(icon);
	_hitMarker->SetVisibility(ESlateVisibility::Visible);

	GetWorld()->GetTimerManager().ClearTimer(_hitMarkerTimerHandle);
	GetWorld()->GetTimerManager().SetTimer(_hitMarkerTimerHandle, [this]()
		{
			_hitMarker->SetVisibility(ESlateVisibility::Hidden);
		}, 0.25f, false);

}