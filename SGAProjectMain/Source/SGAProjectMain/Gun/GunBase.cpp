// Fill out your copyright notice in the Description page of Project Settings.


#include "GunBase.h"
#include "Perception/AISense_Hearing.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"

#include "Engine/DamageEvents.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "../UI/ImpactMarker.h"
#include "../UI/CrosshairWidget.h"
#include "Blueprint/UserWidget.h"

#include "Component/GunFireComponent.h"
#include "Component/GunAmmoComponent.h"
#include "Component/GunEffectComponent.h"
#include "Component/Damage/GunDamageComponent.h"
#include "Component/Attachment/GunAttachmentComponent.h"
#include "Component/Attachment/GunTacticalLightComponent.h"
#include "Component/Attachment/GunScopeComponent.h"

#include "../CGameInstance.h"

#include "../Character/HellDiver/HellDiver.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"

#include "../Interface/HelldiverAnimInterface.h"

#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

#include "../SGAProjectMain.h"

namespace
{
	constexpr float BloomPerShot = 0.22f;
	constexpr float MaxBloom = 1.2f;
	constexpr float BloomRecoverySpeed = 4.f;
	constexpr float VisibleBloomThreshold = 0.035f;
	constexpr float AimBloomScale = 0.25f;
}

// Sets default values
AGunBase::AGunBase()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;

	_gunMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("GunMesh"));
	_gunMesh->SetCollisionProfileName("PhysicsActor");
	_gunMesh->SetGenerateOverlapEvents(true);
	_gunMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	RootComponent = _gunMesh;

	static ConstructorHelpers::FObjectFinder<USoundBase> DefaultGunshot(
		TEXT("/Game/Starter/FPWeapon/Audio/FirstPersonTemplateWeaponFire02"));
	static ConstructorHelpers::FObjectFinder<USoundAttenuation> DefaultGunshotAttenuation(
		TEXT("/Game/Assets/Lyra/Audio/AttenuationPresets/ATT_Default"));
	GunshotSound = DefaultGunshot.Object;
	GunshotSoundAttenuation = DefaultGunshotAttenuation.Object;

	_interactionMark->SetupAttachment(RootComponent);

	if (_mesh)  // AItemBase의 StaticMesh 삭제
	{ 
		_mesh->DestroyComponent();
		_mesh->SetHiddenInGame(true);
	}
}

// Called when the game starts or when spawned
void AGunBase::BeginPlay()
{
	Super::BeginPlay();

	auto gameInstance = Cast<UCGameInstance>(GetWorld()->GetGameInstance());
	if (gameInstance)
	{
		const auto data = gameInstance->GetGunDataFromTable(_gunID);
		SetGunData(data);
	}

	_interactableInfo._interactionText = _gunData._name;
	_interactableInfo._type = EInteractableIconType::Gun;

	InitializeMark();

	if (_gunData._crosshairClass)
	{
		_crosshair = CreateWidget<UCrosshairWidget>(GetWorld(), _gunData._crosshairClass);

		if (_crosshair)
		{
			_crosshair->AddToViewport();
			_crosshair->SetVisibility(ESlateVisibility::Hidden);
		}
	}
}

void AGunBase::SetGunComponent()
{
	_fireComp = NewObject<UGunFireComponent>(this, _gunData._fireComponentClass, TEXT("FireComponent"));
	_fireComp->RegisterComponent();
	_fireComp->_fireEvent.AddUObject(this, &AGunBase::Fire);
	_ammoComp = NewObject<UGunAmmoComponent>(this, _gunData._ammoComponentClass, TEXT("AmmoComponent"));
	_ammoComp->RegisterComponent();
	_damageComp = NewObject<UGunDamageComponent>(this, _gunData._damageComponentClass, TEXT("DamageComponent"));
	_damageComp->RegisterComponent();
	_effectComp = NewObject<UGunEffectComponent>(this, UGunEffectComponent::StaticClass(), TEXT("EffectComponent"));
	_effectComp->RegisterComponent();

	for (auto attachCompClass : _gunData._attachmentComponentClasses)
	{
		auto attachComp = NewObject<UGunAttachmentComponent>(this, attachCompClass);
		attachComp->RegisterComponent();
		_attachmentComps.AddUnique(attachComp);
	}

	if (auto* lightComp = FindComponentByClass<UGunTacticalLightComponent>())
		_lightComp = lightComp;
	if (auto* scopeComp = FindComponentByClass<UGunScopeComponent>())
		_scopeComp = scopeComp;
}

