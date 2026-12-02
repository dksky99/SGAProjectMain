#pragma once

#include "CoreMinimal.h"
#include "MissionObjectiveEntry.generated.h"

class UTexture2D;

USTRUCT()
struct FMissionObjectiveEntry
{
    GENERATED_BODY()

    UPROPERTY()
    FName ID;

    UPROPERTY()
    FText Title;

    UPROPERTY()
    TObjectPtr<UTexture2D> Icon = nullptr;
};
