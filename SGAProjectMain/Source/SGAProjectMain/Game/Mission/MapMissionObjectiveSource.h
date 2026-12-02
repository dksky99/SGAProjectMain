#pragma once

#include "UObject/Interface.h"
#include "MapMissionObjectiveSource.generated.h"

class AMainGameMode;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UMapMissionObjectiveSource : public UInterface
{
    GENERATED_BODY()
};

class SGAPROJECTMAIN_API IMapMissionObjectiveSource
{
    GENERATED_BODY()

public:
    virtual void RegisterMapMissionObjectives(AMainGameMode& Mode) const = 0;
};
