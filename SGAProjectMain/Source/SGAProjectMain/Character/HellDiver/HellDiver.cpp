// Fill out your copyright notice in the Description page of Project Settings.


#include "HellDiver.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "GameFramework/Character.h" // ¿Ã∞‘ « ø‰«‘
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"
#include "HellDiverStateComponent.h"
#include "HellDiverStatComponent.h"
#include "HellDiverInvenComponent.h"
#include "HellDiverAnimInstance.h"
#include "HelldiverReinforceManager.h"
#include "PakourComponent.h"


#include "MotionWarpingComponent.h"
#include <Kismet/GameplayStaticsTypes.h>
#include <Kismet/GameplayStatics.h>
#include "Components/SplineMeshComponent.h"
#include "Components/SplineComponent.h"
#include "../../Object/Explosive/Grenade/TimedGrenadeBase.h"
#include "../../Object/Stratagem/Stratagem.h"
#include "../../StratagemComponent.h"

#include "../StimPackComponent.h"

#include "../../Data/UnitAttackDataAsset.h"
#include "../../Data/CollisionCameraDataAsset.h"
#include "../../CGameInstance.h"

#include "../../Gun/GunBase.h"
#include "../../Object/Item/Backpack.h"
#include "../../Object/Item/ReloadBackpack.h"
#include "../../Object/Item/SampleResources.h"

#include "../../MainGameMode.h"

AHellDiver::AHellDiver(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UHellDiverStatComponent>(StatComponentName))
{
    GetCharacterMovement()->JumpZVelocity = 500.0f;

    static ConstructorHelpers::FObjectFinder<USoundBase> DefaultFootstep(
        TEXT("/Game/Assets/Lyra/Audio/SoundWaves/Foley/SFX_Footstep_BaseLayer_01"));
    static ConstructorHelpers::FObjectFinder<USoundBase> DefaultLanding(
        TEXT("/Game/Assets/Lyra/Audio/Sounds/Footsteps/Lyra_Plyr_Land_Generic_01"));
    static ConstructorHelpers::FObjectFinder<USoundAttenuation> DefaultMovementAttenuation(
        TEXT("/Game/Assets/Lyra/Audio/AttenuationPresets/ATT_Footstep_PC"));
    FootstepSound = DefaultFootstep.Object;
    LandingSound = DefaultLanding.Object;
    MovementSoundAttenuation = DefaultMovementAttenuation.Object;

    _statComp= Cast<UHellDiverStatComponent>(Super::_statComponent);
    _stateComponent = CreateDefaultSubobject<UHellDiverStateComponent>("State");
    Super::_stateComp = _stateComponent;
    _stimPackComponent = CreateDefaultSubobject<UStimPackComponent>("StimPack");

    _stratagemComponent = CreateDefaultSubobject<UStratagemComponent>(TEXT("StratagemComponent"));

	_trajectorySpline = CreateDefaultSubobject<USplineComponent>(TEXT("ThrowSpline"));
    _trajectorySpline->SetupAttachment(GetMesh()); // ∂«¥¬ RootComponent

    _pakourComponent = CreateDefaultSubobject<UPakourComponent>(TEXT("PakourComponent"));
    _motionWarpComponent = CreateDefaultSubobject<UMotionWarpingComponent>(TEXT("MotionWarpComponent"));

    _invenComponent = CreateDefaultSubobject<UHellDiverInvenComponent>(TEXT("InvenComponent"));

    SetGenericTeamId(FGenericTeamId((int32)ETeamID::HellDiver));
}

void AHellDiver::BeginPlay()
{
    Super::BeginPlay();

    SetCollisionState(_stateComponent->GetCharacterState());

    _stateComponent->_characterStateChanged.AddDynamic(this, &AHellDiver::SetCollisionState);
    auto anim = Cast<UHellDiverAnimInstance>(GetMesh()->GetAnimInstance());
    if (anim != nullptr)
    {
        _cachedHelldiverAnimInterface=anim;

        //ªÛ≈¬ ∫Ø»≠∞° ¿÷¿ªΩ√ »£√‚µ«¥¬ «‘ºˆ∏¶ πŸ¿ŒµÂ.
       // anim->_moveChanged.AddDynamic(this->_stateComponent, &UHellDiverStateComponent::MoveChangeFinish);
       // anim->_lookChanged.AddDynamic(this->_stateComponent, &UHellDiverStateComponent::LookChangeFinish);
    }

    //if (_gunClass1 && _gunClass2 && _gunClass3)
    //{
    //    // ¿”Ω√ ºº∆√
    //    SpawnGun(_gunClass1);
    //    SpawnGun(_gunClass2);
    //    SpawnGun(_gunClass3);

    //    EquipGun(0); // √π π¯¬∞ π´±‚ ¿Â¬¯
    //}
    EquipGun(0);

}

void AHellDiver::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    UpdateAnimationChanges();
    if (!DodgeDirection.IsNearlyZero() && (!_stateComponent->IsRolling() || !_stateComponent->IsActionable()
        || (!bDodgeLanded && !GetCharacterMovement()->IsFalling())))
    {
        ClearDodge();
    }
    else if (!DodgeDirection.IsNearlyZero() && !bDodgeLanded)
    {
        // Keep the mesh continuous on takeoff, then bring it up to the shorter capsule.
        constexpr float MeshBlendDuration = .12f;
        DodgeCollisionBlendElapsed = FMath::Min(DodgeCollisionBlendElapsed + DeltaTime, MeshBlendDuration);
        FVector MeshLocation = GetMesh()->GetRelativeLocation();
        MeshLocation.Z = FMath::Lerp(DodgeStartMeshZ, -static_cast<double>(_proningStance->_capsuleHalfHeight),
            DodgeCollisionBlendElapsed / MeshBlendDuration);
        GetMesh()->SetRelativeLocation(MeshLocation);
    }

    auto statComponent = GetStatComponent();

    if (_stateComponent->GetCharacterState() == ECharacterState::Sprinting)
    {
        statComponent->ConsumeStamina(DeltaTime);

        if (statComponent->GetCurStamina() <= 0.f) // Ω∫≈◊πÃ≥ ∞° øœ¿¸»˜ º“∏µ… ∞ÊøÏ
        {
            FinishSprint(); // ¥ﬁ∏Æ±‚ ¡ﬂ¥‹
        }
    }
    else
    {
        if (!_isSprintCoolTime) // ¥ﬁ∏Æ±‚ ¡ﬂ¥‹ »ƒ 2√ ∞° ¡ˆ≥™æﬂ Ω∫≈◊πÃ≥  »∏∫π Ω√¿€
            statComponent->RecoverStamina(DeltaTime);
    }
}

UHellDiverStateComponent* AHellDiver::GetStateComponent()
{
    return _stateComponent;
}

UHellDiverStatComponent* AHellDiver::GetStatComponent()
{
   

    return _statComp;
}

UMotionWarpingComponent* AHellDiver::GetMotionWarp() const
{
    return _motionWarpComponent;
}

UHellDiverInvenComponent* AHellDiver::GetInvenComponent()
{
    return _invenComponent;
}

