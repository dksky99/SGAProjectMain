#include "StrafeBlackboardCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BTCompositeNode.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "Components/ActorComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Blueprint.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace StrafeBlackboard
{
    using FObject = TSharedRef<FJsonObject>;
    using FValues = TArray<TSharedPtr<FJsonValue>>;
    const FName DirectionName(TEXT("StrafeRight"));
    const TCHAR* CommonAsset = TEXT("/Game/Blueprints/Enemy/BB_Enemy.BB_Enemy");

    bool IsStrafeTask(const UBTTaskNode* Task)
    {
        for (const UClass* Class = Task ? Task->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
            if (Class->GetName() == TEXT("BT_Task_SurroudingMove")) return true;
        return false;
    }

    void CollectStrafeTasks(const UBTCompositeNode* Composite, TSet<const UBTCompositeNode*>& Visited,
        TArray<UBTTaskNode*>& Tasks)
    {
        if (!Composite || Visited.Contains(Composite)) return;
        Visited.Add(Composite);
        for (const FBTCompositeChild& Child : Composite->Children)
        {
            if (IsStrafeTask(Child.ChildTask)) Tasks.Add(Child.ChildTask);
            CollectStrafeTasks(Child.ChildComposite, Visited, Tasks);
        }
    }

    FName SelectedKey(const UObject* Node, const TCHAR* PropertyName)
    {
        const FStructProperty* Property = FindFProperty<FStructProperty>(Node->GetClass(), PropertyName);
        if (!Property || Property->Struct != FBlackboardKeySelector::StaticStruct()) return NAME_None;
        return Property->ContainerPtrToValuePtr<FBlackboardKeySelector>(Node)->SelectedKeyName;
    }

    bool ValidDirection(const UBlackboardData* Board, const FName Name)
    {
        if (!Board || Name.IsNone()) return false;
        const auto KeyID = Board->GetKeyID(Name);
        const auto KeyType = Board->GetKeyType(KeyID);
        return KeyID != FBlackboard::InvalidKey && KeyType
            && KeyType->IsChildOf(UBlackboardKeyType_Bool::StaticClass())
            && !Board->IsKeyInstanceSynced(KeyID);
    }

    FObject BoardRow(const UBlackboardData* Board)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("asset"), GetPathNameSafe(Board));
        Row->SetStringField(TEXT("parent"), GetPathNameSafe(Board ? Board->Parent.Get() : nullptr));
        Row->SetBoolField(TEXT("direction_key_valid"), ValidDirection(Board, DirectionName));
        FValues Keys;
        if (Board)
        {
            for (int32 Index = 0; Index < Board->GetNumKeys(); ++Index)
            {
                const FBlackboard::FKey ID = static_cast<FBlackboard::FKey>(Index);
                const FBlackboardEntry* Entry = Board->GetKey(ID);
                if (!Entry) continue;
                FObject Key = MakeShared<FJsonObject>();
                Key->SetNumberField(TEXT("id"), Index);
                Key->SetStringField(TEXT("name"), Entry->EntryName.ToString());
                Key->SetStringField(TEXT("type"), Entry->KeyType ? Entry->KeyType->GetClass()->GetPathName() : TEXT("None"));
                Key->SetBoolField(TEXT("instance_synced"), Board->IsKeyInstanceSynced(ID));
                Key->SetBoolField(TEXT("inherited"), Index < Board->GetFirstKeyID());
                Keys.Add(MakeShared<FJsonValueObject>(Key));
            }
        }
        Row->SetArrayField(TEXT("keys"), Keys);
        return Row;
    }

    bool AuditClass(const UObject* Object)
    {
        for (const UClass* Class = Object ? Object->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
        {
            const FString Name = Class->GetName();
            if (Name == TEXT("Enemy") || Name == TEXT("AIController") || Name.Contains(TEXT("EnemySquad"))
                || Name.Contains(TEXT("SquadSpawner")) || Name.Contains(TEXT("EnemyPatrolManager"))
                || Name.Contains(TEXT("EnemyGarrisonManager"))) return true;
        }
        return false;
    }

    bool AuditProperty(const FProperty& Property)
    {
        if (Property.IsA<FNumericProperty>() || Property.IsA<FBoolProperty>() || Property.IsA<FEnumProperty>()) return true;
        const FString Name = Property.GetName();
        static const TCHAR* Tokens[] = {TEXT("BehaviorTree"), TEXT("Range"), TEXT("Distance"), TEXT("Config"),
            TEXT("Blackboard"), TEXT("BlackBoard"), TEXT("Attack"), TEXT("Ability"), TEXT("Sense"), TEXT("Action"),
            TEXT("Cooldown"), TEXT("CoolDown"), TEXT("Unit"), TEXT("Battle"), TEXT("Speed"), TEXT("Animation"),
            TEXT("Montage"), TEXT("Projectile"), TEXT("Perception")};
        for (const TCHAR* Token : Tokens) if (Name.Contains(Token)) return true;
        return false;
    }

    FObject SelectedProperties(const UObject* Object)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("object"), GetPathNameSafe(Object));
        Row->SetStringField(TEXT("class"), Object ? Object->GetClass()->GetPathName() : TEXT("None"));
        FObject Properties = MakeShared<FJsonObject>();
        if (Object)
        {
            for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
            {
                const FProperty* Property = *It;
                if (Property->HasAnyPropertyFlags(CPF_Deprecated) || !AuditProperty(*Property)) continue;
                for (int32 Index = 0; Index < Property->ArrayDim; ++Index)
                {
                    FString Value;
                    Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Object, Index),
                        nullptr, const_cast<UObject*>(Object), PPF_None);
                    const FString Name = Property->ArrayDim > 1
                        ? FString::Printf(TEXT("%s[%d]"), *Property->GetName(), Index) : Property->GetName();
                    Properties->SetStringField(Name, Value.Left(32768));
                }
            }
        }
        Row->SetObjectField(TEXT("properties"), Properties);
        return Row;
    }

    FObject BlueprintDefaults(UBlueprint* Blueprint)
    {
        AActor* CDO = Blueprint && Blueprint->GeneratedClass
            ? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
        FObject Row = SelectedProperties(CDO);
        Row->SetStringField(TEXT("blueprint"), GetPathNameSafe(Blueprint));
        FValues Chain, Components;
        for (const UClass* Class = CDO ? CDO->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
            Chain.Add(MakeShared<FJsonValueString>(Class->GetPathName()));
        if (CDO)
        {
            TInlineComponentArray<UActorComponent*> ActorComponents;
            CDO->GetComponents(ActorComponents);
            for (UActorComponent* Component : ActorComponents)
            {
                if (!Component) continue;
                const FString ClassName = Component->GetClass()->GetName();
                if (!(ClassName.Contains(TEXT("Behavior")) || ClassName.Contains(TEXT("Movement"))
                    || ClassName.Contains(TEXT("Capsule")) || ClassName.Contains(TEXT("Perception"))
                    || ClassName.Contains(TEXT("State")) || ClassName.Contains(TEXT("Stat")))) continue;
                FObject ComponentRow = SelectedProperties(Component);
                // Sight/hearing configurations are instanced subobjects of perception components.
                FValues Configurations;
                for (TFieldIterator<FArrayProperty> It(Component->GetClass()); It; ++It)
                {
                    const FArrayProperty* Property = *It;
                    if (!Property->GetName().Contains(TEXT("SensesConfig"))) continue;
                    const FObjectPropertyBase* Inner = CastField<FObjectPropertyBase>(Property->Inner);
                    if (!Inner) continue;
                    FScriptArrayHelper Values(Property, Property->ContainerPtrToValuePtr<void>(Component));
                    for (int32 Index = 0; Index < Values.Num(); ++Index)
                    {
                        UObject* Configuration = Inner->GetObjectPropertyValue(Values.GetRawPtr(Index));
                        if (Configuration) Configurations.Add(MakeShared<FJsonValueObject>(SelectedProperties(Configuration)));
                    }
                }
                ComponentRow->SetArrayField(TEXT("sense_configurations"), Configurations);
                Components.Add(MakeShared<FJsonValueObject>(ComponentRow));
            }
        }
        Row->SetArrayField(TEXT("class_chain"), Chain);
        Row->SetArrayField(TEXT("components"), Components);
        return Row;
    }
}

