// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "../../Gun/GunBase.h"
#include "../../Object/Item/Backpack.h"
#include "../../Object/Item/SampleResources.h"
#include "HellDiverInvenComponent.generated.h"

UCLASS()
class SGAPROJECTMAIN_API UHellDiverInvenComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	UHellDiverInvenComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

public:	
	void ApplyLoadOut(class UPreDeploymentState* preDeployState);
	
	// Called every frame
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void SpawnGun(TSubclassOf<AGunBase> gunClass); // 총 소환
	void SetGun(AGunBase* gun); // 슬롯에 총 장착
	void ClearEquippedGun() { _equippedGun = nullptr; }
	void EquipGun(int32 index); // 현재 들고있는 총 설정
	void DropGun(int32 index);
	bool CanSwitchGun(int32 index);

	void EquipBackpack(class ABackpack* backpack);
	void DropBackpack();

	void AddSample(struct FSampleBundle sample);
	void DropSample();

	void PutBackWeapon(AGunBase* gun);
	void PutBackMainWeapon();
	void PutBackSubWeapon();
	void PutBackSupportWeapon();
	void BringWeapon(AGunBase* gun);
	TArray<AGunBase*> GetAllGun() { return _gunSlot; } // 들고있는 총 목록 전달
	AGunBase* GetGunInSlot(int32 index) { return _gunSlot[index]; } // 슬롯에 있는 총 전달
	AGunBase* GetEquippedGun() { return _equippedGun; } // 현재 장착 중인 총 전달
	ABackpack* GetBackpack() { return _backpack; }
	FSampleBundle GetSampleBundle() { return _sampleBundle; }

private:
    FVector GetDropLocation() const;

	UPROPERTY(Transient)
	class AHellDiver* _hellDiver;

	// 총기 클래스
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Gun", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class AGunBase> _gunClass1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Gun", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class AGunBase> _gunClass2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Game/Gun", meta = (AllowPrivateAccess = "true"))
	TSubclassOf<class AGunBase> _gunClass3;

	UPROPERTY(VisibleAnywhere, Category = "Game/Inven")
	AGunBase* _equippedGun;

	UPROPERTY()
	TArray<AGunBase*> _gunSlot;

	UPROPERTY()
	ABackpack* _backpack;

	UPROPERTY(EditAnywhere, Category = "Game/Inven")
	TSubclassOf<class ASampleResources> _sampleClass;

	UPROPERTY()
	FSampleBundle _sampleBundle;
};
