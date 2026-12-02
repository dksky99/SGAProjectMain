// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "../../CDamageType.h"
#include "DropPod.generated.h"

UCLASS()
class SGAPROJECTMAIN_API ADropPod : public AActor
{
	GENERATED_BODY()

	friend class UDropPodMovementComponent;
	
public:	
	// Sets default values for this actor's properties
	ADropPod();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

public:	
	UFUNCTION()
	void OnBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	// 착지 가능한 표면인가?
	bool IsLandableSurface(const AActor* OtherActor, const UPrimitiveComponent* OtherComp) const;

	// 주변 캐릭터 날리기
	void LaunchOverlappedActors(const FVector& hitPoint);

	// 내부 액터 스폰
	virtual void SpawnInternalActor(const FVector& SpawnLocation);

	// 땅에 착지시 호출되는 함수
	void HandleGroundLanding(const FVector& hitPoint);

	void DestroySelf();

protected:
	UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem/Droppod")
	UStaticMeshComponent* _mesh;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem/Droppod")
	TSubclassOf<AActor> _dropPodToSpawn;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem/Droppod")
	class UProjectileMovementComponent* _projectile;

	UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem/Droppod")
	float _damage = 3500.0f;

    UPROPERTY(EditDefaultsOnly, Category = "Game/Stratagem/Droppod", meta = (ClampMin = "0"))
    int32 LandingDemolitionDamage = 50;

	// 바닥 충돌 여부
	bool _isGrounded = false;

	// 충돌한 캐릭터 저장 (중복 데미지 방지)
    TSet<TWeakObjectPtr<AActor>> DamagedActors;

private:
    void ApplyDescentImpact(AActor* Actor, UPrimitiveComponent* Component, const FHitResult& Hit);
};
