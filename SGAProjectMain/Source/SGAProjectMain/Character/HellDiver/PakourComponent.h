// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PakourComponent.generated.h"


UENUM(BlueprintType)
enum class EVaultType_C :uint8
{
	OneHandVault,
	TwoHandVault,
	FrontFlip,
	Vault,
	LowMantle,
	HighMantle

};


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
// 트래버설 후보를 한 곳에서 구성해 검사한 경로와 실제 몽타주가 쓰는 도착점이 일치하게 한다.
class SGAPROJECTMAIN_API UPakourComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	UPakourComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UFUNCTION(BlueprintCallable)
    void TriggerPakour();

    UFUNCTION(BlueprintCallable, Category = "My Events")
    void TryVault(EVaultType_C Type);

    void UpdateHandIKLocation();

private:
    friend class FParkourTraversalTest;

    struct FTraversal
    {
        EVaultType_C Type = EVaultType_C::Vault;
        FVector EntryFeet = FVector::ZeroVector;
        FVector LandingFeet = FVector::ZeroVector;
        FVector Approach = FVector::ForwardVector;
    };

    void Initialize();
    bool FindTraversal(FTraversal& Out) const;
    bool FindTraversalLanding(const FHitResult& Wall, const FVector& IntoWall, double GroundZ, FTraversal& Out) const;
    bool FindWalkableFloor(const FVector& XY, double TopZ, double BottomZ, FHitResult& Floor,
        class UPrimitiveComponent* Surface = nullptr) const;
    bool IsCapsuleClear(const FVector& Center) const;
    bool IsPathClear(const FVector& Start, const FVector& End) const;
    UAnimMontage* ResolveTraversalMontage(UAnimMontage* Source);
    void StartTraversal(const FTraversal& Traversal);
    void OnTraversalEnded(UAnimMontage* Montage, bool bInterrupted, uint32 Request);
    void FinishTraversal(bool bInterrupted);

    // 발밑 지면과 장애물 상단의 높이 차이(cm). 일반 보행 단차 이하는 이동 컴포넌트가 처리한다.
    UPROPERTY(EditAnywhere, Category = "Parkour|Height", meta = (ClampMin = "0.0", Units = "cm"))
    float MaxVaultHeight = 110.f;

    UPROPERTY(EditAnywhere, Category = "Parkour|Height", meta = (ClampMin = "0.0", Units = "cm"))
    float MaxLowMantleHeight = 140.f;

    UPROPERTY(EditAnywhere, Category = "Parkour|Height", meta = (ClampMin = "0.0", Units = "cm"))
    float MaxHighMantleHeight = 200.f;

    FRotator _wallRotation = FRotator::ZeroRotator;
    FTraversal ActiveTraversal;
    TWeakObjectPtr<UAnimInstance> AnimationHost;
    UPROPERTY(Transient)
    TObjectPtr<UAnimMontage> ActiveMontage;
    UPROPERTY(Transient)
    TMap<TObjectPtr<UAnimMontage>, TObjectPtr<UAnimMontage>> ParkourMontages;
    int32 MontageInstanceId = INDEX_NONE;
    uint32 TraversalRequest = 0;
    FVector StartCenter = FVector::ZeroVector;
    float SavedRootMotionScale = 1.f;
    ECollisionEnabled::Type SavedCollision = ECollisionEnabled::QueryAndPhysics;

	UPROPERTY(BlueprintReadOnly, Category = "Cache", meta = (AllowPrivateAccess = "true"))
	class AHellDiver* _ownerCharacter;

	UPROPERTY(BlueprintReadOnly, Category = "Cache", meta = (AllowPrivateAccess = "true"))
	class UCharacterMovementComponent* _movement;

	UPROPERTY(BlueprintReadOnly, Category = "Cache", meta = (AllowPrivateAccess = "true"))
	class USkeletalMeshComponent* _mesh;

	UPROPERTY(BlueprintReadOnly, Category = "Cache", meta = (AllowPrivateAccess = "true"))
	class UCapsuleComponent* _capsule;

	UPROPERTY(BlueprintReadOnly, Category = "Cache", meta = (AllowPrivateAccess = "true"))
	class UMotionWarpingComponent* _motionWarp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _oneHandVault;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _twoHandVault;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _frontFlip;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _vault;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _lowMantle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (AllowPrivateAccess = "true"))
	UAnimMontage* _highMantle;



};
