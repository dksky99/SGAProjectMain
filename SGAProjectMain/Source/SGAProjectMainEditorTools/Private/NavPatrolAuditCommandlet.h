#pragma once

#include "Commandlets/Commandlet.h"
#include "NavPatrolAuditCommandlet.generated.h"

/** Reads saved map/AI configuration and writes JSON evidence; never saves packages. */
UCLASS()
// 맵에 저장된 실제 내비 설정을 프로젝트 기본값과 구분해 확인하기 위한 에디터 진입점이다.
class UNavPatrolAuditCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    UNavPatrolAuditCommandlet();
    virtual int32 Main(const FString& Params) override;
};