void AHellDiver::EquipGrenade()
{
    if (IsThrowInProgress() || !_stateComponent->CanStartExclusiveAction() || _stateComponent->IsCheckingMap()
        || _stateComponent->IsInputtingStratagem() || IsValid(_heldThrowable) || !LoadGrenadeInHand())
        return;

    // A replacement grenade stays in grenade mode. Remember a gun only on entry.
    if (_stateComponent->GetWeaponState() == EWeaponType::None)
        SaveLastState(INDEX_NONE);
    UnequipGun();
    _stateComponent->SetWeaponState(EWeaponType::Grenade);
}

bool AHellDiver::LoadGrenadeInHand()
{
    if (_curGrenade <= 0 || !_grenadeClass || !GetWorld() || IsValid(_heldThrowable))
        return false;

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.Instigator = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    _heldThrowable = GetWorld()->SpawnActor<ATimedGrenadeBase>(_grenadeClass, GetHandSocketTransform(), Params);
    if (!IsValid(_heldThrowable))
        return false;

    _heldThrowable->AttachToHand(TEXT("cc_weaponbone_r_socket"));
    return true;
}

void AHellDiver::EquipStratagem(TOptional<EWeaponType> InputReturnWeapon)
{
    const EWeaponType PreviousWeapon = InputReturnWeapon.Get(_stateComponent->GetWeaponState());
    if (IsThrowInProgress() || !_stateComponent->CanStartExclusiveAction() || _stateComponent->IsCheckingMap()
        || _stateComponent->IsCookingGrenade() || (IsValid(_heldThrowable) && PreviousWeapon != EWeaponType::Grenade))
        return;

    const int32 SlotIndex = _stratagemComponent->GetSelectedStratagemSlot();
    const TSubclassOf<AStratagem> StratagemClass = _stratagemComponent->GetSelectedStratagemClass();
    if (!StratagemClass || _stratagemComponent->IsStratagemOnCooldown(SlotIndex))
        return;

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.Instigator = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Device = GetWorld()->SpawnActor<AStratagem>(StratagemClass, GetHandSocketTransform(), Params);
    if (!IsValid(Device))
        return;

    if (IsValid(_heldThrowable))
        _heldThrowable->Destroy(); // Stow the unprimed grenade without spending stock.
    _heldThrowable = Device;
    HeldStratagemSlot = SlotIndex;
    StratagemReturnWeapon = PreviousWeapon;
    if (!InputReturnWeapon.IsSet())
        UnequipGun();
    _stateComponent->SetWeaponState(EWeaponType::StratagemDevice);
    Device->AttachToHand(TEXT("cc_weaponbone_r_socket"));
}

void AHellDiver::ConsumeGrenade()
{
    _curGrenade = FMath::Max(0, _curGrenade - 1);
    _grenadeChanged.Broadcast(_curGrenade, _maxGrenade);
}

void AHellDiver::OnHeldGrenadeExpired(ATimedGrenadeBase* Grenade)
{
    if (_heldThrowable != Grenade)
        return;

    _heldThrowable = nullptr;
    _stateComponent->SetCookingGrenade(false);
    StopThrowPreview();
    FinishThrow(true, false);
    ConsumeGrenade();
    RestoreAfterThrow(EWeaponType::Grenade);
}

FVector AHellDiver::GetThrowDirection() const
{
    FRotator Rotation = GetControlRotation();
    Rotation.Pitch += 20.f;
    return Rotation.Vector();
}

void AHellDiver::OnThrowReleased()
{
    AThrowable* Throwable = PendingThrowable.Get();
    if (!IsValid(Throwable) || Throwable != _heldThrowable || ReleasedThrowable != EWeaponType::None)
        return;

    const bool bIsGrenade = Throwable->IsA<ATimedGrenadeBase>();
    const int32 SlotIndex = HeldStratagemSlot;
    if (!bIsGrenade)
    {
        const TArray<FStratagemSlot>& Slots = _stratagemComponent->GetStratagemSlots();
        if (!Slots.IsValidIndex(SlotIndex) || Slots[SlotIndex].StratagemClass.Get() != Throwable->GetClass()
            || _stratagemComponent->IsStratagemOnCooldown(SlotIndex))
            return;
    }

    // ?®Ï¶àÍ∞Ä ?¥Î? ÎßåÎ£å?òÎ©¥ Throw?êÏÑú ????∞ú??Ï≤òÎ¶¨?úÎã§. ?§Ï†ú Î∞úÏÇ¨???±Í≥µ??Í≤ΩÏö∞Îß??¨Í∏∞??Ï∞®Í∞ê?úÎã§.
    if (!Throwable->Throw(GetThrowDirection()))
        return;

    _heldThrowable = nullptr;
    PendingThrowable.Reset();
    ReleasedThrowable = bIsGrenade ? EWeaponType::Grenade : EWeaponType::StratagemDevice;
    HeldStratagemSlot = INDEX_NONE;
    if (bIsGrenade)
    {
        _stateComponent->SetCookingGrenade(false);
        ConsumeGrenade();
    }
    else
    {
        _stratagemComponent->CommitStratagemUse(SlotIndex);
    }
}

void AHellDiver::RestoreAfterThrow(EWeaponType Used)
{
    if (!_stateComponent->IsActionable())
        return;

    const EWeaponType ReturnWeapon = Used == EWeaponType::StratagemDevice
        ? StratagemReturnWeapon : EWeaponType::Grenade;
    if (Used == EWeaponType::StratagemDevice)
        StratagemReturnWeapon = EWeaponType::None;

    if (ReturnWeapon == EWeaponType::Grenade && LoadGrenadeInHand())
    {
        _stateComponent->SetWeaponState(EWeaponType::Grenade);
        return;
    }

    _stateComponent->SetWeaponState(EWeaponType::None);
    if (ReturnWeapon == EWeaponType::Gun || ReturnWeapon == EWeaponType::Grenade)
        BackupLastState();
}

void AHellDiver::UpdateThrowSpline()
{
    if (!IsValid(_heldThrowable) || !_trajectorySpline)
    {
        StopThrowPreview();
        return;
    }

    const UProjectileMovementComponent* Movement = _heldThrowable->GetProjectileMovement();
    const USkeletalMeshComponent* ThrowableMesh = _heldThrowable->GetMesh();
    if (!Movement || !ThrowableMesh)
        return;

    // ?§Ï†ú ?¨Ï≤ôÎ¨ºÏùò ?ÑÏπò?Ä ?çÎèÑ?êÏÑú ?úÏûë?òÍ≥† Î¨ºÏ≤¥ Ï±ÑÎÑêÍ≥?Ï∂©Îèå ?ëÎãµ??Í≥µÏú†?úÎã§.
    FVector Position = _heldThrowable->GetActorLocation();
    FVector Velocity = _heldThrowable->GetThrowVelocity(GetThrowDirection());
    const FVector Gravity(0., 0., Movement->GetGravityZ());
    const double Radius = FMath::Max(2., ThrowableMesh->Bounds.BoxExtent.GetMin());
    const FCollisionShape Shape = FCollisionShape::MakeSphere(Radius);
    const FCollisionResponseParams Response(ThrowableMesh->GetCollisionResponseToChannels());
    constexpr double Step = 1. / 30.;
    constexpr int32 SampleCount = 45;

    FCollisionQueryParams Query(SCENE_QUERY_STAT(ThrowPreview), false, _heldThrowable);
    FCollisionQueryParams IgnoreOwnerQuery = Query;
    IgnoreOwnerQuery.AddIgnoredActor(this);
    _trajectorySpline->ClearSplinePoints(false);
    _trajectorySpline->AddSplinePoint(Position, ESplineCoordinateSpace::World, false);
    for (int32 Index = 0; Index < SampleCount; ++Index)
    {
        FVector NextVelocity = Velocity + Gravity * Step;
        if (Movement->MaxSpeed > 0.f)
            NextVelocity = NextVelocity.GetClampedToMaxSize(Movement->MaxSpeed);
        const FVector Next = Position + (Velocity + NextVelocity) * (0.5 * Step);
        FHitResult Hit;
        if (GetWorld()->SweepSingleByChannel(Hit, Position, Next, FQuat::Identity, ThrowableMesh->GetCollisionObjectType(),
            Shape, Index * Step < AThrowable::OwnerCollisionGraceTime ? IgnoreOwnerQuery : Query, Response))
        {
            _trajectorySpline->AddSplinePoint(Hit.Location, ESplineCoordinateSpace::World, false);
            break;
        }

        _trajectorySpline->AddSplinePoint(Next, ESplineCoordinateSpace::World, false);
        Position = Next;
        Velocity = NextVelocity;
    }

    _trajectorySpline->UpdateSpline();
    DrawThrowSplineMeshes();
}

