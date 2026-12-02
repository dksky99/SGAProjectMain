// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Throwable.generated.h"

class UProjectileMovementComponent;

UCLASS()
class SGAPROJECTMAIN_API AThrowable : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	AThrowable();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

public:	
	// Called every frame
	virtual void Tick(float DeltaTime) override;

	virtual void AttachToHand(FName socketName);

	virtual bool Throw(FVector Direction);
	FVector GetThrowVelocity(const FVector& Direction) const;
	const UProjectileMovementComponent* GetProjectileMovement() const { return _projectileMovement; }
	static constexpr float OwnerCollisionGraceTime = 0.2f; // 던지기
	virtual void OnLifeTimeExpired(); // 수명 만료

	USkeletalMeshComponent* GetMesh() const { return _mesh; }
	virtual void DestroySelf();

	UFUNCTION()
	virtual void OnHit(UPrimitiveComponent* HitComp,AActor* OtherActor,	UPrimitiveComponent* OtherComp,	FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnStopped(const FHitResult& Hit);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/Throwable")

	USkeletalMeshComponent* _mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/Throwable")
	class UProjectileMovementComponent* _projectileMovement;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Throwable")
	float _lifeTime = 10.0f; //액터 제거까지 남은 시간

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Game/Throwable")
	class AHellDiver* _owner;

	FTimerHandle _destroyTimerHandle;

};
