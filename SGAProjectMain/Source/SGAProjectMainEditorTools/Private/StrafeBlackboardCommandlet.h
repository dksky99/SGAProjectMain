#pragma once

#include "Commandlets/Commandlet.h"
#include "StrafeBlackboardCommandlet.generated.h"

/** Audits strafe keys; only -Apply permits saving the common BB_Enemy asset. */
UCLASS()
// 스트레이프 키의 이관과 검증은 에디터 도구로 실행하고 런타임 태스크는 키만 사용한다.
class UStrafeBlackboardCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    UStrafeBlackboardCommandlet();
    virtual int32 Main(const FString& Params) override;
};