// Called every frame
void AGunBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	RecoverRecoil(DeltaTime);
	if (!_isActive || !_owner) return;

	// The current spread drives both the next shot and the on-screen brackets.
	ShotSpreadBloom *= FMath::Exp(-BloomRecoverySpeed * DeltaTime);
	const bool bAiming = _owner->GetStateComponent()->IsAiming();
	APlayerController* PlayerController = Cast<APlayerController>(_owner->GetController());
	const bool bShowReticle = _crosshair && PlayerController && PlayerController->IsLocalController()
		&& (bAiming || ShotSpreadBloom > VisibleBloomThreshold);
	if (_crosshair)
	{
		const ESlateVisibility Visibility = bShowReticle ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden;
		if (_crosshair->GetVisibility() != Visibility)
		{
			_crosshair->SetVisibility(Visibility);
		}
	}
	if (!bAiming && !bShowReticle) return;

	// One unscattered trace gives attachments, the world marker and the reticle a common center.
	const FHitResult HitResult = GetHitResult(ECC_Visibility, false);
	const FVector HitPoint = HitResult.bBlockingHit ? HitResult.ImpactPoint : HitResult.TraceEnd;
	if (bAiming)
	{
		for (auto attachComp : _attachmentComps)
			attachComp->UpdateAttachment(_gunMesh, HitPoint);

		if (!IsValid(_marker) && _gunData._impactMarkerClass)
			_marker = GetWorld()->SpawnActor<AImpactMarker>(_gunData._impactMarkerClass, HitPoint, FRotator::ZeroRotator);
		else if (IsValid(_marker))
			_marker->SetActorLocation(HitPoint);
	}

	if (bShowReticle)
	{
		_crosshair->SetAimDisplay(PlayerController, GetMuzzleTrans(), HitPoint,
			GetSpreadHalfAngle(bAiming), !bAiming || !IsValid(_marker) || _marker->IsHidden());
	}
}

bool AGunBase::CanFire()
{
	if (!_owner)
		return false;
	if (_owner->GetStateComponent()->IsReloading())
		return false;
	if (!_ammoComp->CanFire())
		return false;
	return true;
}

void AGunBase::StartFire()
{
	if (!CanFire()) return;

	_fireComp->StartFire();
}

void AGunBase::Fire()
{
	const FVector MuzzleLocation = GetMuzzleLoc();
	_damageComp->FireShot(MuzzleLocation, GetMuzzleRot(), _owner->GetStateComponent()->IsAiming());
	// Accumulate after firing so the spread already on screen applies to this round.
	ShotSpreadBloom = FMath::Min(ShotSpreadBloom + BloomPerShot, MaxBloom);
	if (HasAuthority() && GetWorld()->IsGameWorld() && GunshotHearingLoudness > 0.f)
	{
		// Hearing scales both its listener range and the reported source range by loudness.
		UAISense_Hearing::ReportNoiseEvent(this, MuzzleLocation, GunshotHearingLoudness, _owner,
			GunshotHearingMaxDistance / GunshotHearingLoudness, TEXT("Gunshot"));
	}
	if (GunshotSound && GetWorld()->IsGameWorld() && GetNetMode() != NM_DedicatedServer)
	{
		UGameplayStatics::PlaySoundAtLocation(this, GunshotSound, MuzzleLocation,
			1.f, FMath::FRandRange(.97f, 1.03f), 0.f, GunshotSoundAttenuation);
	}
	
	ApplyFireRecoil(); // 반동 계산

	_ammoComp->ConsumeAmmo();

	_effectComp->PlayFireEffect();
}

void AGunBase::StopFire()
{
	_fireComp->StopFire();
}

void AGunBase::StartAiming()
{
	if (_owner->GetStateComponent()->IsReloading())
		return;

	_owner->GetStateComponent()->SetAiming(true);

	if (_marker)
		_marker->SetActorHiddenInGame(false);
	if (_crosshair)
		_crosshair->SetVisibility(ESlateVisibility::Visible);

	for (auto attachComp : _attachmentComps)
		attachComp->OnAimChanged(true);
}

