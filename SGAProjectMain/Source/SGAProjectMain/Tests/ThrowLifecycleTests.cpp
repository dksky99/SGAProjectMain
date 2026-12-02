#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "EngineUtils.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"
#include "../Character/HellDiver/HellDiver.h"
#include "../Object/Explosive/Grenade/TimedGrenadeBase.h"
#include "../Object/Stratagem/Stratagem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThrowLifecycleTest, "SGA.Character.Actions.ThrowLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FThrowLifecycleTest::RunTest(const FString& Parameters)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false)
        .ShouldSimulatePhysics(false).SetTransactional(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
        MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("ThrowLifecycle")), nullptr, true,
        ERHIFeatureLevel::Num, &Settings);
    if (!TestNotNull(TEXT("Throw preview world"), World))
        return false;
    GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AHellDiver* Diver = World->SpawnActor<AHellDiver>(FVector(5000, 0, 100), FRotator::ZeroRotator, Params);
    if (!TestNotNull(TEXT("Throwing character"), Diver))
        return false;
    UClass* PlayerClass = LoadClass<AHellDiver>(nullptr,
        TEXT("/Game/Blueprints/HellDiver/BP_HellDiver_MK2.BP_HellDiver_MK2_C"));
    if (!TestNotNull(TEXT("Player mesh fixture class"), PlayerClass))
        return false;
    Diver->GetMesh()->SetSkeletalMesh(PlayerClass->GetDefaultObject<AHellDiver>()->GetMesh()->GetSkeletalMeshAsset());

    const auto AdvanceTimers = [&](float Seconds)
    {
        ++GFrameCounter;
        World->GetTimerManager().Tick(Seconds);
    };
    const auto* Fuse = FindFProperty<FFloatProperty>(ATimedGrenadeBase::StaticClass(), TEXT("_totalFuseTime"));
    const auto* Payload = FindFProperty<FClassProperty>(AStratagem::StaticClass(), TEXT("_objectToSpawn"));
    const auto* Delay = FindFProperty<FFloatProperty>(AStratagem::StaticClass(), TEXT("_deployDelay"));
    const auto* Kind = FindFProperty<FEnumProperty>(AStratagem::StaticClass(), TEXT("_type"));
    const auto* Lifetime = FindFProperty<FFloatProperty>(AThrowable::StaticClass(), TEXT("_lifeTime"));
    if (!TestTrue(TEXT("Fixture has fuse, payload and timing settings"), Fuse && Payload && Delay && Kind && Lifetime))
        return false;

    Params.Owner = Diver;
    Params.Instigator = Diver;
    auto SpawnGrenade = [&]()
    {
        auto* Grenade = World->SpawnActor<ATimedGrenadeBase>(FVector(0, 0, 3000), FRotator::ZeroRotator, Params);
        Fuse->SetPropertyValue_InContainer(Grenade, .2f);
        Grenade->AttachToHand(TEXT("cc_weaponbone_r_socket"));
        Grenade->SetActorLocation(FVector(0, 0, 3000));
        return Grenade;
    };
    ATimedGrenadeBase* Held = SpawnGrenade();
    AdvanceTimers(.3f);
    TestTrue(TEXT("An unprimed grenade never starts its fuse"), IsValid(Held));
    Held->StartCookingGrenade();
    AdvanceTimers(.13f);
    Held->StartCookingGrenade();
    AdvanceTimers(.13f);
    TestFalse(TEXT("A held fuse expires without input and a second press does not restart it"), IsValid(Held));

    ATimedGrenadeBase* Thrown = SpawnGrenade();
    Thrown->StartCookingGrenade();
    AdvanceTimers(.13f);
    TestTrue(TEXT("A lit grenade launches through the shared movement path"), Thrown->Throw(FVector::ForwardVector));
    TestTrue(TEXT("The projectile receives the preview velocity"),
        Thrown->GetProjectileMovement()->Velocity.Equals(Thrown->GetThrowVelocity(FVector::ForwardVector)));
    AdvanceTimers(.13f);
    TestFalse(TEXT("Launching keeps the original fuse deadline"), IsValid(Thrown));

    auto* Surface = World->SpawnActor<AActor>();
    auto* Block = NewObject<UBoxComponent>(Surface);
    Surface->SetRootComponent(Block);
    Block->SetCollisionProfileName(TEXT("BlockAll"));
    Block->SetBoxExtent(FVector(10, 200, 500));
    Block->RegisterComponent();

    const auto* HeldProperty = FindFProperty<FObjectPropertyBase>(AHellDiver::StaticClass(), TEXT("_heldThrowable"));
    const auto* SplineProperty = FindFProperty<FObjectPropertyBase>(AHellDiver::StaticClass(), TEXT("_trajectorySpline"));
    if (!TestTrue(TEXT("Fixture has a held item and a trajectory spline"), HeldProperty && SplineProperty))
        return false;
    auto* Spline = Cast<USplineComponent>(SplineProperty->GetObjectPropertyValue_InContainer(Diver));
    if (!TestNotNull(TEXT("Trajectory spline"), Spline))
        return false;
    auto* Preview = SpawnGrenade();
    Preview->GetMesh()->SetCollisionObjectType(ECC_WorldDynamic);
    Preview->GetMesh()->SetCollisionResponseToAllChannels(ECR_Block);
    HeldProperty->SetObjectPropertyValue_InContainer(Diver, Preview);
    Block->SetWorldLocation(FVector(300, 0, 3100));
    Diver->UpdateThrowSpline();
    const int32 EndIndex = Spline->GetNumberOfSplinePoints() - 1;
    const FVector CurveEnd = Spline->GetLocationAtSplinePoint(EndIndex, ESplineCoordinateSpace::World);
    TestTrue(TEXT("The throw preview ends at the first blocking wall"),
        EndIndex > 0 && CurveEnd.X > 200.f && CurveEnd.X < 300.f);
    HeldProperty->SetObjectPropertyValue_InContainer(Diver, nullptr);
    Preview->Destroy();

    const auto SpawnBeacon = [&]()
    {
        auto* Beacon = World->SpawnActor<AStratagem>(FVector(0, 0, 3000), FRotator::ZeroRotator, Params);
        Payload->SetObjectPropertyValue_InContainer(Beacon, AStaticMeshActor::StaticClass());
        Kind->GetUnderlyingProperty()->SetIntPropertyValue(Kind->ContainerPtrToValuePtr<void>(Beacon),
            static_cast<uint64>(EStratagemType::Supply));
        Delay->SetPropertyValue_InContainer(Beacon, .1f);
        Lifetime->SetPropertyValue_InContainer(Beacon, .5f);
        Beacon->AttachToHand(TEXT("cc_weaponbone_r_socket"));
        return Beacon;
    };
    const auto CountPayloads = [&](const AStratagem* Beacon, FVector* SpawnLocation = nullptr)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->GetOwner() == Beacon)
            {
                ++Count;
                if (SpawnLocation)
                    *SpawnLocation = It->GetActorLocation();
            }
        }
        return Count;
    };

    auto* Beacon = SpawnBeacon();
    const FVector Landing(100, 200, 300);
    FHitResult GroundHit(Surface, Block, Landing, FVector::UpVector);
    GroundHit.bBlockingHit = true;
    GroundHit.ImpactPoint = Landing;
    GroundHit.ImpactNormal = FVector::UpVector;
    Beacon->OnHit(Beacon->GetMesh(), Surface, Block, FVector::ZeroVector, GroundHit);
    TestEqual(TEXT("A held beacon does not deploy on contact"), CountPayloads(Beacon), 0);
    TestTrue(TEXT("A held beacon can launch"), Beacon->Throw(FVector::ForwardVector));
    FHitResult WallHit(Surface, Block, Landing, FVector::ForwardVector);
    WallHit.bBlockingHit = true;
    WallHit.ImpactNormal = FVector::ForwardVector;
    Beacon->OnHit(Beacon->GetMesh(), Surface, Block, FVector::ZeroVector, WallHit);
    Block->SetCollisionObjectType(ECC_WorldDynamic);
    Beacon->OnHit(Beacon->GetMesh(), Surface, Block, FVector::ZeroVector, GroundHit);
    AdvanceTimers(.2f);
    TestEqual(TEXT("A wall and movable-channel surface do not deploy a beacon"), CountPayloads(Beacon), 0);
    Block->SetCollisionObjectType(ECC_WorldStatic);
    Beacon->OnHit(Beacon->GetMesh(), Surface, Block, FVector::ZeroVector, GroundHit);
    Beacon->OnHit(Beacon->GetMesh(), Surface, Block, FVector::ZeroVector, GroundHit);
    TestEqual(TEXT("Supply waits for its deployment delay"), CountPayloads(Beacon), 0);
    Block->SetWorldLocation(FVector(500, 500, 0));
    AdvanceTimers(.2f);
    Beacon->DeployStratagem();
    FVector PayloadLocation = FVector::ZeroVector;
    TestEqual(TEXT("Repeated hit and deployment callbacks spawn one payload"), CountPayloads(Beacon, &PayloadLocation), 1);
    TestEqual(TEXT("The payload uses the frozen hit location"), PayloadLocation, Landing + FVector(0, 0, 1500));

    auto* Target = World->SpawnActor<ACharacter>(FVector(1000, 0, 300), FRotator::ZeroRotator, FActorSpawnParameters());
    if (!TestNotNull(TEXT("The moving character target"), Target))
        return false;

    const auto HitCharacter = [](AStratagem* Device, ACharacter* Character)
    {
        FHitResult Hit(Character, Character->GetCapsuleComponent(), Device->GetActorLocation(), -FVector::ForwardVector);
        Hit.bBlockingHit = true;
        Hit.ImpactPoint = Device->GetActorLocation();
        Hit.ImpactNormal = -FVector::ForwardVector;
        Device->OnHit(Device->GetMesh(), Character, Character->GetCapsuleComponent(), FVector::ZeroVector, Hit);
    };
    auto* Attached = SpawnBeacon();
    TestTrue(TEXT("A character-targeted beacon launches"), Attached->Throw(FVector::ForwardVector));
    HitCharacter(Attached, Diver);
    TestNull(TEXT("The beacon ignores its thrower"), Attached->GetAttachParentActor());
    Attached->SetActorLocation(Target->GetActorLocation() + FVector(-40, 0, 10));
    HitCharacter(Attached, Target);
    TestEqual(TEXT("A direct side hit anchors the beacon on the character"), Attached->GetAttachParentActor(), static_cast<AActor*>(Target));
    TestEqual(TEXT("The attached beacon still waits for the call-in"), CountPayloads(Attached), 0);

    const FVector PreviousBeaconLocation = Attached->GetActorLocation();
    const FVector TargetMotion(200, 100, 0);
    Target->AddActorWorldOffset(TargetMotion);
    const FVector LaunchPoint = Attached->GetActorLocation();
    TestEqual(TEXT("The attached beacon moves with the character"), LaunchPoint, PreviousBeaconLocation + TargetMotion);
    AdvanceTimers(.2f);
    Target->AddActorWorldOffset(FVector(100, 0, 0));
    TestNull(TEXT("The beacon has a fixed world location once the pod starts falling"), Attached->GetAttachParentActor());
    TestEqual(TEXT("Exactly one pod drops for the moving character"), CountPayloads(Attached, &PayloadLocation), 1);
    TestEqual(TEXT("Pod spawn uses the beacon location at deployment"), PayloadLocation, LaunchPoint + FVector(0, 0, 1500));

    auto* RemovedTargetBeacon = SpawnBeacon();
    TestTrue(TEXT("The next beacon launches"), RemovedTargetBeacon->Throw(FVector::ForwardVector));
    RemovedTargetBeacon->SetActorLocation(Target->GetActorLocation() + FVector(-40, 0, 10));
    HitCharacter(RemovedTargetBeacon, Target);
    Target->AddActorWorldOffset(FVector(200, -100, 0));
    const FVector LastContact = RemovedTargetBeacon->GetActorLocation();
    Target->Destroy();
    AdvanceTimers(.2f);
    TestEqual(TEXT("Losing the target before call-in still spawns one pod"),
        CountPayloads(RemovedTargetBeacon, &PayloadLocation), 1);
    TestEqual(TEXT("The pod uses the last contact position after target removal"), PayloadLocation, LastContact + FVector(0, 0, 1500));

    auto* Missed = SpawnBeacon();
    TestTrue(TEXT("A missed beacon launches"), Missed->Throw(FVector::ForwardVector));
    AdvanceTimers(.7f);
    TestFalse(TEXT("The unlanded beacon expires"), IsValid(Missed));
    return !HasAnyErrors();
}

#endif