void AHellDiver::ClearThrowSpline()
{
    for (USplineMeshComponent* Segment : _trajectoryMeshPool)
        Segment->SetVisibility(false);

    if (_trajectorySpline)
        _trajectorySpline->ClearSplinePoints();
}

void AHellDiver::DrawThrowSplineMeshes()
{
    if (!_trajectoryMesh || !_trajectoryMaterial || !_trajectorySpline)
        return;

    const int32 Segments = FMath::Max(0, _trajectorySpline->GetNumberOfSplinePoints() - 1);
    for (int32 Index = 0; Index < Segments; ++Index)
    {
        if (!_trajectoryMeshPool.IsValidIndex(Index))
        {
            auto* Segment = NewObject<USplineMeshComponent>(this);
            Segment->SetMobility(EComponentMobility::Movable);
            Segment->SetupAttachment(_trajectorySpline);
            Segment->SetStaticMesh(_trajectoryMesh);
            Segment->SetMaterial(0, _trajectoryMaterial);
            Segment->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Segment->SetCastShadow(false);
            Segment->SetStartScale(FVector2D(.2f, .2f));
            Segment->SetEndScale(FVector2D(.2f, .2f));
            Segment->RegisterComponent();
            _trajectoryMeshPool.Add(Segment);
        }

        USplineMeshComponent* Segment = _trajectoryMeshPool[Index];
        Segment->SetStartAndEnd(
            _trajectorySpline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::Local),
            _trajectorySpline->GetTangentAtSplinePoint(Index, ESplineCoordinateSpace::Local),
            _trajectorySpline->GetLocationAtSplinePoint(Index + 1, ESplineCoordinateSpace::Local),
            _trajectorySpline->GetTangentAtSplinePoint(Index + 1, ESplineCoordinateSpace::Local));
        Segment->SetVisibility(true);
    }

    for (int32 Index = Segments; Index < _trajectoryMeshPool.Num(); ++Index)
        _trajectoryMeshPool[Index]->SetVisibility(false);
}

void AHellDiver::UpdateRotationSettings()
{
    if (_stateComp->GetCharacterState() == ECharacterState::Proning)
    {
        SetProneIdle();
        return;
    }
    if (_stateComponent->IsFiring() || _stateComponent->IsAiming())
    {
        SetFocusMove();
    }
    else
    {
        SetDefaultMove();
    }
}

void AHellDiver::SetIdleType()
{
    if (_stateComp->GetCharacterState() == ECharacterState::Proning)
    {
        SetProneIdle();
    }
    else
    {
        SetDefaultIdle();
    }
}

void AHellDiver::SetDefaultIdle()
{
    bUseControllerRotationYaw = false;

    GetCharacterMovement()->bOrientRotationToMovement = true;

    GetCharacterMovement()->bUseControllerDesiredRotation = false;
}

void AHellDiver::SetProneIdle()
{

    bUseControllerRotationYaw = false;

    GetCharacterMovement()->bOrientRotationToMovement = true;

    GetCharacterMovement()->bUseControllerDesiredRotation = false;
}

void AHellDiver::SetMoveType()
{
    if (_stateComponent->IsFiring() || _stateComponent->IsAiming())
    {
        SetFocusMove();
    }
    else
    {
        SetDefaultMove();
    }
}

void AHellDiver::SetFocusMove()
{
    if (_stateComponent && _stateComponent->GetCharacterState() == ECharacterState::Proning)
    {
        SetProneIdle();
        return;
    }
    bUseControllerRotationYaw = false;

    GetCharacterMovement()->bOrientRotationToMovement = false;

    GetCharacterMovement()->bUseControllerDesiredRotation = true;

}

void AHellDiver::SetDefaultMove()
{
    bUseControllerRotationYaw = false;

    GetCharacterMovement()->bOrientRotationToMovement = true;

    GetCharacterMovement()->bUseControllerDesiredRotation = false;
}

void AHellDiver::StartThrowPreview()
{
    if (_isPreviewingThrow || !IsValid(_heldThrowable))
        return;

    _isPreviewingThrow = true;
    GetWorldTimerManager().SetTimer(_throwPreviewTimer, this, &AHellDiver::UpdateThrowSpline, 0.05f, true);
    UpdateThrowSpline();
}

void AHellDiver::StopThrowPreview()
{
    _isPreviewingThrow = false;
    if (GetWorld())
        GetWorldTimerManager().ClearTimer(_throwPreviewTimer);
    ClearThrowSpline();
}

bool AHellDiver::AttackMelee()
{
    if (!_stateComponent->CanStartExclusiveAction()) return false;
    UCharacterAnimInstance* anim = Cast<UCharacterAnimInstance>(GetMesh()->GetAnimInstance());


    if (_twoHandedMelee==nullptr|| _oneHandedMelee==nullptr)
        return false;
    if (anim == nullptr)
        return false;
    if (_stateComp->ActionBegin() == false)
        return false;


    switch (_stateComponent->GetWeaponState())
    {
    case EWeaponType::Gun:

        _curAttackData = _twoHandedMelee;
        break;
    case EWeaponType::None:
    case EWeaponType::Grenade:
    case EWeaponType::StratagemDevice:

        _curAttackData = _oneHandedMelee;
        break;
    default:
        break;
    }


    const float Duration = anim->PlayAnimMontage(_curAttackData->Motion);

    SetMeleeColisions(_curAttackData);
    return true;
}

void AHellDiver::UseStimPack()
{
    if (_stateComponent->IsActionable() == false)
        return ;
    _stimPackComponent->UseStimPack();
}

void AHellDiver::StartSprint()
{
    auto statComponent = GetStatComponent();

    if (statComponent->GetCurStamina() <= 0.f)
        return;
    if (_stateComponent->StartSprint() == false)
        return;
    Sprinting();
}

void AHellDiver::FinishSprint()
{
    if (_stateComponent->FinishSprint() == false)
        return;
    Standing();

    _isSprintCoolTime = true; // Ω∫≈◊πÃ≥  ƒ≈∏¿” Ω√¿€ -> ±◊µøæ» Ω∫≈◊πÃ≥  »∏∫π æ»µ 
    GetWorld()->GetTimerManager().SetTimer(_sprintCooldownHandle, [this]()
        {
            _isSprintCoolTime = false;
        }, 2.f, false); // 2√  »ƒ ƒ≈∏¿” ¡æ∑·
}

