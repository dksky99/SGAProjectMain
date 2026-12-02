// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "../Data/GunDataTable.h"
#include "CrosshairWidget.generated.h"

class APlayerController;

/**
 * 
 */
UCLASS()
class SGAPROJECTMAIN_API UCrosshairWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowHitMarker(EHitOutcome hitOutcome);
	void SetAimDisplay(APlayerController* PlayerController, const FTransform& Muzzle,
		const FVector& HitPoint, float SpreadDegrees, bool bDrawMuzzlePoint);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& CullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& WidgetStyle, bool bParentEnabled) const override;

	UPROPERTY(meta = (BindWidget))
	class UImage* _hitMarker;

	UPROPERTY(EditAnywhere, Category = "Game/Icon")
	class UTexture2D* _fullDmgIcon;
	UPROPERTY(EditAnywhere, Category = "Game/Icon")
	class UTexture2D* _weakDmgIcon;
	UPROPERTY(EditAnywhere, Category = "Game/Icon")
	class UTexture2D* _ricochetIcon;

	UPROPERTY(EditAnywhere, Category = "Game/Icon")
	FVector2D _ricochetOffset;

	FTimerHandle _hitMarkerTimerHandle;

private:
	FVector2D MuzzlePoint = FVector2D::ZeroVector;
	FVector2D SpreadExtent = FVector2D::ZeroVector;
	bool bHasMuzzlePoint = false;
	bool bShowMuzzlePoint = false;
};