void AGunBase::StopAiming()
{
	if (!_owner) return;
	_owner->GetStateComponent()->SetAiming(false);

	if (_marker)
		_marker->SetActorHiddenInGame(true);
	if (_crosshair)
		_crosshair->SetVisibility(ESlateVisibility::Hidden);

	for (auto attachComp : _attachmentComps)
		attachComp->OnAimChanged(false);
}

void AGunBase::InitializeGun()
{
	if (AHellDiver* owner = Cast<AHellDiver>(GetOwner()))
	{
		SetOwner(owner);
		_owner = owner;
		//AttachToHand();
		UE_LOG(LogTemp, Log, TEXT("Initialize Gun"));
	}

	DeactivateGun();
}

void AGunBase::ActivateGun()
{
	_isActive = true;
	SetActorHiddenInGame(false);

	_recoilToRecover = FRotator::ZeroRotator;
	ShotSpreadBloom = 0.f;

	for (auto attachComp : _attachmentComps)
		attachComp->ActivateAttachment(true);

	_ammoComp->BroadcastAmmoAndSpareChanged(); // TODO) 여기서 해주는 것이 맞는가?
}

void AGunBase::DeactivateGun()
{
	StopFire();
	StopAiming();

	_isActive = false;

	if (_marker)
		_marker->SetActorHiddenInGame(true);
	if (_crosshair)
		_crosshair->SetVisibility(ESlateVisibility::Hidden);

	for (auto attachComp : _attachmentComps)
		attachComp->ActivateAttachment(false);
}
void AGunBase::AttachToHand() 
{ 
	if (_owner) 
	{ 
		if (USkeletalMeshComponent* characterMesh = _owner->GetMesh()) 
		{ 
			if (_gunMesh) 
			{ 
				_gunMesh->SetSimulatePhysics(false); 
				_gunMesh->SetEnableGravity(false);   
				_gunMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			} 

			DetachRootComponentFromParent(); 

			AttachToComponent(characterMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("cc_weaponbone_r_socket")); 
			if (_gunMesh) 
			{ 
				

				CalculateMuzzleToHand_R();
			} 
		} 
	} 
} 

void AGunBase::CalculateMuzzleToHand_R()
{
	// 1. 소유자(캐릭터)와 무기 메쉬가 모두 정상적으로 존재하는지 확인합니다.
	if (_owner && _gunMesh)
	{
		if (USkeletalMeshComponent* CharacterMesh = _owner->GetMesh())
		{
			// 1. 캐릭터 메쉬 내에서 hand_r과 WeaponSocket의 순수 뼈대 좌표를 구합니다. (월드 X, 컴포넌트 기준 O)
			FTransform HandCompTx = CharacterMesh->GetSocketTransform(TEXT("hand_r"), RTS_Component);
			FTransform WeaponSocketCompTx = CharacterMesh->GetSocketTransform(TEXT("cc_weaponbone_r_socket"), RTS_Component);

			// 2. hand_r을 기준으로 WeaponSocket이 어디 있는지 '로컬 오프셋'을 구합니다.
			FTransform SocketRelativeToHand = WeaponSocketCompTx.GetRelativeTransform(HandCompTx);

			// 3. 총기 메쉬 내에서 루트(0,0,0)를 기준으로 Muzzle이 어디 있는지 '로컬 오프셋'을 구합니다.
			// (총기는 루트 자체가 기준이므로, RTS_Component를 쓰면 그것이 곧 루트 기준 오프셋입니다)
			FTransform MuzzleRelativeToGunRoot = _gunMesh->GetSocketTransform(TEXT("Muzzle"), RTS_Component);

			// 4. 대망의 합성! (Muzzle 공간 -> Gun 공간 -> Hand 공간)
			// 언리얼에서 트랜스폼 곱셈(A * B)은 'B의 공간 위에 A를 얹는다'는 뜻입니다.
			FTransform FinalHandToMuzzleOffset = MuzzleRelativeToGunRoot * SocketRelativeToHand;
			//  스케일 오염을 원천 차단합니다! 
			FinalHandToMuzzleOffset.SetScale3D(FVector(1.0f, 1.0f, 1.0f));

			// 5. 애님 인스턴스에 전달!
			if (UAnimInstance* animInst = CharacterMesh->GetAnimInstance())
			{
				if (IHelldiverAnimInterface* MyAnim = Cast<IHelldiverAnimInterface>(animInst))
				{
					MyAnim->SetWeaponOffset(FinalHandToMuzzleOffset, true);
				}
			}
		}
	}
}


