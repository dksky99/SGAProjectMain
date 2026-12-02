#include "NavPatrolAuditCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SplineComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NavigationSystem.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHandle.h"

namespace NavPatrolAudit
{
    using FObject = TSharedRef<FJsonObject>;
    using FValues = TArray<TSharedPtr<FJsonValue>>;

    bool IsAName(const UObject* Object, const TCHAR* Name)
    {
        for (const UClass* Class = Object ? Object->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
            if (Class->GetName() == Name) return true;
        return false;
    }

    bool InterestingProperty(const FString& Name)
    {
        static const TCHAR* Tokens[] = { TEXT("Nav"), TEXT("Agent"), TEXT("Tile"), TEXT("Cell"), TEXT("Runtime"),
            TEXT("Stream"), TEXT("Partition"), TEXT("Collision"), TEXT("Slope"), TEXT("Step"), TEXT("Radius"),
            TEXT("Height"), TEXT("Patrol"), TEXT("Blackboard"), TEXT("Key"), TEXT("Accept"), TEXT("Project"),
            TEXT("Path"), TEXT("Filter"), TEXT("Resolution"), TEXT("Region"), TEXT("Search"), TEXT("Spatial"),
            TEXT("DataLayer"), TEXT("Active"), TEXT("Mip"), TEXT("Landscape"), TEXT("Generation"), TEXT("Target") };
        for (const TCHAR* Token : Tokens) if (Name.Contains(Token)) return true;
        return false;
    }

    FObject Properties(const UObject* Object, bool bAll = false)
    {
        FObject Result = MakeShared<FJsonObject>();
        if (!Object) return Result;
        for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
        {
            const FProperty* Property = *It;
            if (Property->HasAnyPropertyFlags(CPF_Deprecated) || (!bAll && !InterestingProperty(Property->GetName()))) continue;
            for (int32 ArrayIndex = 0; ArrayIndex < Property->ArrayDim; ++ArrayIndex)
            {
                FString Value;
                Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Object, ArrayIndex), nullptr,
                    const_cast<UObject*>(Object), PPF_None);
                const FString Name = Property->ArrayDim > 1
                    ? FString::Printf(TEXT("%s[%d]"), *Property->GetName(), ArrayIndex) : Property->GetName();
                Result->SetStringField(Name, Value.Left(32768));
            }
        }
        return Result;
    }

    FObject ObjectRow(const UObject* Object)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("object"), GetPathNameSafe(Object));
        Row->SetStringField(TEXT("class"), Object ? Object->GetClass()->GetPathName() : TEXT("None"));
        Row->SetObjectField(TEXT("properties"), Properties(Object));
        return Row;
    }

    FObject Vector(const FVector& V)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetNumberField(TEXT("x"), V.X); Row->SetNumberField(TEXT("y"), V.Y); Row->SetNumberField(TEXT("z"), V.Z);
        return Row;
    }

    FObject Bounds(const FBox& Box)
    {
        FObject Row = MakeShared<FJsonObject>();
        Row->SetObjectField(TEXT("min"), Vector(Box.Min)); Row->SetObjectField(TEXT("max"), Vector(Box.Max));
        return Row;
    }

    FValues ActorComponents(const AActor* Actor)
    {
        FValues Rows;
        TInlineComponentArray<UActorComponent*> Components;
        Actor->GetComponents(Components);
        for (const UActorComponent* Component : Components)
        {
            if (!Component) continue;
            const FString Name = Component->GetClass()->GetName();
            if (!(Name.Contains(TEXT("Nav")) || Name.Contains(TEXT("Movement")) || Name.Contains(TEXT("Capsule"))
                || Name.Contains(TEXT("Landscape")) || Name.Contains(TEXT("Spline")))) continue;
            FObject Row = ObjectRow(Component);
            Row->SetBoolField(TEXT("registered"), Component->IsRegistered());
            Row->SetBoolField(TEXT("active"), Component->IsActive());
            Row->SetBoolField(TEXT("can_ever_affect_navigation"), Component->CanEverAffectNavigation());
            if (const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
            {
                Row->SetNumberField(TEXT("collision_enabled"), static_cast<int32>(Primitive->GetCollisionEnabled()));
                Row->SetStringField(TEXT("collision_profile"), Primitive->GetCollisionProfileName().ToString());
                Row->SetNumberField(TEXT("response_world_static"), Primitive->GetCollisionResponseToChannel(ECC_WorldStatic));
                Row->SetNumberField(TEXT("response_pawn"), Primitive->GetCollisionResponseToChannel(ECC_Pawn));
                Row->SetObjectField(TEXT("bounds"), Bounds(Primitive->Bounds.GetBox()));
            }
            Rows.Add(MakeShared<FJsonValueObject>(Row));
        }
        return Rows;
    }

    void AuditAssets(FObject Report)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        Module.Get().SearchAllAssets(true);
        TArray<FAssetData> Assets;
        Module.Get().GetAssetsByPath(TEXT("/Game/Blueprints/Enemy"), Assets, true);
        FValues Trees, Blueprints;
        for (const FAssetData& Data : Assets)
        {
            const FString ClassName = Data.AssetClassPath.GetAssetName().ToString();
            if (ClassName == TEXT("BehaviorTree") || ClassName == TEXT("BlackboardData"))
            {
                UObject* Asset = Data.GetAsset();
                FObject Tree = ObjectRow(Asset);
                TArray<UObject*> Subobjects;
                GetObjectsWithOuter(Asset, Subobjects, true);
                FValues Nodes;
                for (UObject* Node : Subobjects)
                {
                    const FString NodeClass = Node->GetClass()->GetName();
                    if (NodeClass.StartsWith(TEXT("BT")) || NodeClass.Contains(TEXT("Blackboard")))
                    {
                        FObject Row = ObjectRow(Node);
                        Row->SetObjectField(TEXT("all_properties"), Properties(Node, true));
                        Nodes.Add(MakeShared<FJsonValueObject>(Row));
                    }
                }
                Tree->SetArrayField(TEXT("nodes"), Nodes);
                Trees.Add(MakeShared<FJsonValueObject>(Tree));
            }
            else if (ClassName == TEXT("Blueprint"))
            {
                UBlueprint* Blueprint = Cast<UBlueprint>(Data.GetAsset());
                AActor* CDO = Blueprint && Blueprint->GeneratedClass ? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
                if (!CDO || !(IsAName(CDO, TEXT("Enemy")) || IsAName(CDO, TEXT("SquadSpawner")) || IsAName(CDO, TEXT("CPatrolPath")))) continue;
                FObject Row = ObjectRow(CDO);
                Row->SetArrayField(TEXT("components"), ActorComponents(CDO));
                Blueprints.Add(MakeShared<FJsonValueObject>(Row));
            }
        }
        Report->SetArrayField(TEXT("behavior_trees_and_blackboards"), Trees);
        Report->SetArrayField(TEXT("enemy_blueprint_defaults"), Blueprints);
    }
}