void AHellDiver::StartCrouch()
{
    if (_stateComponent->StartCrouch() == false)
        return;
    Crouching();
    PrepareMotionChange();
}

void AHellDiver::FinishCrouch()
{
    if (_stateComponent->FinishCrouch() == false)
        return;

    Standing();
    PrepareMotionChange();
}

void AHellDiver::StartProne()
{
    if (_stateComponent->StartProne() == false)
        return;
    Proning();
    PrepareMotionChange();
}

void AHellDiver::FinishProne()
{
    if (_stateComponent->FinishProne() == false)
        return;
    Standing();
    PrepareMotionChange();
}

void AHellDiver::Rolling()
{
    StartDodge(FVector2D(_horizontal, _vertical));
}

// ƒ´∏ﬁ∂Û ±‚¡ÿ ¿Ãµø ¿‘∑¬¿ª »∏«« Ω√¿€ «¡∑π¿”ø° ∞Ì¡§«œ∞Ì ∞¯¡ﬂø°º≠ «¡∑– ≥Ù¿Ã¿« ƒ∏Ω∂¿ª ¿˚øÎ«—¥Ÿ.
bool AHellDiver::StartDodge(const FVector2D& MoveInput)
{
    auto* Movement = GetCharacterMovement();
    if (!_stateComponent->IsRolling())
    {
        ClearDodge();
    }
    if (!_proningStance || MoveInput.ContainsNaN() || !Movement->IsMovingOnGround() || Movement->JumpZVelocity <= 0.f
        || !_stateComponent->StartRolling())
    {
        return false;
    }

    // The dive animations face the starting camera yaw, even when the capsule travels sideways.
    DodgeFacingYaw = GetControlRotation().Yaw;
    const FRotator Facing(0.f, DodgeFacingYaw, 0.f);
    const FVector2D Direction = MoveInput.IsNearlyZero(.01) ? FVector2D(0., 1.) : MoveInput.GetSafeNormal();
    DodgeDirection = Facing.RotateVector(FVector(Direction.Y, Direction.X, 0.));

    bDodgeLanded = false;
    bDodgeSavedControllerYaw = bUseControllerRotationYaw;
    bDodgeSavedDesiredRotation = Movement->bUseControllerDesiredRotation;
    bDodgeSavedOrientToMovement = Movement->bOrientRotationToMovement;
    bUseControllerRotationYaw = false;
    Movement->bUseControllerDesiredRotation = false;
    Movement->bOrientRotationToMovement = false;
    SetActorRotation(Facing);

    DodgeStartMeshZ = GetMesh()->GetRelativeLocation().Z;
    DodgeCollisionBlendElapsed = 0.f;
    // Shrink around the same center. Moving the capsule down here would erase
    // the extra clearance at the bottom of the dive.
    GetCapsuleComponent()->SetCapsuleSize(_proningStance->_capsuleRadius, _proningStance->_capsuleHalfHeight);

    ConsumeMovementInputVector();
    constexpr double DodgeSpeed = 500.;
    LaunchCharacter(DodgeDirection * DodgeSpeed + FVector(0., 0., Movement->JumpZVelocity), true, true);
    Movement->SetMovementMode(MOVE_Falling);
    return true;
}

void AHellDiver::FinishRolling()
{
    if (bDodgeLanded)
    {
        ClearDodge();
    }
}

void AHellDiver::ClearDodge()
{
    if (DodgeDirection.IsNearlyZero())
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(_rollingTimerHandle);
    auto* Movement = GetCharacterMovement();
    const bool bEnterProne = bDodgeLanded && _stateComponent->IsRolling() && _stateComponent->IsActionable()
        && _stateComponent->GetCharacterState() == ECharacterState::Proning;

    if (bEnterProne)
    {
        // Prone uses the direction in which the body was thrown as its heading.
        SetActorRotation(DodgeDirection.Rotation());
    }
    else
    {
        Movement->ClearAccumulatedForces();
        if (!bDodgeLanded && _stateComponent->IsActionable())
        {
            SetCollisionState(_stateComponent->GetCharacterState());
        }
    }

    bUseControllerRotationYaw = bEnterProne ? false : bDodgeSavedControllerYaw;
    Movement->bUseControllerDesiredRotation = bEnterProne ? false : bDodgeSavedDesiredRotation;
    Movement->bOrientRotationToMovement = bEnterProne || bDodgeSavedOrientToMovement;
    DodgeDirection = FVector::ZeroVector;
    bDodgeLanded = false;
    _stateComponent->FinishRolling();
}

void AHellDiver::Standing()
{
    auto statComponent = GetStatComponent();

    SetCollisionState(_stateComponent->GetCharacterState());
    _statComp->ChangeSpeed(statComponent->GetDefaultSpeed());
}

void AHellDiver::Sprinting()
{
    auto statComponent = GetStatComponent();

    SetCollisionState(_stateComponent->GetCharacterState());
    _statComp->ChangeSpeed(statComponent->GetSprintSpeed());
}

void AHellDiver::Crouching()
{
    auto statComponent = GetStatComponent();

    SetCollisionState(_stateComponent->GetCharacterState());
    _statComp->ChangeSpeed(statComponent->GetCrouchSpeed());
}

void AHellDiver::Proning()
{
    auto statComponent = GetStatComponent();

    

    SetCollisionState(_stateComponent->GetCharacterState());

    _statComp->ChangeSpeed(statComponent->GetProneSpeed());
}


void AHellDiver::InitWeapon()
{
    UCGameInstance* GI = Cast<UCGameInstance>(GetGameInstance());
    if (GI->GetGamePhase() == EGamePhase::InMission)
        EquipGun(0);
}

void AHellDiver::EquipGun(int32 index)
{
    _invenComponent->EquipGun(index);
    _stateComponent->SetEquipIndex(index);
    _stateComponent->SetWeaponState(EWeaponType::Gun);
    SaveLastState(index);
    switch (index)
    {
    case 0:
        ChangeAnimLayer(_rifleAnimLayer);
        break;
    case 1:
        ChangeAnimLayer(_pistolAnimLayer);
        break;
    case 2:
        ChangeAnimLayer(_rifleAnimLayer);
        break;
    case 3:
        ChangeAnimLayer(_defaultAnimLayer);
        break;
    }
    
}

void AHellDiver::PickupGun(AGunBase* gun)
{
    int32 index = gun->GetGunSlotIndex();
    if (index == -1) return;

    gun->SetOwner(this);
    gun->InitializeGun();
    _invenComponent->SetGun(gun); // æ»∫•≈‰∏Æ ΩΩ∑‘ ∞¸∏Æ
    EquipGun(index);
}