UStrafeBlackboardCommandlet::UStrafeBlackboardCommandlet()
{
    IsClient = false;
    IsServer = false;
    IsEditor = true;
    LogToConsole = true;
    ShowErrorCount = true;
}

// 기존 적 블랙보드와 스트레이프 노드가 유닛별 방향 키를 쓸 수 있도록 에셋 연결을 검사한다.
int32 UStrafeBlackboardCommandlet::Main(const FString& Params)
{
    using namespace StrafeBlackboard;
    const bool bApply = FParse::Param(*Params, TEXT("Apply"));
    FString ReportPath;
    FParse::Value(*Params, TEXT("Report="), ReportPath);
    if (ReportPath.IsEmpty()) ReportPath = FPaths::ProjectSavedDir() / TEXT("StrafeBlackboardAudit.json");
    FObject Report = MakeShared<FJsonObject>();
    Report->SetBoolField(TEXT("apply_requested"), bApply);
    Report->SetStringField(TEXT("scope"), TEXT("Enemy BehaviorTree/Blackboard assets. No map load or gameplay. Default is read-only. Apply can save only BB_Enemy; parent-key caches and BT validation remain in memory."));

    FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    Registry.Get().SearchAllAssets(true);
    TArray<FAssetData> Assets;
    Registry.Get().GetAssetsByPath(TEXT("/Game/Blueprints/Enemy"), Assets, true);
    TArray<UBehaviorTree*> Trees;
    TArray<UBlackboardData*> Boards;
    TArray<UBlueprint*> Blueprints;
    bool bAllLoaded = true;
    for (const FAssetData& Data : Assets)
    {
        const FName Type = Data.AssetClassPath.GetAssetName();
        if (Type == FName(TEXT("BehaviorTree")))
        {
            UBehaviorTree* Tree = Cast<UBehaviorTree>(Data.GetAsset());
            bAllLoaded &= Tree != nullptr;
            if (Tree) Trees.AddUnique(Tree);
        }
        else if (Type == FName(TEXT("BlackboardData")))
        {
            UBlackboardData* Board = Cast<UBlackboardData>(Data.GetAsset());
            bAllLoaded &= Board != nullptr;
            if (Board) Boards.AddUnique(Board);
        }
        else if (Type == FName(TEXT("Blueprint")))
        {
            UBlueprint* Blueprint = Cast<UBlueprint>(Data.GetAsset());
            UObject* CDO = Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
            if (AuditClass(CDO)) Blueprints.AddUnique(Blueprint);
        }
    }
    UBlackboardData* Common = LoadObject<UBlackboardData>(nullptr, CommonAsset);
    bAllLoaded &= Common != nullptr;
    if (Common) Boards.AddUnique(Common);
    Report->SetObjectField(TEXT("common_before"), BoardRow(Common));

    FString MigrationError;
    bool bChanged = false;
    if (Common)
    {
        FBlackboardEntry* Existing = Common->Keys.FindByPredicate([](const FBlackboardEntry& Entry)
            { return Entry.EntryName == DirectionName; });
        const auto ExistingID = Common->GetKeyID(DirectionName);
        if (!Existing && ExistingID != FBlackboard::InvalidKey)
            MigrationError = TEXT("StrafeRight is inherited by BB_Enemy; refusing to alter a different asset.");
        else if (Existing && (!Existing->KeyType || !Existing->KeyType->IsA<UBlackboardKeyType_Bool>()))
            MigrationError = TEXT("StrafeRight already exists with an incompatible key type; no asset was saved.");
        else if (bApply)
        {
            if (!Existing)
            {
                FBlackboardEntry Entry;
                Entry.EntryName = DirectionName;
                Entry.KeyType = NewObject<UBlackboardKeyType_Bool>(Common, NAME_None, RF_Transactional);
                Entry.bInstanceSynced = false;
#if WITH_EDITORONLY_DATA
                Entry.EntryDescription = TEXT("Per-AI strafe direction: true = character-right tangent, false = left. Never instance synced.");
#endif
                Common->Keys.Add(Entry);
                bChanged = true;
            }
            else if (Existing->bInstanceSynced)
            {
                Existing->bInstanceSynced = false;
                bChanged = true;
            }
            if (bChanged)
            {
                Common->UpdateKeyIDs();
                Common->UpdateParentKeys();
                Common->UpdateIfHasSynchronizedKeys();
                Common->PropagateKeyChangesToDerivedBlackboardAssets();
                Common->MarkPackageDirty();
            }
        }
    }
    else MigrationError = TEXT("Common BB_Enemy asset could not be loaded.");

    // Refresh only transient parent caches. Child Blackboard packages are never saved.
    for (UBlackboardData* Board : Boards)
    {
        Board->UpdateKeyIDs();
        Board->UpdateParentKeys();
    }
    FValues TreeRows, BoardRows;
    bool bAllTaskKeysValid = true;
    int32 TaskCount = 0;
    for (UBehaviorTree* Tree : Trees)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("asset"), Tree->GetPathName());
        Row->SetStringField(TEXT("blackboard"), GetPathNameSafe(Tree->BlackboardAsset));
        TSet<const UBTCompositeNode*> Visited;
        TArray<UBTTaskNode*> Tasks;
        CollectStrafeTasks(Tree->RootNode, Visited, Tasks);
        FValues TaskRows;
        for (UBTTaskNode* Task : Tasks)
        {
            ++TaskCount;
            const FName Direction = SelectedKey(Task, TEXT("StrafeDirectionKey"));
            const FName Target = SelectedKey(Task, TEXT("TargetActorKey"));
            const bool bValid = Direction == DirectionName && ValidDirection(Tree->BlackboardAsset, Direction);
            bAllTaskKeysValid &= bValid;
            FObject TaskRow = MakeShared<FJsonObject>();
            TaskRow->SetStringField(TEXT("node"), Task->GetPathName());
            TaskRow->SetStringField(TEXT("target_key"), Target.ToString());
            TaskRow->SetStringField(TEXT("direction_key"), Direction.ToString());
            TaskRow->SetBoolField(TEXT("valid"), bValid);
            TaskRows.Add(MakeShared<FJsonValueObject>(TaskRow));
        }
        Row->SetNumberField(TEXT("reachable_strafe_task_count"), Tasks.Num());
        Row->SetArrayField(TEXT("strafe_tasks"), TaskRows);
        TreeRows.Add(MakeShared<FJsonValueObject>(Row));
    }
    for (UBlackboardData* Board : Boards) BoardRows.Add(MakeShared<FJsonValueObject>(BoardRow(Board)));
    const bool bValid = bAllLoaded && MigrationError.IsEmpty() && TaskCount > 0
        && bAllTaskKeysValid && ValidDirection(Common, DirectionName);

    bool bSaved = false;
    FString SavedFile;
    if (bApply && bChanged && bValid)
    {
        UPackage* Package = Common->GetOutermost();
        Package->FullyLoad();
        SavedFile = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        FSavePackageArgs Save;
        Save.TopLevelFlags = RF_Public | RF_Standalone;
        Save.SaveFlags = SAVE_NoError;
        bSaved = UPackage::SavePackage(Package, Common, *SavedFile, Save);
    }
    const bool bSuccess = bValid && (!bApply || !bChanged || bSaved);
    Report->SetBoolField(TEXT("all_assets_loaded"), bAllLoaded);
    Report->SetBoolField(TEXT("changed_common_asset_in_memory"), bChanged);
    Report->SetBoolField(TEXT("saved_common_asset"), bSaved);
    Report->SetStringField(TEXT("saved_file"), SavedFile);
    Report->SetStringField(TEXT("migration_error"), MigrationError);
    Report->SetNumberField(TEXT("reachable_strafe_task_count"), TaskCount);
    Report->SetBoolField(TEXT("validation_passed"), bSuccess);
    Report->SetArrayField(TEXT("behavior_trees"), TreeRows);
    Report->SetArrayField(TEXT("blackboards"), BoardRows);
    FValues Defaults;
    for (UBlueprint* Blueprint : Blueprints) Defaults.Add(MakeShared<FJsonValueObject>(BlueprintDefaults(Blueprint)));
    Report->SetArrayField(TEXT("enemy_and_controller_blueprint_defaults"), Defaults);
    FString Json;
    FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(ReportPath), true);
    const bool bWritten = FFileHelper::SaveStringToFile(Json, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    UE_LOG(LogTemp, Display, TEXT("StrafeBlackboard: apply=%d changed=%d saved=%d tasks=%d valid=%d report=%s written=%d"),
        bApply, bChanged, bSaved, TaskCount, bSuccess, *ReportPath, bWritten);
    return bSuccess && bWritten ? 0 : 1;
}
