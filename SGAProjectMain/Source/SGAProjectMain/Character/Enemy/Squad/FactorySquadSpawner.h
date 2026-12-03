// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "SquadSpawner.h"
#include "FactorySquadSpawner.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * ÆÑÅä¸®½ºÆ÷³Ê´Â ½ºÆ÷³ÊÀÎ µ¿½Ã¿¡ ÆÄ±«°¡´ÉÇÑ °Ç¹°ÀÌ´Ù.
 * º¸Åë Äİ¸®ÀüÀº 2°¡Áö¸¦ °®°í ÅÂ±×¸¦ 2°¡Áö °®°íÀÖ´Â´Ù. 
 * ÆÄ±«¹æ½ÄÀº ´Ù¾çÇÑµ¥ ÀÏ°İ¿¡ ³ôÀº Ã¶°Å¼öÄ¡¸¦ ²È°Å³ª ´Ù¸¥ À¯´ÖµéÃ³·³ hp¸¦±ğ´Â ¹æ½Ä ÀÌ·¸°Ô 2°¡Áö°¡ÀÖ´Ù.
 * ÆÄ±«Á¶°ÇÀ» °¢ÀÚ ´Ù¸£°Ô ÇÒ¼ö ÀÖ°Ô ÇÏÀÚ. 
 * ÆÑÅä¸®½ºÆ÷³Ê´Â Çï´ÙÀÌ¹ö°¡ÁÖº¯ ÀÏÁ¤¹üÀ§ ³»¿¡ µµ´ŞÇÏ¸é À¯´ÖÀ» ¼ÒÈ¯ÇÏ±â½ÃÀÛÇÑ´Ù.
 * ÁÖ±â°¡ »ó´çÈ÷ ±ä Æ½¹æ½ÄÀ¸·Î Çï´ÙÀÌ¹öÀÇ Á¢±ÙÀ» È®ÀÎÅä·ÏÇÏÀÚ. ÇÃ·¹ÀÌ¾îÀÇ ÄÁÆ®·Ñ·¯¸¦°¡Á®¿À´Â ±â´ÉÀ»½áº¸ÀÚ. 
 * °Å±â¼­ GetPawnÀ» ¾²¸é ±×°Ô ¿Ø¸¸ÇÏ¸é Çï´ÙÀÌ¹öÀÏ°ÍÀÌ´Ù.
 * 
 * ÆÑÅä¸®½ºÆ÷³Ê´Â Ã³À½ ½ÃÀÛÇÒ‹š ½ºÄõµåÇÏ³ª¿¡ ¿©·¯ ½ºÆ÷³Ê°¡ ÇÒ´çµÇ°í ÆÄ±«µÉ‹š ½ºÄõµå¸¦ ÇØÁ¦ÇÑ´Ù.

 */


DECLARE_MULTICAST_DELEGATE_OneParam(FOnFactoryDestroyed, class AFactorySquadSpawner*);

UCLASS()
// °øÀåº° ÆÄ±« »óÅÂ¿Í »ı¼º ¹èÄ¡¸¦ ¿¬°áÇØ ÁÖµĞ ÀÓ¹«ÀÇ ¿Ï·á Á¶°ÇÀ» °³º° °øÀå ±âÁØÀ¸·Î È®ÀÎÇÑ´Ù.
class SGAPROJECTMAIN_API AFactorySquadSpawner : public ASquadSpawner
{
	GENERATED_BODY()
public:
	AFactorySquadSpawner();
	virtual void ActivateSpawner(class AEnemySquad* squad, FVector loc = FVector::ZeroVector) override;

	virtual void DeactivateSpawner() override;

	FOnFactoryDestroyed _onFactoryDestroyed;
    bool IsFactoryDestroyed() const { return bFactoryDestroyed; }
protected:

	virtual void BeginPlay() override;
	// Called every frame
	virtual void Tick(float DeltaTime) override;


	void CheckDistanceToTarget();

	virtual float TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	virtual void ProcessDamage(const struct FCDamageEvent* damageEvent);



	void DestroyFactory();


	virtual void CallFinishAction() override;

protected:


	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Game/Spawn", meta = (AllowPrivateAccess = "true"))
	float _alertRange = 3000.f;

private:
    void ApplyBugHoleCollapse();
    void ClearBugHoleRimDebris();

    // ê° ë²„ê·¸êµ´ ë¸”ë£¨í”„ë¦°íŠ¸ì— ì›ë³¸ì—ì„œ ë¶„ë¦¬í•œ í•˜ë¶€ì™€ ìƒë¶€ ë©”ì‹œë¥¼ ì§€ì •í•œë‹¤.
    UPROPERTY(EditDefaultsOnly, Category = "Game|Bug Hole")
    TObjectPtr<UStaticMesh> CollapsedBaseMesh;

    UPROPERTY(EditDefaultsOnly, Category = "Game|Bug Hole")
    TArray<TObjectPtr<UStaticMesh>> RimFragmentMeshes;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> ActiveRimDebris;

    bool bFactoryDestroyed = false;




};