bool AHellDiver::CommitWeaponChange(int32 index)
{
    if (!_invenComponent->CanSwitchGun(index) || _invenComponent->GetGunInSlot(index) != _pendingSwitchGun.Get()) return false;
    if (_stateComponent->IsReloading())
        if (IsValid(_invenComponent->GetEquippedGun())) _invenComponent->GetEquippedGun()->CancelReload();

    if (_heldThrowable)
    {
        _heldThrowable->Destroy();
        _heldThrowable = nullptr;
        HeldStratagemSlot = INDEX_NONE;
        StopThrowPreview();
    
    }

    // «ˆ¿Á ªÛ≈¬ ¿˙¿Â »ƒ

    // «œ¥¯ «‡µø ¡ﬂ¥‹
    _stateComponent->SetAiming(false);
    _stateComponent->SetFiring(false);

    // ¿Ã¿¸ √— ∫Ò»∞º∫»≠
    auto prevGun = _invenComponent->GetEquippedGun();
    if (IsValid(prevGun))
    {
    prevGun->StopFire();
    prevGun->StopAiming();
    prevGun->DeactivateGun();
    _invenComponent->PutBackWeapon(prevGun);
    OnPreSwitchGun(prevGun);
    }
    // √— ∫Ø∞Ê
    EquipGun(index); 
    SaveLastState(index);

    // «ˆ¿Á √— »∞º∫»≠
	auto newGun = _invenComponent->GetEquippedGun();
    _invenComponent->BringWeapon(newGun);
	OnPostSwitchGun(newGun);
    newGun->ActivateGun();

    _stateComponent->SetEquipIndex(index);
    TryChangeLayer(index);
    return true;
}

AGunBase* AHellDiver::GetEquippedGun()
{
    return _invenComponent->GetEquippedGun();
}

void AHellDiver::UnequipGun()
{
    if (AGunBase* Gun = _invenComponent->GetEquippedGun(); IsValid(Gun))
    {
        SaveLastState(_stateComponent->GetEquipIndex());
        if (_stateComponent->IsReloading())
            Gun->CancelReload();
        Gun->DeactivateGun();
        _invenComponent->PutBackWeapon(Gun);
        OnPreSwitchGun(Gun);
    }

    _invenComponent->ClearEquippedGun();
    _stateComponent->SetFiring(false);
    _stateComponent->SetAiming(false);
    _stateComponent->SetWeaponState(EWeaponType::None);
    if (auto* Anim = Cast<IHelldiverAnimInterface>(GetMesh()->GetAnimInstance()))
        Anim->SetWeaponOffset(FTransform::Identity, false);
    TryChangeLayer(3);
}

void AHellDiver::SaveLastState(int32 index)
{
    _lastState = index;
}

void AHellDiver::BackupLastState()
{
    if (_lastState != INDEX_NONE)
        SwitchGun(_lastState);
}

void AHellDiver::StartFiring()
{
    if (!_stateComponent->CanStartExclusiveAction()) return;
    if (!IsValid(_invenComponent->GetEquippedGun())) return;
    _stateComponent->SetFiring(true);
    _invenComponent->GetEquippedGun()->StartFire();
}

void AHellDiver::StopFiring()
{
    _stateComponent->SetFiring(false);
    if (AGunBase* Gun = _invenComponent->GetEquippedGun(); IsValid(Gun))
        Gun->StopFire();
}

void AHellDiver::StartAiming()
{
    if (!_stateComponent->CanStartExclusiveAction()) return;
    if (!IsValid(_invenComponent->GetEquippedGun())) return;
    _stateComponent->SetAiming(true);
    _invenComponent->GetEquippedGun()->StartAiming();

}

void AHellDiver::StopAiming()
{
    _stateComponent->SetAiming(false);
    if (AGunBase* Gun = _invenComponent->GetEquippedGun(); IsValid(Gun))
        Gun->StopAiming();
}

void AHellDiver::Reload()
{
    if (!_stateComponent->CanStartExclusiveAction()) return;
    if (_stateComponent->IsReloading()) return;

    auto equippedGun = _invenComponent->GetEquippedGun();

    //if (auto projectileGun = Cast<AExplosiveGun>(equippedGun)) // ∆¯πﬂº∫ √—¿œ ∞ÊøÏ
    //{
    //    auto backpack = _invenComponent->GetBackpack(); // ∞°πÊ¿Ã æ¯¿∏∏È ∏Æ≈œ
    //    if (!backpack) return;

    //    auto reloadBackpack = Cast<AReloadBackpack>(backpack); // ∞°πÊ¿Ã ¿÷æÓµµ
    //    if (!reloadBackpack) return;                            // ¿Â¿¸øÎ¿Ã æ∆¥œ∏È ∏Æ≈œ
    //    if (reloadBackpack->GetCurBulletCount() <= 0) return;   // »§¿∫ ∞°πÊø° √—æÀ¿Ã æ¯¿∏∏È ∏Æ≈œ
    //}

    if (IsValid(equippedGun))
        equippedGun->Reload();
}

bool AHellDiver::CanReloadUsingBackpack()
{
    if (auto reloadBackpack = Cast<AReloadBackpack>(_invenComponent->GetBackpack()))
        return reloadBackpack->GetCurSpareCount() > 0;

    return false;
}

void AHellDiver::EquipBackpack(ABackpack* backpack)
{
    _invenComponent->EquipBackpack(backpack);
}

void AHellDiver::UseBackpack(int32 amount)
{
    if (auto reloadBackpack = Cast<AReloadBackpack>(_invenComponent->GetBackpack()))
        reloadBackpack->ConsumeSpare(amount);
}

void AHellDiver::AddSample(FSampleBundle sample)
{
    _invenComponent->AddSample(sample);
}

void AHellDiver::RefillAllItem()
{
    RefillSpare();
    RefillGrenade();
    RefillStimPack();
    if (auto reloadBackpack = Cast<AReloadBackpack>(_invenComponent->GetBackpack()))
        reloadBackpack->RefillSpare();
}

void AHellDiver::RefillSpare()
{
    auto gunSlot = _invenComponent->GetAllGun();

    for (auto gun : gunSlot)
    {
        if (gun)
        {
            gun->RefillMag();
        }
    }
}

void AHellDiver::RefillGrenade()
{
    _curGrenade += 2;
    
    if (_curGrenade > _maxGrenade)
        _curGrenade = _maxGrenade;

    if (_grenadeChanged.IsBound())
        _grenadeChanged.Broadcast(_curGrenade, _maxGrenade);
}

void AHellDiver::RefillStimPack()
{
    _stimPackComponent->RefillStimPack();
}

void AHellDiver::StratagemInputting()
{
    if (_stratagemInputMontage==nullptr) return;
    UE_LOG(LogTemp, Display, TEXT("StratagemInput"));
    if (UCharacterAnimInstance* animInstance = Cast<UCharacterAnimInstance>(GetMesh()->GetAnimInstance()))
    {

        UE_LOG(LogTemp, Display, TEXT("StratagemInputSuccess"));
        animInstance->PlayAnimMontage(_stratagemInputMontage);


    }
}

void AHellDiver::MotionChangeFinish()
{

}

// »∏««∑Œ ¬¯¡ˆ«œ∏È ¿Ãµø √Êµπ ªÛ≈¬∏¶ «¡∑–ø° ø¨∞·«œ∞Ì æ÷¥œ∏ﬁ¿Ãº« ¡æ∑·±Ó¡ˆ »∏«« ¥‹∞Ë∏¶ ±∏∫–«—¥Ÿ.
void AHellDiver::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
    Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
    if (GetCharacterMovement()->IsFalling())
    {
        bAwaitingLandingNoise = true;
    }
}