void AGunBase::Reload()
{
	if (!_ammoComp->CanReload())
		return;

	StopAiming();
	StopFire();

	_ammoComp->Reload();
}

void AGunBase::OnReloadSectionEnded()
{
	_ammoComp->OnReloadSectionEnded();
}

void AGunBase::CancelReload()
{
	_ammoComp->CancelReload();
}

void AGunBase::RefillMag()
{
	_ammoComp->RefillSpare();
}

void AGunBase::RecoverRecoil(float DeltaTime)
{
	if (!_owner) return;

	APlayerController* playerController = Cast<APlayerController>(_owner->GetController());
	if (playerController)
	{
		float recoverPitch = FMath::FInterpTo(_recoilToRecover.Pitch, 0.f, DeltaTime, _recoilRecoverSpeed);
		float recoverYaw = FMath::FInterpTo(_recoilToRecover.Yaw, 0.f, DeltaTime, _recoilRecoverSpeed);

		// 변화량을 반대로 되돌림
		//playerController->AddPitchInput(_recoilToRecover.Pitch - recoverPitch);
		//playerController->AddYawInput(recoverYaw - _recoilToRecover.Yaw);

		_recoilToRecover.Pitch = recoverPitch;
		_recoilToRecover.Yaw = recoverYaw;
	}
}

void AGunBase::ApplyFireRecoil()
{
	float recoilMultiplier = GetRecoilMultiplier();

	// 수직 반동
	float vertical = FMath::RandRange(0.9f, 1.1f) * _gunData._verticalRecoil / _verticalRecoilDamp;
	// 수평 반동
	float horizontal = FMath::RandRange(-1.f, 1.f) * _gunData._horizontalRecoil / _horizontalRecoilDamp;

	APlayerController* playerController = Cast<APlayerController>(_owner->GetController());
	if (playerController)
	{
		//playerController->AddPitchInput(-vertical * recoilMultiplier);
		//playerController->AddYawInput(horizontal * recoilMultiplier);

		// 카메라 복구용
		_recoilToRecover.Pitch += vertical * recoilMultiplier;
		_recoilToRecover.Yaw += horizontal * recoilMultiplier;
	}
}

float AGunBase::GetRecoilMultiplier()
{
	float base = 1.f;

	if (_owner)
	{
		FVector velocity = _owner->GetVelocity();

		// 움직이고 있지 않다면
		if (velocity.SizeSquared() < FMath::Square(10.f))
		{
			switch (_owner->GetStateComponent()->GetCharacterState())
			{
			case ECharacterState::Standing:
				base = 0.8f;
				break;
			case ECharacterState::Crouching:
				base = 0.6f;
				break;
			case ECharacterState::Proning:
				base = 0.4f;
				break;
			}
		}
		// 움직이고 있다면
		else
		{
			switch (_owner->GetStateComponent()->GetCharacterState())
			{
			case ECharacterState::Standing:
				base = 1.5f;
				break;
			case ECharacterState::Crouching:
				base = 1.f;
				break;
			}
		}
	}
	return base;
}


float AGunBase::GetSpreadHalfAngle(bool bAiming) const
{
	return bAiming ? ShotSpreadBloom * AimBloomScale : FMath::Max(0.f, _gunData._shakeAmount) + ShotSpreadBloom;
}

