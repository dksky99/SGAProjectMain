using UnrealBuildTool;

public class SGAProjectMainEditorTools : ModuleRules
{
    public SGAProjectMainEditorTools(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // Graph-node UObjects are needed to compile uncooked animation assets,
        // while the evaluated FAnimNode lives in the separate runtime module.
        OverridePackageType = PackageOverrideType.GameUncookedOnly;
        // 블랙보드와 Recast 검사용 AI 및 내비게이션 의존성은 에디터 도구 빌드에 추가한다.
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "UnrealEd", "BlueprintGraph",
            "Kismet", "KismetCompiler", "AnimGraph", "AnimGraphRuntime",
            "AssetRegistry", "Json", "SGAProjectMain", "AIModule", "NavigationSystem", "RigVM", "RigVMDeveloper",
            "ControlRig", "ControlRigDeveloper", "EditorWidgets", "Slate", "SlateCore"
        });
    }
}