void AHellDiver::ReportMovementNoise(bool bLanding)
{
    if (!GetWorld() || !GetWorld()->IsGameWorld() || _stateComponent->GetLifeState() != ELifeState::Alive)
    {
        return;
    }

    const UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (!Movement->IsMovingOnGround())
    {
        return;
    }
    if (bLanding)
    {
        // The graph can evaluate the contact visually before or after the physical landing.
        if (bAwaitingLandingNoise)
        {
            ReportLandingNoise(300.f);
        }
        return;
    }

    const double Speed = Movement->Velocity.Size2D();
    const double Now = GetWorld()->GetTimeSeconds();
    if (_stateComponent->IsRolling() || Speed < 25.0 || Now - LastFootstepNoiseTime < .12)
    {
        return;
    }

    float Loudness = 1.1f;
    switch (_stateComponent->GetCharacterState())
    {
        case ECharacterState::Sprinting: Loudness = 1.65f; break;
        case ECharacterState::Crouching: Loudness = .50f; break;
        case ECharacterState::Proning: Loudness = .32f; break;
        case ECharacterState::Standing: break;
        default: return;
    }
    const double SpeedScale = FMath::Clamp(Speed / FMath::Max<double>(Movement->GetMaxSpeed(), 1.0), .55, 1.0);
    LastFootstepNoiseTime = Now;
    MakeSound(Loudness * static_cast<float>(SpeedScale), TEXT("Footstep"));
    if (FootstepSound && GetNetMode() != NM_DedicatedServer)
    {
        UGameplayStatics::PlaySoundAtLocation(this, FootstepSound, GetNavAgentLocation(),
            FMath::Clamp(Loudness * static_cast<float>(SpeedScale), .25f, 1.f),
            FMath::FRandRange(.93f, 1.07f), 0.f, MovementSoundAttenuation);
    }
}

void AHellDiver::ReportLandingNoise(float DownwardSpeed)
{
    bAwaitingLandingNoise = false;
    const bool bDive = _stateComponent->IsRolling();
    if (_stateComponent->GetLifeState() == ELifeState::Alive && (bDive || DownwardSpeed >= 120.f))
    {
        const float Loudness = FMath::Clamp(DownwardSpeed / 400.f, bDive ? 1.35f : .65f, 1.75f);
        MakeSound(Loudness, TEXT("Landing"));
        if (LandingSound && GetWorld() && GetWorld()->IsGameWorld() && GetNetMode() != NM_DedicatedServer)
        {
            UGameplayStatics::PlaySoundAtLocation(this, LandingSound, GetNavAgentLocation(),
                FMath::Clamp(Loudness, .5f, 1.f), 1.f, 0.f, MovementSoundAttenuation);
        }
    }
}

void AHellDiver::Landed(const FHitResult& Hit)
{
    // Sequence Evaluators and Blend Space Evaluators may teleport over animation notifies.
    ReportLandingNoise(-GetCharacterMovement()->Velocity.Z);
    Super::Landed(Hit);

    float zVelocity = GetCharacterMovement()->Velocity.Z;

    float defaultStagger = 5.f;
    float defaultDamage = 10.f;
    UE_LOG(LogTemp, Log, TEXT("Landing Z Velocity: %f"), zVelocity);
    
    //∑—∏µ¡ﬂ¿Ã∂Û∏È ∞≈¿« ∆Ú¡ˆø°º≠ ∂Ÿæ˙¥Ÿ∏È ∆Úπ¸«œ∞‘ ≥°≥™∞Ì æ∆¥œ∂Û∏È ≥∑¿∫ ≥Ù¿Ãø°º≠µµ ≥Ù¿∫ √Ê∞›¿ª ¿‘¥¬¥Ÿ.
    if (_stateComponent->LandDodge())
    {
        bDodgeLanded = true;
        Proning();
        auto* Movement = GetCharacterMovement();
        Movement->Velocity.X = 0.;
        Movement->Velocity.Y = 0.;
        GetWorldTimerManager().SetTimer(_rollingTimerHandle, this, &AHellDiver::FinishRolling, .2f, false);

        // A normal dive absorbs its own landing. A long fall can still hurt the player.
        if (zVelocity >= -600.f) return;
    }
    else if(_stateComponent->GetCharacterState() == ECharacterState::Standing || _stateComponent->GetCharacterState() == ECharacterState::Sprinting)
    {
        //¿Ã¡§µµ≥Ù¿Ãø°º± ≥Ï¥ŸøÓ¿Ãµ»¥Ÿ. 
        if (zVelocity < -1200.f)
        {

            HardLanding();



        }
        
    }
    else
    {
        // ¥ﬁ∏Æ¥¬ªÛ≈¬∞°æ∆¥œ∂Û∏È  ∫Ò∆≤∞≈∏≤¿ª 3πË∑Œ πﬁ¿Ω.
        defaultStagger *= 3;
    }


    //«««ÿ∏¶ ¿‘¡ˆ æ ¿ª∞ÊøÏ∏¶ ¡¶ø‹«œ∏È ≥´«œ«— º”µµø° µ˚∂Û «««ÿ∏¶ ¿‘¿Ω. ∞°º” 200¥Á 10

    int32 calcStagger = (int32)(-defaultStagger * zVelocity/200.f);
    int32 calcDamage = (int32)(-defaultDamage * zVelocity / 200.f);

    FCDamageEvent event;


    event.BaseDamage = calcDamage;
    event.DemolitionDamage = 0;
    event.DurabilityDamage = calcDamage;
    event.PenetrationLevel = 10;
    event.Stagger = calcStagger;
    event.PushForce = 0;
    event.IsExplosionDamage = false;

    event.HitInfo = Hit;
    event.ShotDirection = Hit.ImpactNormal;
   

    TakeDamage(0, event, nullptr, nullptr);

    
    

}

void AHellDiver::SoftLanding()
{
    if (!_softLandingMontage) return;


        if (UCharacterAnimInstance* animInstance = Cast<UCharacterAnimInstance>(GetMesh()->GetAnimInstance()))
        {

            animInstance->PlayAnimMontage(_softLandingMontage);

            // ¿Áª˝ »ƒ ¿ŒΩ∫≈œΩ∫ ∞°¡Æø¿±‚
            if (FAnimMontageInstance* MontageInstance = animInstance->GetActiveInstanceForMontage(_softLandingMontage))
            {
                // µ®∏Æ∞‘¿Ã∆Æ ¡ﬂ∫π πÊ¡ˆ
                MontageInstance->OnMontageEnded.Unbind();

                // µ®∏Æ∞‘¿Ã∆Æ πŸ¿Œµ˘
                MontageInstance->OnMontageEnded.BindUObject(this, &AHellDiver::FinishLanding);

                UE_LOG(LogTemp, Error, TEXT("Success to get MontageInstance for %s"), *_softLandingMontage->GetName());
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to get MontageInstance for %s"), *_softLandingMontage->GetName());
            }

        }
    
}