FHitResult AGunBase::GetHitResult(ECollisionChannel TraceChannel, bool bIncludeSpread)
{
	// 총구 위치에서 총구가 향하는 방향으로 발사
	FVector muzzleLocation = _gunMesh->GetSocketLocation(TEXT("Muzzle"));
	FVector fireDirection = _gunMesh->GetSocketRotation(TEXT("Muzzle")).Vector();

	// 조준하고 있지 않을 경우 탄퍼짐
	if (bIncludeSpread && !_owner->GetStateComponent()->IsAiming())
	{
		fireDirection = FMath::VRandCone(fireDirection, FMath::DegreesToRadians(_gunData._shakeAmount));
	}

	FVector end = muzzleLocation + fireDirection * 10000.f;

	FHitResult hitResult;
	GetWorld()->LineTraceSingleByChannel(
		hitResult,
		muzzleLocation,
		end,
		TraceChannel);

	//FVector hitPoint = hitResult.bBlockingHit ? hitResult.ImpactPoint : hitResult.TraceEnd;
	//DrawDebugLine(GetWorld(), hitResult.TraceStart, hitPoint, FColor::Yellow, false, 1.0f);

	return hitResult;
}

void AGunBase::ChangeFireMode()
{
	_fireComp->ChangeFireMode();
}

void AGunBase::ChangeTacticalLightMode()
{
	if (!_lightComp) return;

	_lightComp->ChangeTacticalLightMode(_owner->GetStateComponent()->IsAiming());
}

void AGunBase::ChangeScopeMode()
{
	if (!_scopeComp) return;

	_scopeComp->ChangeScopeMode();
}

FGunModes AGunBase::GetGunModes()
{
	FGunModes gunModes;
	if (_fireComp)
		gunModes._fireModes = _fireComp->GetFireModes();
	if (_lightComp)
		gunModes._lightModes = _lightComp->GetLightModes();
	if (_scopeComp)
		gunModes._scopeModes = _scopeComp->GetScopeModes();
	return gunModes;
}

void AGunBase::PickupItem(AHellDiver* player)
{
	player->PickupGun(this);

	Super::PickupItem(_owner);
}

int32 AGunBase::GetGunSlotIndex()
{
	if (_gunData._slotType == EGunSlotType::Primary)
		return 0;
	else if (_gunData._slotType == EGunSlotType::Secondary)
		return 1;
	else if (_gunData._slotType == EGunSlotType::Support)
		return 2;
	else
		return -1; // 유효하지 않음
}

void AGunBase::SetGunData(const FGunData& gunData)
{
	_gunData = gunData;
	SetGunComponent();
	_fireComp->SetFireModeData(_gunData._fireModes);
	_ammoComp->SetAmmoData(gunData);
	_damageComp->SetDamageData(gunData);
	_effectComp->InitializeEffect(_gunMesh);
	for (auto attachComp : _attachmentComps)
		attachComp->InitializeAttachment(_gunMesh);
}

int32 AGunBase::GetCurAmmo()
{
	return _ammoComp->GetCurAmmo();
}

EFireMode AGunBase::GetCurFireMode()
{
	return _fireComp->GetCurFireMode();
}

ETacticalLightMode AGunBase::GetCurLightMode()
{
	if (_lightComp)
		return _lightComp->GetCurLightMode();
	else 
		return ETacticalLightMode::LightOff;
}

int32 AGunBase::GetCurScopeMode()
{
	if (_scopeComp)
		return _scopeComp->GetCurScopeMode();
	else 
		return 0;
}

FTransform AGunBase::GetMuzzleTrans()
{
	return  _gunMesh->GetSocketTransform(TEXT("Muzzle"),RTS_World);
}

FVector AGunBase::GetMuzzleLoc()
{
	return _gunMesh->GetSocketLocation(TEXT("Muzzle"));;
}

FRotator AGunBase::GetMuzzleRot()
{
	return _gunMesh->GetSocketRotation(TEXT("Muzzle"));
}

FTransform AGunBase::GetMuzzleRelate()
{
	return  _gunMesh->GetSocketTransform(TEXT("Muzzle"), RTS_Component);
}

FTransform AGunBase::GetLeftHandleTrans()
{
	if(_gunMesh==nullptr)
		return GetActorTransform();
	if(_gunMesh->DoesSocketExist(TEXT("LeftGrip")))
		return _gunMesh->GetSocketTransform(TEXT("LeftGrip"),RTS_World);
	return _gunMesh->GetComponentTransform();
}

void AGunBase::ShowHitMarker(EHitOutcome hitOutcome)
{
	if (_crosshair)
		_crosshair->ShowHitMarker(hitOutcome);
}

