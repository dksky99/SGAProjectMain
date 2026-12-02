#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InputActionValue.h"
#include "Engine/WorldInitializationValues.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNode_StateMachine.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimClassInterface.h"
#include "AnimNodes/AnimNode_RotationOffsetBlendSpace.h"
#include "UObject/UnrealType.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "../Character/PlayerCharacter.h"
#include "../Character/HellDiver/HellDiverStateComponent.h"
#include "../Character/HellDiver/HelldiverAnimLayerInstance.h"
#include "../Character/HellDiver/HellDiverInvenComponent.h"
#include "../CGameInstance.h"
#include "../Gun/GunBase.h"
#include "../Gun/Component/GunAmmoComponent.h"
#include "../Gun/Component/GunFireComponent.h"
#include "../Object/Stratagem/Stratagem.h"
#include "../StratagemComponent.h"
#include "../UI/MiniMapWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionTransitionLockTest, "SGA.Character.Actions.RequestLocks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FActionTransitionLockTest::RunTest(const FString& Parameters)
{
    auto* State = NewObject<UHellDiverStateComponent>();
    const ECharacterState Stances[] = {ECharacterState::Standing, ECharacterState::Crouching, ECharacterState::Proning};
    for (ECharacterState Source : Stances)
    for (ECharacterState Target : Stances)
    {
        if (Source == Target) continue;
        State->Reset();
        State->SetCharacterState(Source);
        State->SetAiming(true);
        bool Accepted = Target == ECharacterState::Crouching ? State->StartCrouch()
            : Target == ECharacterState::Proning ? State->StartProne()
            : Source == ECharacterState::Proning ? State->FinishProne() : State->FinishCrouch();
        TestTrue(TEXT("Each of six posture requests is accepted"), Accepted);
        TestTrue(TEXT("The request locks immediately"), State->IsMotionChanging());
        TestEqual(TEXT("The source is captured before changing stance"), State->GetMotionChangeSource(), Source);
        const bool bStandingCrouch = Source != ECharacterState::Proning && Target != ECharacterState::Proning;
        TestEqual(TEXT("Existing aim can continue only between standing and crouching"), State->IsFocusing(true), bStandingCrouch);
        TestFalse(TEXT("Movement focus still observes the posture lock"), State->IsFocusing());
        const uint32 Token = State->GetMotionChangeId();
        TestFalse(TEXT("Dodge cannot start during a posture change"), State->StartRolling());
        TestFalse(TEXT("Parkour cannot start during a posture change"), State->StartPakour());
        TestFalse(TEXT("Weapon changes cannot start during a posture change"), State->BeginWeaponChange());
        TestFalse(TEXT("Reload cannot start during a posture change"), State->StartReload());
        TestFalse(TEXT("A stale completion cannot release this request"), State->FinishMotionChange(Token - 1));
        TestTrue(TEXT("Matching completion releases this request"), State->FinishMotionChange(Token));
        TestFalse(TEXT("Duplicate completion is ignored"), State->FinishMotionChange(Token));
    }
    State->Reset(); State->SetCharacterState(ECharacterState::Standing);
    TestTrue(TEXT("Weapon change begins"), State->BeginWeaponChange());
    const uint32 WeaponToken = State->GetWeaponChangeId();
    TestFalse(TEXT("Repeated weapon input is rejected"), State->BeginWeaponChange());
    TestFalse(TEXT("Posture change is rejected while changing weapons"), State->StartCrouch());
    TestFalse(TEXT("Dodge is rejected while changing weapons"), State->StartRolling());
    TestFalse(TEXT("Parkour is rejected while changing weapons"), State->StartPakour());
    State->CancelAnimationChanges();
    TestFalse(TEXT("Cancellation releases the weapon lock"), State->IsWeaponChanging());
    TestTrue(TEXT("A new weapon request can start"), State->BeginWeaponChange());
    TestFalse(TEXT("Old callback cannot release a new weapon request"), State->FinishWeaponChange(WeaponToken));
    State->FinishWeaponChange(State->GetWeaponChangeId());
    TestTrue(TEXT("Parkour can start after weapon completion"), State->StartPakour());
    TestFalse(TEXT("Parkour blocks posture"), State->StartProne());
    TestFalse(TEXT("Parkour blocks weapon changes"), State->BeginWeaponChange());
    TestFalse(TEXT("Parkour blocks dodge"), State->StartRolling());
    State->FinishPakour();
    TestFalse(TEXT("A non-dodging character cannot land a dodge"), State->LandDodge());
    TestTrue(TEXT("Dodge can start after parkour"), State->StartRolling());
    TestFalse(TEXT("Ordinary prone input cannot end the airborne dodge"), State->StartProne());
    TestTrue(TEXT("Dodge landing enters prone without a second posture montage"), State->LandDodge());
    TestFalse(TEXT("A duplicate landing cannot take another posture transition"), State->LandDodge());
    TestFalse(TEXT("Dodge did not acquire a posture lock"), State->IsMotionChanging());
    State->FinishRolling(); State->FinishProne();
    State->Dead();
    TestFalse(TEXT("Death clears posture locks"), State->IsMotionChanging());
    TestFalse(TEXT("Dead pawns cannot change weapons"), State->BeginWeaponChange());
    State->SetLifeState(ELifeState::Alive); State->Reset(); State->SetCharacterState(ECharacterState::Standing);
    State->StartSprint(); State->FinishSprint();
    TestFalse(TEXT("Sprint stop does not acquire a posture lock"), State->IsMotionChanging());
    TestTrue(TEXT("Dodge remains available after sprint stop"), State->StartRolling());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionTransitionPlaybackTest, "SGA.Character.Actions.AssetPlayback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
// 무기 몽타주가 블렌드아웃에 들어가도 정상 종료 전에는 교체 상태를 풀지 않는 경로를 검증한다.
bool FActionTransitionPlaybackTest::RunTest(const FString& Parameters)
{
    const UWorld::InitializationValues IVS = UWorld::InitializationValues()
        .AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
        .EnableTraceCollision(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("ActionTransitionPlayback")),
        nullptr, true, ERHIFeatureLevel::Num, &IVS);
    if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    UClass* PawnClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("Actual player Blueprint loads"), PawnClass)) return false;
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags = RF_Transient; Spawn.bDeferConstruction = true; Spawn.bTemporaryEditorActor = true;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    APlayerCharacter* Pawn = World->SpawnActor<APlayerCharacter>(PawnClass, FVector(0,0,100), FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Actual player exists"), Pawn)) return false;
    auto* Mesh = Pawn->GetMesh();
    Mesh->InitAnim(true);
    auto* Anim = Mesh->GetAnimInstance();
    if (!TestNotNull(TEXT("MK5 anim instance initializes"), Anim)) return false;
    const TCHAR* LayerPaths[] = {
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Rifle.ABP_Helldiver_Rifle_C"),
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Pistol.ABP_Helldiver_Pistol_C"),
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Unarmed.ABP_Helldiver_Unarmed_C")};
    const ECharacterState Stances[] = {ECharacterState::Standing, ECharacterState::Crouching, ECharacterState::Proning};
    auto Advance = [&](float Seconds)
    {
        for (int32 Frame = 0; Frame < FMath::CeilToInt(Seconds * 60.f); ++Frame)
        {
            ++GFrameCounter;
            Mesh->TickAnimation(1.f/60.f, false);
            Mesh->RefreshBoneTransforms();
            Pawn->UpdateAnimationChanges();
        }
    };
    for (const TCHAR* Path : LayerPaths)
    {
        UClass* LayerClass = LoadClass<UAnimInstance>(nullptr, Path);
        if (!TestNotNull(TEXT("Weapon layer class loads"), LayerClass)) return false;
        Anim->LinkAnimClassLayers(LayerClass);
        auto* Layer = Cast<UHelldiverAnimLayerInstance>(Anim->GetLinkedAnimLayerInstanceByClass(LayerClass));
        if (!TestNotNull(TEXT("Linked layer initializes"), Layer)) return false;
        for (ECharacterState Source : Stances)
        for (ECharacterState Target : Stances)
        {
            if (Source == Target) continue;
            UAnimSequenceBase* Clip = Layer->SelectStanceTransitionAnimation(Source, Target);
            if (!TestNotNull(TEXT("Actual transition clip exists"), Clip)) return false;
            auto* State = Pawn->GetStateComponent();
            State->Reset(); State->SetCharacterState(Source);
            Advance(.1f);
            if (Target == ECharacterState::Proning) State->StartProne();
            else if (Target == ECharacterState::Crouching) State->StartCrouch();
            else if (Source == ECharacterState::Proning) State->FinishProne();
            else State->FinishCrouch();
            Pawn->PrepareMotionChange();
            TestFalse(TEXT("Posture requests never start a montage"), Anim->IsAnyMontagePlaying());
            TestTrue(TEXT("Lock remains active during playback"), State->IsMotionChanging());
            TestFalse(TEXT("Melee cannot interrupt a managed posture transition"), Pawn->AttackMelee());
            Advance(.05f);
            TestTrue(TEXT("Sequence playback keeps the posture lock until the clip ends"), State->IsMotionChanging());
            TestFalse(TEXT("The graph consumes its pending transition request"), Cast<UCharacterAnimInstance>(Anim)->_stanceTransitionRequested);
            TestFalse(TEXT("No posture montage is playing during the transition"), Anim->IsAnyMontagePlaying());
            TestTrue(TEXT("AO fades during the transition sequence"),
                Layer->_actionAimAlpha > 0.f && Layer->_actionAimAlpha < 1.f);
            bool FoundAO = false;
            for (FStructProperty* Property : IAnimClassInterface::GetFromClass(Layer->GetClass())->GetAnimNodeProperties())
            {
                if (Property->Struct == FAnimNode_RotationOffsetBlendSpace::StaticStruct())
                {
                    FoundAO = true;
                    auto* AO = Property->ContainerPtrToValuePtr<FAnimNode_RotationOffsetBlendSpace>(Layer);
                    TestTrue(TEXT("The actual AO node receives a partial alpha during the fade"),
                        AO->Alpha > 0.f && AO->Alpha < 1.f);
                }
            }
            TestTrue(TEXT("The real linked layer contains the AO node"), FoundAO);
            Advance(Clip->GetPlayLength() + .5f);
            TestFalse(TEXT("Sequence completion releases posture lock"), State->IsMotionChanging());
            TestEqual(TEXT("AO is restored after the transition"), Layer->_actionAimAlpha, 1.f);
        }
    }
    for (int32 Slot : {0,1,2})
    for (bool Equip : {false,true})
    {
        auto* Clip = Pawn->GetWeaponChangeAnimation(Slot, Equip);
        if (!TestNotNull(TEXT("Retargeted weapon transition clip exists"), Clip)) return false;
        auto* State = Pawn->GetStateComponent();
        State->Reset(); State->SetCharacterState(ECharacterState::Standing);
        State->BeginWeaponChange();
        Pawn->_pendingSwitchIndex = Slot;
        State->SetEquipIndex(Slot);
        Pawn->_playingWeaponChangeId = State->GetWeaponChangeId();
        if (!TestTrue(TEXT("Weapon phase plays on UpperBody slot"), Pawn->PlayWeaponChangePhase(Equip, State->GetWeaponChangeId()))) return false;
        // End an equip phase naturally; interrupt a holster phase before inventory commit.
        if (!Equip) Anim->Montage_Stop(.05f, Pawn->_weaponChangeMontage);
        Advance(Clip->GetPlayLength() + .5f);
        TestFalse(TEXT("Weapon phase completion/interruption releases lock"), State->IsWeaponChanging());
    }
    auto* State = Pawn->GetStateComponent();

    // Exercise the normal input handlers, with inventory populated but without
    // running the rest of the mission, weapon FX or viewport setup.
    auto* GameInstance = NewObject<UCGameInstance>(World);
    World->SetGameInstance(GameInstance);
    GameInstance->SetGamePhase(EGamePhase::InMission);
    auto* Inventory = Pawn->GetInvenComponent();
    auto SetObject = [](UObject* Target, const TCHAR* Name, UObject* Value)
    {
        FindFProperty<FObjectPropertyBase>(Target->GetClass(), FName(Name))
            ->SetObjectPropertyValue_InContainer(Target, Value);
    };
    SetObject(Inventory, TEXT("_hellDiver"), Pawn);
    auto MakeGun = [&](const TCHAR* Path, EGunSlotType Slot)
    {
        UClass* GunClass = LoadClass<AGunBase>(nullptr, Path);
        AGunBase* Gun = GunClass ? World->SpawnActor<AGunBase>(GunClass, FVector::ZeroVector, FRotator::ZeroRotator, Spawn) : nullptr;
        if (!Gun)
            return Gun;

        auto* GunData = FindFProperty<FStructProperty>(AGunBase::StaticClass(), TEXT("_gunData"))
            ->ContainerPtrToValuePtr<FGunData>(Gun);
        GunData->_slotType = Slot;
        auto* Fire = NewObject<UGunFireComponent>(Gun);
        Fire->RegisterComponent();
        SetObject(Fire, TEXT("_gun"), Gun);
        SetObject(Gun, TEXT("_fireComp"), Fire);
        SetObject(Gun, TEXT("_ammoComp"), NewObject<UGunAmmoComponent>(Gun));
        Gun->SetOwner(Pawn);
        Gun->InitializeGun();
        Inventory->SetGun(Gun);
        return Gun;
    };
    AGunBase* Rifle = MakeGun(TEXT("/Game/Blueprints/Gun/Assault_Rifle/BP_AR_P_Liberator.BP_AR_P_Liberator_C"), EGunSlotType::Primary);
    AGunBase* Pistol = MakeGun(TEXT("/Game/Blueprints/Gun/Pistol/BP_Pt_Peacemaker.BP_Pt_Peacemaker_C"), EGunSlotType::Secondary);
    if (!TestNotNull(TEXT("Liberator loads"), Rifle) || !TestNotNull(TEXT("Peacemaker loads"), Pistol))
        return false;
    Pawn->EquipGun(0);
    State->SetEquipIndex(0);
    Pawn->TryChangeLayer(0);
    const FInputActionValue Pressed(true);
    Pawn->SwitchWeapon2(Pressed);
    UAnimMontage* Holster = Pawn->_weaponChangeMontage;
    const int32 HolsterId = Pawn->_weaponChangeMontageInstanceId;
    if (!TestNotNull(TEXT("Input 2 starts putting the rifle away"), Holster))
        return false;

    // Advance until the engine removes the holster from its active map but
    // still holds the blending instance. Keep ticking the game's watchdog.
    bool SawHolsterBlendOut = false;
    for (int32 Frame = 0; Frame < 180 && !SawHolsterBlendOut; ++Frame)
    {
        Advance(1.f / 60.f);
        SawHolsterBlendOut = !Anim->Montage_IsActive(Holster) && Anim->GetMontageInstanceForID(HolsterId);
    }
    TestTrue(TEXT("The rifle enters normal blend-out"), SawHolsterBlendOut);
    TestTrue(TEXT("The weapon request survives normal blend-out"), State->IsWeaponChanging());
    TestEqual(TEXT("The rifle stays equipped until holster ends"), Inventory->GetEquippedGun(), Rifle);
    Advance(4.f);
    TestEqual(TEXT("Input 2 equips the pistol"), Inventory->GetEquippedGun(), Pistol);
    TestEqual(TEXT("The pistol is attached to the hand"), Pistol->GetRootComponent()->GetAttachSocketName(), FName(TEXT("cc_weaponbone_r_socket")));
    TestFalse(TEXT("Pistol equip completion unlocks input"), State->IsWeaponChanging());

    Pawn->SwitchWeapon1(Pressed);
    Advance(4.f);
    TestEqual(TEXT("Input 1 equips the rifle again"), Inventory->GetEquippedGun(), Rifle);
    TestFalse(TEXT("Rifle equip completion unlocks input"), State->IsWeaponChanging());

    Pawn->SwitchWeapon2(Pressed);
    TestEqual(TEXT("A new holster request targets the pistol slot"), Pawn->_pendingSwitchIndex, 1);
    if (TestNotNull(TEXT("A second pistol request starts"), Pawn->_weaponChangeMontage))
        Anim->Montage_Stop(.1f, Pawn->_weaponChangeMontage);
    Advance(.3f);
    TestEqual(TEXT("Interrupting holster keeps the rifle equipped"), Inventory->GetEquippedGun(), Rifle);
    TestFalse(TEXT("Interrupting holster unlocks input"), State->IsWeaponChanging());
    Pawn->SwitchWeapon2(Pressed);
    Advance(4.f);
    TestEqual(TEXT("A new request succeeds after an interruption"), Inventory->GetEquippedGun(), Pistol);

    // Existing authored montages must not be passed to the dynamic-montage wrapper.
    UAnimSequenceBase* WeaponClip = Pawn->GetWeaponChangeAnimation(1, true);
    auto* Authored = Cast<UAnimMontage>(WeaponClip);
    if (!Authored && WeaponClip)
        Authored = UAnimMontage::CreateSlotAnimationAsDynamicMontage(WeaponClip, TEXT("UpperBody"), .1f, .1f, 1.f, 1);
    if (!TestNotNull(TEXT("An UpperBody montage is available"), Authored)) return false;
    TestEqual(TEXT("Authored montages play directly without a second wrapper"), Pawn->PlayChangeAnimation(Authored, TEXT("UpperBody")), Authored);
    Anim->Montage_Stop(0.f, Authored);
    Advance(.1f);
    // Bring up only the existing gameplay components. This world intentionally has no scene capturer.
    Pawn->RegisterAllComponents();
    auto* StateLifecycle = static_cast<UActorComponent*>(State);
    StateLifecycle->BeginPlay();
    ON_SCOPE_EXIT { StateLifecycle->EndPlay(EEndPlayReason::RemovedFromWorld); };
    SetObject(Pawn, TEXT("_minimapWidget"), NewObject<UMiniMapWidget>(Pawn));
    Pawn->OpenMap();
    TestTrue(TEXT("Tab opens the map without a scene capturer"), State->IsCheckingMap());
    TestTrue(TEXT("The map uses the unarmed weapon state"), State->GetWeaponState() == EWeaponType::None);
    TestNull(TEXT("The pistol leaves the equipped slot while the map is open"), Inventory->GetEquippedGun());
    Pawn->SwitchWeapon1(Pressed);
    TestNull(TEXT("Weapon hotkeys do not equip over the map"), Inventory->GetEquippedGun());
    Pawn->OpenMap();
    Advance(4.f);
    TestFalse(TEXT("Tab closes the map without a scene capturer"), State->IsCheckingMap());
    TestEqual(TEXT("Closing the map restores the same pistol"), Inventory->GetEquippedGun(), Pistol);

    Pawn->BeginStratagemInputMode(Pressed);
    TestTrue(TEXT("Ctrl opens stratagem input"), State->IsInputtingStratagem());
    TestTrue(TEXT("Stratagem input uses the unarmed weapon state"), State->GetWeaponState() == EWeaponType::None);
    TestNull(TEXT("Ctrl holsters the equipped pistol"), Inventory->GetEquippedGun());
    auto* UnarmedLayer = LoadClass<UAnimInstance>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Unarmed.ABP_Helldiver_Unarmed_C"));
    if (TestNotNull(TEXT("The unarmed layer exists"), UnarmedLayer))
        TestNotNull(TEXT("Ctrl links the unarmed animation layer"), Anim->GetLinkedAnimLayerInstanceByClass(UnarmedLayer));
    Pawn->SwitchWeapon1(Pressed);
    Pawn->EquipGrenade();
    TestNull(TEXT("Equipment hotkeys do not equip over the stratagem menu"), Inventory->GetEquippedGun());
    TestNull(TEXT("Grenade hotkey leaves the stratagem input hand empty"), Pawn->GetHeldThrowable());
    Pawn->EndStratagemInputMode(FInputActionValue(false));
    Advance(4.f);
    TestFalse(TEXT("Releasing Ctrl cancels the input mode"), State->IsInputtingStratagem());
    TestEqual(TEXT("Canceling Ctrl restores the same pistol"), Inventory->GetEquippedGun(), Pistol);

    Pawn->_curGrenade = 2;
    Pawn->EquipGrenade();
    auto* FirstGrenade = Pawn->GetHeldThrowable();
    if (!TestNotNull(TEXT("Slot 4 loads a grenade"), FirstGrenade)) return false;
    TestNull(TEXT("The firearm is stowed in grenade mode"), Inventory->GetEquippedGun());
    Pawn->OpenMap();
    TestTrue(TEXT("Opening the map suspends the grenade mode"), State->GetWeaponState() == EWeaponType::None);
    Pawn->OpenMap();
    TestEqual(TEXT("Closing the map restores the same grenade"), Pawn->GetHeldThrowable(), FirstGrenade);
    TestTrue(TEXT("Closing the map restores grenade mode"), State->GetWeaponState() == EWeaponType::Grenade);

    auto* Stratagems = Pawn->FindComponentByClass<UStratagemComponent>();
    auto* SlotsProperty = FindFProperty<FArrayProperty>(UStratagemComponent::StaticClass(), TEXT("StratagemSlots"));
    if (!TestNotNull(TEXT("The player has a stratagem component"), Stratagems) || !SlotsProperty) return false;
    FScriptArrayHelper Slots(SlotsProperty, SlotsProperty->ContainerPtrToValuePtr<void>(Stratagems));
    Slots.EmptyValues();
    Slots.AddValues(2);
    auto* Slot = reinterpret_cast<FStratagemSlot*>(Slots.GetRawPtr(0));
    auto* UnrelatedSlot = reinterpret_cast<FStratagemSlot*>(Slots.GetRawPtr(1));
    UnrelatedSlot->MaxCharges = UnrelatedSlot->CurrentCharges = 2;
    Slot->StratagemClass = LoadClass<AStratagem>(nullptr,
        TEXT("/Game/Blueprints/Object/Stratagem/BP_OrbitalPrecisionStrikeStratagem.BP_OrbitalPrecisionStrikeStratagem_C"));
    if (!TestNotNull(TEXT("The Orbital Precision Strike Blueprint exists"), Slot->StratagemClass.Get())) return false;
    const auto& Combo = Slot->StratagemClass->GetDefaultObject<AStratagem>()->GetInputSequence();
    if (!TestTrue(TEXT("The authored stratagem has a control sequence"), !Combo.IsEmpty())) return false;
    Slot->MaxCharges = Slot->CurrentCharges = 2;
    Slot->Cooldown = 0.f;
    const auto EquipThroughCtrl = [&]()
    {
        Pawn->BeginStratagemInputMode(Pressed);
        for (const FKey& Key : Combo)
        {
            if (Key == EKeys::W) Pawn->OnStrataKeyW(Pressed);
            else if (Key == EKeys::A) Pawn->OnStrataKeyA(Pressed);
            else if (Key == EKeys::S) Pawn->OnStrataKeyS(Pressed);
            else if (Key == EKeys::D) Pawn->OnStrataKeyD(Pressed);
            else AddError(FString::Printf(TEXT("Unexpected authored stratagem key: %s"), *Key.ToString()));
        }
        Pawn->EndStratagemInputMode(FInputActionValue(false));
        TestTrue(TEXT("Releasing Ctrl after a combo keeps the equipped device"),
            State->GetWeaponState() == EWeaponType::StratagemDevice);
        TestNull(TEXT("The original gun stays holstered until the device is thrown"), Inventory->GetEquippedGun());
    };

    const auto ThrowOnce = [&]()
    {
        Pawn->StartFiring(Pressed);
        Pawn->StopFiring(FInputActionValue(false));
        TestTrue(TEXT("Release starts the authored throwing montage"), Pawn->IsThrowInProgress());
        Advance(4.f);
        TestFalse(TEXT("Throw completion releases its action lock"), Pawn->IsThrowInProgress() || State->IsActing());
    };

    // Substituting one unprimed grenade with a stratagem spends only the stratagem.
    Pawn->BeginStratagemInputMode(Pressed);
    TestTrue(TEXT("Ctrl hides an unprimed grenade"), FirstGrenade->IsHidden());
    Pawn->EndStratagemInputMode(FInputActionValue(false));
    TestEqual(TEXT("Canceling Ctrl restores the same grenade"), Pawn->GetHeldThrowable(), FirstGrenade);
    TestFalse(TEXT("The restored grenade is visible"), FirstGrenade->IsHidden());
    EquipThroughCtrl();
    TestTrue(TEXT("A stratagem can temporarily replace an unprimed grenade"), State->GetWeaponState() == EWeaponType::StratagemDevice);
    Pawn->BeginStratagemInputMode(Pressed);
    TestFalse(TEXT("A held device keeps Ctrl from selecting a different slot"), State->IsInputtingStratagem());
    Stratagems->SelectStratagem(1); // A later selection must not redirect the held beacon's cost.
    ThrowOnce();
    TestEqual(TEXT("Throwing a held beacon does not spend the later-selected slot"), UnrelatedSlot->CurrentCharges, 2);
    TestTrue(TEXT("Throwing a stratagem restores the prior grenade mode"), State->GetWeaponState() == EWeaponType::Grenade);
    TestEqual(TEXT("The grenade stock was not consumed by the stratagem"), int32(Pawn->_curGrenade), 2);
    TestEqual(TEXT("The stratagem charge is spent once"), Slot->CurrentCharges, 1);

    auto* GrenadeAfterStratagem = Pawn->GetHeldThrowable();
    Pawn->StartFiring(Pressed);
    Pawn->CancelFiring(FInputActionValue(false));
    Pawn->StopFiring(FInputActionValue(false));
    TestFalse(TEXT("A canceled press cannot release a grenade through a late completion"), Pawn->IsThrowInProgress());
    TestTrue(TEXT("The cancelled throw still holds a lit grenade"), State->IsCookingGrenade());
    TestEqual(TEXT("A cancelled press leaves the item in the same hand"), Pawn->GetHeldThrowable(), GrenadeAfterStratagem);
    ThrowOnce();
    TestEqual(TEXT("The first grenade spends exactly one item"), int32(Pawn->_curGrenade), 1);
    TestNotNull(TEXT("The next grenade is already held"), Pawn->GetHeldThrowable());
    TestTrue(TEXT("The replacement is a new actor"), Pawn->GetHeldThrowable() != GrenadeAfterStratagem);
    ThrowOnce();
    TestEqual(TEXT("The second throw spends the last grenade"), int32(Pawn->_curGrenade), 0);
    TestNull(TEXT("The empty grenade slot leaves the hand clear"), Pawn->GetHeldThrowable());
    TestEqual(TEXT("The last grenade restores the pistol"), Inventory->GetEquippedGun(), Pistol);
    TestEqual(TEXT("Grenades do not spend the selected stratagem"), Slot->CurrentCharges, 1);

    EquipThroughCtrl();
    ThrowOnce();
    TestEqual(TEXT("Throwing a stratagem restores the prior gun slot"), Inventory->GetEquippedGun(), Pistol);
    TestEqual(TEXT("The second stratagem charge is spent once"), Slot->CurrentCharges, 0);
    State->SetWeaponState(EWeaponType::Grenade);
    Pawn->StartFiring(Pressed);
    TestFalse(TEXT("A stale grenade mode with an empty hand cannot start cooking"), State->IsCookingGrenade());
    State->SetWeaponState(EWeaponType::Gun);

    // Exercise both conduit branches. No actor tick or movement-input simulation is used.
    const int32 Machine = Anim->GetStateMachineIndex(TEXT("Locomotion"));
    auto* RuntimeMachine=const_cast<FAnimNode_StateMachine*>(Anim->GetStateMachineInstance(Machine));
    if (!TestNotNull(TEXT("The actual locomotion machine exists"), RuntimeMachine)) return false;
    const int32 OriginalMaxTransitions=RuntimeMachine->MaxTransitionsPerFrame;
    // In this transient fixture, observe each decision separately. Otherwise Cycle
    // may immediately proceed to Stop in the same frame because no input is simulated.
    RuntimeMachine->MaxTransitionsPerFrame=1;
    for (bool Moving : {false, true})
    {
        State->Reset(); State->SetCharacterState(ECharacterState::Standing);
        Pawn->GetCharacterMovement()->Velocity = FVector::ZeroVector;
        Advance(.2f);
        State->StartCrouch(); Pawn->PrepareMotionChange();
        bool SawTransition=false, SawReturn=false;
        FString History; FName Previous;
        for (int32 Frame=0; Frame<600 && !SawReturn; ++Frame)
        {
            Pawn->GetCharacterMovement()->Velocity = Moving ? FVector(200.f,0.f,0.f) : FVector::ZeroVector;
            Advance(1.f/60.f);
            const FName Name=Anim->GetCurrentStateName(Machine);
            if (Name!=Previous) { History+=Name.ToString()+TEXT(" "); Previous=Name; }
            SawTransition |= Name==TEXT("StanceTransition");
            if (SawTransition && Name==(Moving ? TEXT("Cycle") : TEXT("Idle"))) SawReturn=true;
        }
        TestTrue(TEXT("The request entered the new stance layer"), SawTransition);
        TestTrue(Moving ? TEXT("Moving completion returns through the conduit to Cycle") : TEXT("Stationary completion returns through the conduit to Idle"), SawReturn);
        TestFalse(TEXT("Conduit return leaves no posture lock"), State->IsMotionChanging());
        if (!SawReturn) AddError(FString::Printf(TEXT("Return history=%s moving=%d actualMoving=%d complete=%d velocity=%s"),*History,Moving,Cast<UCharacterAnimInstance>(Anim)->_stanceTransitionMoving,Cast<UCharacterAnimInstance>(Anim)->_stanceTransitionComplete,*Pawn->GetVelocity().ToString()));
    }
    RuntimeMachine->MaxTransitionsPerFrame=OriginalMaxTransitions;
    Pawn->GetCharacterMovement()->Velocity = FVector::ZeroVector;
    State->Reset(); State->SetCharacterState(ECharacterState::Standing); State->StartProne();
    Pawn->PrepareMotionChange();
    Advance(.05f);
    State->CancelAnimationChanges();
    Advance(.3f);
    TestFalse(TEXT("Interrupted stance playback releases lock"), State->IsMotionChanging());
    State->Reset(); State->SetCharacterState(ECharacterState::Standing); State->StartCrouch();
    Pawn->PrepareMotionChange();
    Mesh->SetAnimInstanceClass(nullptr);
    Pawn->UpdateAnimationChanges();
    TestFalse(TEXT("Anim instance removal clears pending locks"), State->IsMotionChanging());
    return true;
}
#endif