void AHellDiver::HardLanding()
{
    if (!_hardLandingMontage) return;
    
    else
    {


        if (UCharacterAnimInstance* animInstance = Cast<UCharacterAnimInstance>(GetMesh()->GetAnimInstance()))
        {

            animInstance->PlayAnimMontage(_hardLandingMontage);

            // ¿Áª˝ »ƒ ¿ŒΩ∫≈œΩ∫ ∞°¡Æø¿±‚
            if (FAnimMontageInstance* MontageInstance = animInstance->GetActiveInstanceForMontage(_hardLandingMontage))
            {

                // µ®∏Æ∞‘¿Ã∆Æ ¡ﬂ∫π πÊ¡ˆ
                MontageInstance->OnMontageEnded.Unbind();

                // µ®∏Æ∞‘¿Ã∆Æ πŸ¿Œµ˘
                MontageInstance->OnMontageEnded.BindUObject(this, &AHellDiver::FinishLanding);

                UE_LOG(LogTemp, Error, TEXT("Success to get MontageInstance for %s"), *_hardLandingMontage->GetName());
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to get MontageInstance for %s"), *_hardLandingMontage->GetName());
            }

        }
    }
}

void AHellDiver::FinishLanding(UAnimMontage* Montage, bool bInterrupted)
{
    //_stateComponent->RecoveryShocked();
}

FRotator AHellDiver::Focusing()
{


    FRotator socketRot = GetMesh()->GetSocketRotation(TEXT("spine_05"));
    return socketRot;
}

void AHellDiver::Throwing()
{
    UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
    if (IsThrowInProgress() || !IsValid(_heldThrowable) || !_throwingMontage || !Anim
        || !_stateComponent->CanStartExclusiveAction() || !_stateComp->ActionBegin())
        return;

    if (Anim->Montage_Play(_throwingMontage) <= 0.f)
    {
        _stateComponent->ActionEnd();
        return;
    }

    const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(_throwingMontage);
    if (!Instance)
    {
        _stateComponent->ActionEnd();
        return;
    }

    PendingThrowable = _heldThrowable;
    ThrowMontageHost = Anim;
    ThrowMontageInstanceId = Instance->GetInstanceID();
    ReleasedThrowable = EWeaponType::None;
    FOnMontageEnded OnEnded;
    OnEnded.BindUObject(this, &AHellDiver::OnThrowMontageEnded, ThrowMontageInstanceId);
    Anim->Montage_SetEndDelegate(OnEnded, _throwingMontage);
}

bool AHellDiver::HandleThrowNotify(USkeletalMeshComponent* SkelMesh, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference, bool bRelease)
{
    if (Animation != _throwingMontage)
        return IsThrowInProgress(); // ?§Î•∏ ?ôÏûë??ÏßÄ???∏Ìã∞?åÏù¥Í∞Ä ?ÑÏû¨ ?¨Ï≤ô??Ï¢ÖÎ£å?òÏ? ?äÍ≤å ?úÎã§.

    UAnimInstance* Anim = ThrowMontageHost.Get();
    const auto* Context = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
    if (IsThrowInProgress() && SkelMesh == GetMesh() && Anim && Anim == SkelMesh->GetAnimInstance()
        && Context && Context->MontageInstanceID == ThrowMontageInstanceId && _stateComponent->IsActionable())
    {
        if (bRelease)
            OnThrowReleased();
        else
            FinishThrow(true);
    }
    return true;
}

void AHellDiver::ActionEnd()
{
    if (IsThrowInProgress())
    {
        FinishThrow(true);
        return;
    }

    Super::ActionEnd();
}

void AHellDiver::OnThrowMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 InstanceId)
{
    if (Montage == _throwingMontage && ThrowMontageInstanceId == InstanceId)
        FinishThrow(false);
}

void AHellDiver::FinishThrow(bool bStopMontage, bool bRestoreEquipment)
{
    if (!IsThrowInProgress())
        return;

    const int32 InstanceId = ThrowMontageInstanceId;
    UAnimInstance* Anim = ThrowMontageHost.Get();
    const EWeaponType Used = ReleasedThrowable;
    ThrowMontageInstanceId = INDEX_NONE;
    ThrowMontageHost.Reset();
    PendingThrowable.Reset();
    ReleasedThrowable = EWeaponType::None;
    _stateComponent->ActionEnd();

    if (FAnimMontageInstance* Instance = bStopMontage && Anim ? Anim->GetMontageInstanceForID(InstanceId) : nullptr)
        Instance->Stop(FAlphaBlend(.25f), true);

    if (bRestoreEquipment && Used != EWeaponType::None)
        RestoreAfterThrow(Used);
}

void AHellDiver::CleanupHeldThrow(bool bDropLitGrenade)
{
    FinishThrow(true, false);
    StopThrowPreview();
    AThrowable* Throwable = _heldThrowable;
    _heldThrowable = nullptr;
    HeldStratagemSlot = INDEX_NONE;
    StratagemReturnWeapon = EWeaponType::None;
    _stateComponent->SetCookingGrenade(false);
    const EWeaponType HeldType = _stateComponent->GetWeaponState();
    if (HeldType == EWeaponType::Grenade || HeldType == EWeaponType::StratagemDevice)
        _stateComponent->SetWeaponState(EWeaponType::None);

    if (!IsValid(Throwable))
        return;

    if (auto* Grenade = Cast<ATimedGrenadeBase>(Throwable); bDropLitGrenade && Grenade && Grenade->IsFuseLit())
    {
        ConsumeGrenade();
        const bool bDropped = Grenade->Throw(FVector::ZeroVector);
        if (!bDropped && IsValid(Grenade))
            Grenade->Destroy();
    }
    else
    {
        Throwable->Destroy();
    }
}

//float AHellDiver::TakeDamage(float damageAmount, FDamageEvent const& damageEvent, AController* eventInstigator, AActor* damageCauser)
//{
//    _statComponent->ChangeHp(-damageAmount);
//
//    UE_LOG(LogTemp, Log, TEXT("Damage : %f"), damageAmount);
//
//    if (_statComponent->IsDead())
//        Dead();
//
//    return -damageAmount;
//}

FTransform AHellDiver::GetLeftHandSocketTransform() const
{
    auto equippedGun = _invenComponent->GetEquippedGun();

    if (equippedGun == nullptr)
    {
        return GetActorTransform(); // fallback
    }
    FTransform temp = equippedGun->GetLeftHandleTrans();
    FVector resultLoc;
    FRotator resultRot;
    GetMesh()->TransformToBoneSpace(TEXT("hand_r"), temp.GetLocation(), temp.GetRotation().Rotator(), resultLoc,resultRot);
    temp.SetLocation(resultLoc+FVector(0,6,0));
    temp.SetRotation(resultRot.Quaternion());
    return temp ;
}


FTransform AHellDiver::GetMuzzleTransform() const
{
    auto equippedGun = _invenComponent->GetEquippedGun();

    if (equippedGun == nullptr)
    {
        return GetActorTransform(); // fallback
    }
    FTransform temp = equippedGun->GetMuzzleTrans();
    return temp;
}

FTransform AHellDiver::GetMuzzleTransform_Relative() const
{
    auto equippedGun = _invenComponent->GetEquippedGun();

    if (equippedGun == nullptr)
    {
        return GetActorTransform(); // fallback
    }
    FTransform muzzle = equippedGun->GetMesh()->GetSocketTransform(TEXT("Muzzle"),RTS_World);

    FTransform weaponRoot = equippedGun->GetMesh()->GetSocketTransform(TEXT("root"),RTS_World);
    FTransform temp = muzzle.GetRelativeTransform(weaponRoot);
    return temp;
}