UNavPatrolAuditCommandlet::UNavPatrolAuditCommandlet()
{
    IsClient = false; IsServer = false; IsEditor = true; LogToConsole = true; ShowErrorCount = true;
}

// 저장된 Proto3의 Recast 및 스트리밍 설정과 순찰 배치 관계를 에디터에서 검사한다.
int32 UNavPatrolAuditCommandlet::Main(const FString& Params)
{
    using namespace NavPatrolAudit;
    FString Map, ReportPath, PackageOnly;
    FParse::Value(*Params, TEXT("Map="), Map);
    FParse::Value(*Params, TEXT("Report="), ReportPath);
    FParse::Value(*Params, TEXT("PackageOnly="), PackageOnly);
    if (!PackageOnly.IsEmpty())
    {
        FObject PackageReport = MakeShared<FJsonObject>();
        PackageReport->SetStringField(TEXT("package_requested"), PackageOnly);
        PackageReport->SetStringField(TEXT("scope"), TEXT("LoadPackage only, without editor map initialization, navigation build, BeginPlay, or package save. Effective UObject properties combine serialized overrides and current class/config defaults."));
        UPackage* Package = LoadPackage(nullptr, *PackageOnly, LOAD_None);
        PackageReport->SetBoolField(TEXT("loaded"), Package != nullptr);
        FValues Rows;
        if (Package)
        {
            TArray<UObject*> Objects;
            GetObjectsWithOuter(Package, Objects, true);
            for (UObject* Object : Objects)
            {
                if (!Object) continue;
                FObject Row = ObjectRow(Object);
                if (AActor* Actor = Cast<AActor>(Object))
                {
                    Row->SetArrayField(TEXT("components"), ActorComponents(Actor));
                    Row->SetObjectField(TEXT("location"), Vector(Actor->GetActorLocation()));
                    Row->SetObjectField(TEXT("bounds"), Bounds(Actor->GetComponentsBoundingBox(true)));
                }
                Rows.Add(MakeShared<FJsonValueObject>(Row));
            }
        }
        PackageReport->SetArrayField(TEXT("objects"), Rows);
        if (ReportPath.IsEmpty()) ReportPath = FPaths::ProjectSavedDir() / TEXT("NavPatrolPackageAudit.json");
        FString Json;
        FJsonSerializer::Serialize(PackageReport, TJsonWriterFactory<>::Create(&Json));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(ReportPath), true);
        const bool bWritten = FFileHelper::SaveStringToFile(Json, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        UE_LOG(LogTemp, Display, TEXT("NavPatrolAudit: package=%s loaded=%d report=%s written=%d"), *PackageOnly, Package != nullptr, *ReportPath, bWritten);
        return Package && bWritten ? 0 : 1;
    }
    if (Map.IsEmpty())
    {
        GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("EditorStartupMap"), Map, GEngineIni);
        int32 Dot; if (Map.FindChar(TEXT('.'), Dot)) Map.LeftInline(Dot);
    }
    if (ReportPath.IsEmpty()) ReportPath = FPaths::ProjectSavedDir() / TEXT("NavPatrolAudit.json");
    FObject Report = MakeShared<FJsonObject>();
    Report->SetStringField(TEXT("map_requested"), Map);
    Report->SetStringField(TEXT("scope"), TEXT("Saved editor map, loaded actors plus World Partition descriptors. Optional LoadAuditActors temporarily loads patrol/factory actors and a bounded terrain sample. No BeginPlay, no game streaming sources, no gameplay simulation, no explicit navigation build, no package save. Projection failures are observations of this editor load, not proof of a runtime defect."));
    FString Filename = Map;
    if (FPackageName::IsValidLongPackageName(Map)) Filename = FPackageName::LongPackageNameToFilename(Map, FPackageName::GetMapPackageExtension());
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(Filename);
    Report->SetBoolField(TEXT("loaded"), World != nullptr);
    if (World)
    {
        TArray<FWorldPartitionReference> AuditReferences;
        if (FParse::Param(*Params, TEXT("LoadAuditActors")))
        {
            FObject LoadScope = MakeShared<FJsonObject>();
            FVector AuditCenter = FVector::ZeroVector;
            FString CenterText;
            if (FParse::Value(*Params, TEXT("AuditCenter="), CenterText)) AuditCenter.InitFromString(CenterText);
            int32 LandscapeCount = 4;
            FParse::Value(*Params, TEXT("AuditLandscapeCount="), LandscapeCount);
            LandscapeCount = FMath::Clamp(LandscapeCount, 0, 16);
            LoadScope->SetObjectField(TEXT("landscape_selection_center"), Vector(AuditCenter));
            LoadScope->SetNumberField(TEXT("landscape_selection_limit"), LandscapeCount);
            FValues SelectedActors;
            if (UWorldPartition* Partition = World->GetWorldPartition())
            {
                TArray<FWorldPartitionActorDescInstance*> GameplayDescs, LandscapeDescs;
                for (FActorDescContainerInstanceCollection::TIterator<> It(Partition); It; ++It)
                {
                    FWorldPartitionActorDescInstance* Desc = *It;
                    const FString Class = Desc->GetNativeClass().GetAssetName().ToString();
                    if (Class.Contains(TEXT("Patrol")) || Class.Contains(TEXT("FactorySquadSpawner"))) GameplayDescs.Add(Desc);
                    else if (Class == TEXT("LandscapeStreamingProxy")) LandscapeDescs.Add(Desc);
                }
                LandscapeDescs.Sort([AuditCenter](const FWorldPartitionActorDescInstance& A, const FWorldPartitionActorDescInstance& B)
                {
                    return FVector::DistSquared2D(A.GetEditorBounds().GetCenter(), AuditCenter)
                        < FVector::DistSquared2D(B.GetEditorBounds().GetCenter(), AuditCenter);
                });
                for (int32 Index = 0; Index < FMath::Min(LandscapeCount, LandscapeDescs.Num()); ++Index)
                    GameplayDescs.Add(LandscapeDescs[Index]);
                for (FWorldPartitionActorDescInstance* Desc : GameplayDescs)
                {
                    AuditReferences.Emplace(Desc);
                    FObject Row = MakeShared<FJsonObject>();
                    Row->SetStringField(TEXT("label"), Desc->GetActorLabel().ToString());
                    Row->SetStringField(TEXT("class"), Desc->GetNativeClass().ToString());
                    Row->SetStringField(TEXT("package"), Desc->GetActorPackage().ToString());
                    Row->SetBoolField(TEXT("loaded"), Desc->IsLoaded());
                    SelectedActors.Add(MakeShared<FJsonValueObject>(Row));
                }
            }
            LoadScope->SetArrayField(TEXT("selected_actors"), SelectedActors);
            LoadScope->SetNumberField(TEXT("reference_count"), AuditReferences.Num());
            Report->SetObjectField(TEXT("temporary_actor_load_scope"), LoadScope);
        }
        Report->SetStringField(TEXT("world"), World->GetPathName());
        Report->SetBoolField(TEXT("begun_play"), World->HasBegunPlay());
        Report->SetObjectField(TEXT("world_settings"), ObjectRow(World->GetWorldSettings()));
        Report->SetObjectField(TEXT("world_partition"), ObjectRow(World->GetWorldPartition()));
        UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
        Report->SetObjectField(TEXT("navigation_system"), ObjectRow(Nav));
        Report->SetBoolField(TEXT("navigation_being_built_or_locked"), Nav && UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World));
        FValues Levels, Streaming, Actors, Descriptors;
        for (ULevel* Level : World->GetLevels())
        {
            FObject Row = ObjectRow(Level);
            Row->SetNumberField(TEXT("actor_count"), Level ? Level->Actors.Num() : 0);
            Levels.Add(MakeShared<FJsonValueObject>(Row));
        }
        for (ULevelStreaming* Stream : World->GetStreamingLevels())
        {
            FObject Row = ObjectRow(Stream);
            Row->SetStringField(TEXT("world_asset"), Stream->GetWorldAssetPackageName());
            Row->SetBoolField(TEXT("loaded"), Stream->GetLoadedLevel() != nullptr);
            Streaming.Add(MakeShared<FJsonValueObject>(Row));
        }
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            const FString Name = Actor->GetClass()->GetName();
            if (!(Name.Contains(TEXT("Nav")) || Name.Contains(TEXT("Landscape")) || Name.Contains(TEXT("Patrol"))
                || IsAName(Actor, TEXT("Enemy")) || IsAName(Actor, TEXT("SquadSpawner")))) continue;
            FObject Row = ObjectRow(Actor);
            Row->SetStringField(TEXT("label"), Actor->GetActorLabel());
            Row->SetStringField(TEXT("level"), GetPathNameSafe(Actor->GetLevel()));
            Row->SetObjectField(TEXT("location"), Vector(Actor->GetActorLocation()));
            Row->SetObjectField(TEXT("bounds"), Bounds(Actor->GetComponentsBoundingBox(true)));
            Row->SetArrayField(TEXT("components"), ActorComponents(Actor));
            FValues Splines;
            TInlineComponentArray<USplineComponent*> SplineComponents;
            Actor->GetComponents(SplineComponents);
            for (USplineComponent* Spline : SplineComponents)
            {
                FObject SplineRow = ObjectRow(Spline);
                FValues Points;
                for (int32 Index = 0; Index < Spline->GetNumberOfSplinePoints(); ++Index)
                {
                    const FVector Point = Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World);
                    FObject PointRow = MakeShared<FJsonObject>();
                    PointRow->SetNumberField(TEXT("index"), Index);
                    PointRow->SetObjectField(TEXT("world"), Vector(Point));
                    FNavLocation Projected;
                    const FVector Extent(500, 500, 1000);
                    const bool bProjected = Nav && Nav->ProjectPointToNavigation(Point, Projected, Extent);
                    PointRow->SetObjectField(TEXT("query_extent"), Vector(Extent));
                    PointRow->SetBoolField(TEXT("projected"), bProjected);
                    if (bProjected)
                    {
                        PointRow->SetObjectField(TEXT("nav_location"), Vector(Projected.Location));
                        PointRow->SetNumberField(TEXT("horizontal_difference"), FVector::Dist2D(Point, Projected.Location));
                        PointRow->SetNumberField(TEXT("vertical_difference"), Projected.Location.Z - Point.Z);
                    }
                    Points.Add(MakeShared<FJsonValueObject>(PointRow));
                }
                SplineRow->SetArrayField(TEXT("world_points"), Points);
                Splines.Add(MakeShared<FJsonValueObject>(SplineRow));
            }
            Row->SetArrayField(TEXT("splines"), Splines);
            Actors.Add(MakeShared<FJsonValueObject>(Row));
        }
        if (UWorldPartition* Partition = World->GetWorldPartition())
        {
            for (FActorDescContainerInstanceCollection::TIterator<> It(Partition); It; ++It)
            {
                FWorldPartitionActorDescInstance* Desc = *It;
                FObject Row = MakeShared<FJsonObject>();
                Row->SetStringField(TEXT("guid"), Desc->GetGuid().ToString());
                Row->SetStringField(TEXT("class"), Desc->GetNativeClass().ToString());
                Row->SetStringField(TEXT("label"), Desc->GetActorLabel().ToString());
                Row->SetStringField(TEXT("package"), Desc->GetActorPackage().ToString());
                Row->SetStringField(TEXT("actor_path"), Desc->GetActorSoftPath().ToString());
                Row->SetBoolField(TEXT("loaded"), Desc->IsLoaded());
                Row->SetBoolField(TEXT("spatially_loaded"), Desc->GetIsSpatiallyLoaded());
                Row->SetObjectField(TEXT("editor_bounds"), Bounds(Desc->GetEditorBounds()));
                Descriptors.Add(MakeShared<FJsonValueObject>(Row));
            }
        }
        Report->SetArrayField(TEXT("loaded_levels"), Levels);
        Report->SetArrayField(TEXT("streaming_levels"), Streaming);
        Report->SetArrayField(TEXT("loaded_relevant_actors"), Actors);
        Report->SetArrayField(TEXT("world_partition_actor_descriptors"), Descriptors);
    }
    AuditAssets(Report);
    FString Json;
    FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(ReportPath), true);
    const bool bWritten = FFileHelper::SaveStringToFile(Json, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    UE_LOG(LogTemp, Display, TEXT("NavPatrolAudit: map=%s loaded=%d report=%s written=%d"), *Map, World != nullptr, *ReportPath, bWritten);
    return World && bWritten ? 0 : 1;
}