void AHellDiver::KnockDown(float time)
{
    Super::KnockDown();

    _stateComponent->KnockDown();

    SetCollisionState(_stateComponent->GetCharacterState());

}

void AHellDiver::RecoverFromKnockDown()
{
    Super::RecoverFromKnockDown();

    _stateComponent->KnockDownRecovery();
    Proning();
}

void AHellDiver::Dead()
{

    //∑°±◊µπ∑Œ ∫Ø«œ∞Ì 
    Super::Dead();

    UE_LOG(LogTemp, Display, TEXT("AHellDiver Dead CB : %s"), *this->GetName());
    _stateComponent->Dead();
    CleanupHeldThrow(true);

    _invenComponent->DropGun(0);
    _invenComponent->DropGun(1);
    _invenComponent->DropGun(2);

    _invenComponent->DropBackpack();
    _invenComponent->DropSample();


    if (GetController())
    {

        AMainGameMode* GM = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(this));
        if (!GM)return;
        if (!GM->GetHelldiverReinforceManager()) return;
        AController* temp = GetController();
        GetController()->UnPossess();
        GM->GetHelldiverReinforceManager()->ReturnDeadController(temp);

    }

    GetWorld()->GetTimerManager().SetTimer(_knockDownTimerHandle, this, &AHellDiver::AfterDead, 5.0f, false);
}

void AHellDiver::AfterDead()
{
    UE_LOG(LogTemp, Display, TEXT("AHellDiver AfterDead CB : %s"), *this->GetName());
    
    AMainGameMode* GM = Cast<AMainGameMode>(UGameplayStatics::GetGameMode(this));
    if (!GM)return;
    if (!GM->GetHelldiverReinforceManager()) return;
    GM->GetHelldiverReinforceManager()->ReinforceHelldiver(GetActorLocation());
      


    //60√ µ⁄ ∑π∫ßø°º≠ ∑°±◊µπ¿Ã ªÁ∂Û¡ˆ∞Ìº“»Ø∞°¥…ªÛ≈¬∞°µ .
    GetWorldTimerManager().SetTimer(_knockDownTimerHandle, this, &AHellDiver::RecoverFromDead, 60.0f, false);

}

void AHellDiver::RecoverFromDead()
{
    Super::RecoverFromDead();
    _stateComponent->SetLifeState(ELifeState::Alive);
    _isReadyToSpawn = true;
}

void AHellDiver::StrongStagger(float time)
{
    Super::StrongStagger(time);
    KnockDown(time);
}

void AHellDiver::TryChangeLayer(int32 n)
{
    if (n > 3)
        return;
    switch (n)
    {
    case 0:
    case 2:
        ChangeAnimLayer(_rifleAnimLayer);

        break;
    case 1:
        ChangeAnimLayer(_pistolAnimLayer);

        break;
    case 3:
        ChangeAnimLayer(_defaultAnimLayer);
        break;


    default:
        break;
    }

}

void AHellDiver::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    UCharacterMovementComponent* MoveComp = GetCharacterMovement();
    if (MoveComp)
    {

        IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(NewController);
        if (TeamAgent)
        {

            uint8 TeamIndex = TeamAgent->GetGenericTeamId().GetId();
            // 1. RVO »∞º∫»≠
            MoveComp->SetAvoidanceEnabled(true);

            // 2. «√∑π¿ÃæÓ ∆¿ (Team 0) RVO ±◊∑Ï µÓ∑œ
            MoveComp->SetAvoidanceGroup(1 << TeamIndex); // «√∑π¿ÃæÓ ±◊∑Ï (Bit 1)

            // 3. ≥™¥¬ ¥©±∏µµ «««œ¡ˆ æ ¥¬¥Ÿ (¿Œ∞£¿« ¿‘∑¬¥Î∑Œ øÚ¡˜¿Œ¥Ÿ)
            MoveComp->SetGroupsToAvoid(0);

            // 4. ≥ª∞° ±Ê¿ª ∏∑æ“¿ª ∂ß AI∞° ≥™∏¶ ¿ﬂ «««œµµ∑œ ∞°¡ﬂƒ° º≥¡§
            MoveComp->AvoidanceWeight = 1.0f;
        }
    }
    if (_invenComponent->GetGunInSlot(0))
    {
        EquipGun(0);
    }
}

void AHellDiver::UnPossessed()
{
    CleanupHeldThrow(true);
    Super::UnPossessed();
}

FTransform  AHellDiver::GetHandSocketTransform() const
{
	USkeletalMeshComponent* mesh = GetMesh();
	if (mesh && mesh->DoesSocketExist(TEXT("cc_weaponbone_r")))
	{
		return mesh->GetSocketTransform(TEXT("cc_weaponbone_r"));
	}
	return GetActorTransform(); // fallback
}

FTransform AHellDiver::GetEquip1SocketTransform() const
{
    USkeletalMeshComponent* mesh = GetMesh();
    if (mesh && mesh->DoesSocketExist(TEXT("cc_pocket01_L")))
    {
        return mesh->GetSocketTransform(TEXT("cc_pocket01_L"));
    }
    return GetActorTransform(); // fallback
}

FTransform AHellDiver::GetEquip2SocketTransform() const
{
    USkeletalMeshComponent* mesh = GetMesh();
    if (mesh && mesh->DoesSocketExist(TEXT("cc_pocket01_R")))
    {
        return mesh->GetSocketTransform(TEXT("cc_pocket01_R"));
    }
    return GetActorTransform(); // fallback
}

FTransform AHellDiver::GetEquip3SocketTransform() const
{
    USkeletalMeshComponent* mesh = GetMesh();
    if (mesh && mesh->DoesSocketExist(TEXT("cc_backpack")))
    {
        return mesh->GetSocketTransform(TEXT("cc_backpack"));
    }
    return GetActorTransform(); // fallback
}

void AHellDiver::SetCollisionState(ECharacterState newState)
{


    switch (newState)
    {
    case ECharacterState::Standing:
    case ECharacterState::Sprinting:
        SetStandingCollisionCamera();
        break;
    case ECharacterState::Crouching:
        SetCrouchingCollisionCamera();
        break;
    case ECharacterState::Proning:
    case ECharacterState::Knockdown:
        SetProningCollisionCamera();
        break;
    case ECharacterState::MAX:
    default:
        break;
    }

}

void AHellDiver::SetCollisionCamera(UCollisionCameraDataAsset data)
{
    

}

void AHellDiver::SetStandingCollisionCamera()
{
    GetCapsuleComponent()->SetCapsuleRadius(_standingStance->_capsuleRadius);
    GetCapsuleComponent()->SetCapsuleHalfHeight(_standingStance->_capsuleHalfHeight);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -_standingStance->_capsuleHalfHeight));
}

void AHellDiver::SetCrouchingCollisionCamera()
{
    GetCapsuleComponent()->SetCapsuleRadius(_crouchingStance->_capsuleRadius);
    GetCapsuleComponent()->SetCapsuleHalfHeight(_crouchingStance->_capsuleHalfHeight);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -_crouchingStance->_capsuleHalfHeight));
    
}

void AHellDiver::SetProningCollisionCamera()
{
    GetCapsuleComponent()->SetCapsuleRadius(_proningStance->_capsuleRadius);
    GetCapsuleComponent()->SetCapsuleHalfHeight(_proningStance->_capsuleHalfHeight);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -_proningStance->_capsuleHalfHeight));
}
