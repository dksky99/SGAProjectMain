#include "UpperBodyAimPatchCommandlet.h"
#include "AnimGraphNode_UpperBodyAim.h"
#include "AnimGraphNode_LegIK.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "K2Node_CallFunction.h"
#include "Misc/Parse.h"
#include "../../SGAProjectMain/Character/HellDiver/HellDiverAnimInstance.h"
#include "../../SGAProjectMain/Character/HellDiver/HelldiverAnimLayerInstance.h"
#include "AnimGraphNode_ComponentToLocalSpace.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraph.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
    int32 WireAimAndTurnPolicy()
    {
        auto* Blueprint = LoadObject<UAnimBlueprint>(nullptr,
            TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_Layer.ABP_Helldiver_Layer"));
        if (!Blueprint)
            return 40;

        const FGuid TurnEntry(0x7D2DFF1F, 0x48481D41, 0xBC6CD6AB, 0x491BCF12);
        UEdGraphPin* TurnInput = nullptr;
        UEdGraphPin* OffsetInput = nullptr;
        TArray<UEdGraph*> Graphs;
        Blueprint->GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
        {
            for (UEdGraphNode* Node : Graph->Nodes)
            {
                if (Node->NodeGuid == TurnEntry)
                    TurnInput = Node->FindPin(TEXT("bCanEnterTransition"), EGPD_Input);
                if (Graph->GetFName() == TEXT("AimOffset") && Node->GetFName() == TEXT("K2Node_Select_2"))
                    OffsetInput = Node->FindPin(TEXT("Index"), EGPD_Input);
            }
        }

        const auto ConnectDecision = [](UEdGraphPin* Input, const FName FunctionName)
        {
            UFunction* Function = UHelldiverAnimLayerInstance::StaticClass()->FindFunctionByName(FunctionName);
            if (!Input || !Function || Input->LinkedTo.Num() != 1)
                return false;
            UEdGraphNode* Sink = Input->GetOwningNode();
            UEdGraph* Graph = Sink->GetGraph();
            UEdGraphNode* Old = Input->LinkedTo[0]->GetOwningNode();
            if (const auto* Existing = Cast<UK2Node_CallFunction>(Old); Existing && Existing->GetTargetFunction() == Function)
                return true;
            FGraphNodeCreator<UK2Node_CallFunction> Create(*Graph);
            auto* Decision = Create.CreateNode(false);
            Decision->SetFromFunction(Function);
            Decision->NodePosX = Sink->NodePosX - 325;
            Decision->NodePosY = Sink->NodePosY - 120;
            Create.Finalize();
            Input->BreakAllPinLinks();
            return Graph->GetSchema()->TryCreateConnection(Decision->GetReturnValuePin(), Input);
        };
        if (!ConnectDecision(TurnInput, TEXT("ShouldStartIdleTurn"))
            || !ConnectDecision(OffsetInput, TEXT("ShouldUseStanceAimOffset")))
            return 41;

        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        FCompilerResultsLog Results;
        FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Results);
        UE_LOG(LogTemp, Display, TEXT("Helldiver Aim/Turn policy Blueprint: %d errors, %d warnings"), Results.NumErrors, Results.NumWarnings);
        if (Results.NumErrors || !Blueprint->GeneratedClass)
            return 42;

        const FString File = FPaths::ConvertRelativePathToFull(
            FPaths::ProjectSavedDir() / TEXT("AimPolicy/ABP_Helldiver_Layer.uasset"));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *File, Args) ? 0 : 43;
    }

    int32 WireStableADS(UAnimBlueprint* Blueprint)
    {
        TArray<UEdGraph*> Graphs;
        Blueprint->GetAllGraphs(Graphs);
        const auto FindNode = [&Graphs](const TCHAR* Id) -> UEdGraphNode*
        {
            FGuid Guid;
            FGuid::Parse(Id, Guid);
            for (const UEdGraph* Graph : Graphs)
                for (UEdGraphNode* Node : Graph->Nodes)
                    if (Node->NodeGuid == Guid)
                        return Node;
            return nullptr;
        };

        auto* LocomotionBlend = Cast<UAnimGraphNode_LayeredBoneBlend>(FindNode(TEXT("FE8DB880478770FE94046B97A8409BCB")));
        auto* Upper = Cast<UAnimGraphNode_UseCachedPose>(FindNode(TEXT("1F2860C841721D6C43EF85AC645A9BA0")));
        auto* SaveBase = FindNode(TEXT("0B88DF6043B934B101EC20B5D61BFD26"));
        UEdGraph* Graph = LocomotionBlend ? LocomotionBlend->GetGraph() : nullptr;
        const UEdGraphSchema* Schema = Graph ? Graph->GetSchema() : nullptr;
        UEdGraphPin* BaseOut = LocomotionBlend ? LocomotionBlend->FindPin(TEXT("Pose"), EGPD_Output) : nullptr;
        UEdGraphPin* CacheIn = SaveBase ? SaveBase->FindPin(TEXT("Pose"), EGPD_Input) : nullptr;
        UFunction* WeightFunction = UHellDiverAnimInstance::StaticClass()->FindFunctionByName(
            GET_FUNCTION_NAME_CHECKED(UHellDiverAnimInstance, GetStableADSUpperBodyWeight));
        if (!Schema || !Upper || !Upper->SaveCachedPoseNode.IsValid() || !BaseOut || !CacheIn || !WeightFunction
            || BaseOut->LinkedTo.Num() != 1 || BaseOut->LinkedTo[0] != CacheIn)
        {
            UE_LOG(LogTemp, Error, TEXT("MK5 ADS setup: the original cache connection or ADS pose was not found"));
            return 30;
        }

        FGraphNodeCreator<UAnimGraphNode_LayeredBoneBlend> CreateBlend(*Graph);
        auto* Blend = CreateBlend.CreateNode(false);
        Blend->NodePosX = LocomotionBlend->NodePosX + 290;
        Blend->NodePosY = LocomotionBlend->NodePosY + 230;
        Blend->NodeComment = TEXT("ADS: preserve mesh-space spine and arm rotation through the lower-body turn");
        Blend->Node.bMeshSpaceRotationBlend = true;
        Blend->Node.CurveBlendOption = ECurveBlendOption::UseBasePose;
        Blend->Node.BlendWeights[0] = 0.f;
        FBranchFilter& Filter = Blend->Node.LayerSetup[0].BranchFilters.AddDefaulted_GetRef();
        Filter.BoneName = TEXT("spine_01");
        Filter.BlendDepth = 0;
        CreateBlend.Finalize();

        FGraphNodeCreator<UAnimGraphNode_UseCachedPose> CreateUpper(*Graph);
        auto* UpperADS = CreateUpper.CreateNode(false);
        UpperADS->NodePosX = Blend->NodePosX - 245;
        UpperADS->NodePosY = Blend->NodePosY + 110;
        UpperADS->SaveCachedPoseNode = Upper->SaveCachedPoseNode;
        CreateUpper.Finalize();
        UpperADS->GetNodeTitle(ENodeTitleType::ListView);

        FGraphNodeCreator<UK2Node_CallFunction> CreateWeight(*Graph);
        auto* Weight = CreateWeight.CreateNode(false);
        Weight->SetFromFunction(WeightFunction);
        Weight->NodePosX = Blend->NodePosX - 245;
        Weight->NodePosY = Blend->NodePosY + 165;
        CreateWeight.Finalize();

        BaseOut->BreakLinkTo(CacheIn);
        if (!Schema->TryCreateConnection(BaseOut, Blend->FindPin(TEXT("BasePose"), EGPD_Input))
            || !Schema->TryCreateConnection(UpperADS->FindPin(TEXT("Pose"), EGPD_Output), Blend->FindPin(TEXT("BlendPoses_0"), EGPD_Input))
            || !Schema->TryCreateConnection(Weight->GetReturnValuePin(), Blend->FindPin(TEXT("BlendWeights_0"), EGPD_Input))
            || !Schema->TryCreateConnection(Blend->FindPin(TEXT("Pose"), EGPD_Output), CacheIn))
        {
            UE_LOG(LogTemp, Error, TEXT("MK5 ADS setup: could not connect the new blend"));
            return 31;
        }

        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        FCompilerResultsLog Results;
        FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Results);
        UE_LOG(LogTemp, Display, TEXT("MK5 ADS compile: errors=%d warnings=%d blend=%s"),
            Results.NumErrors, Results.NumWarnings, *Blend->NodeGuid.ToString());
        if (Results.NumErrors || !Blueprint->GeneratedClass)
            return 32;

        const FString File = FPaths::ConvertRelativePathToFull(
            FPaths::ProjectSavedDir() / TEXT("ADSStableTurn/ABP_Helldiver_MK5.uasset"));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *File, Args) ? 0 : 33;
    }

    int32 WireLeftGrip(UAnimBlueprint* Blueprint)
    {
        TArray<UEdGraph*> Graphs;
        Blueprint->GetAllGraphs(Graphs);
        TArray<UAnimGraphNode_UpperBodyAim*> Solvers;
        for (const UEdGraph* Graph : Graphs)
        {
            for (UEdGraphNode* Node : Graph->Nodes)
            {
                if (auto* Solver = Cast<UAnimGraphNode_UpperBodyAim>(Node))
                {
                    Solvers.Add(Solver);
                }
            }
        }
        if (Solvers.IsEmpty())
        {
            UE_LOG(LogTemp, Error, TEXT("No upper body aim solver in the saved MK5 graph"));
            return 20;
        }

        const auto* EnableField = FindFProperty<FBoolProperty>(Blueprint->ParentClass, TEXT("bUseAnimGraphLeftHandIK"));
        if (!EnableField)
        {
            return 21;
        }

        for (UAnimGraphNode_UpperBodyAim* Solver : Solvers)
        {
            UEdGraph* Graph = Solver->GetGraph();
            const UEdGraphSchema* Schema = Graph->GetSchema();
            UEdGraphPin* Pose = Solver->FindPin(TEXT("Pose"), EGPD_Output);
            if (!Schema || !Pose || Pose->LinkedTo.Num() != 1)
            {
                UE_LOG(LogTemp, Error, TEXT("Unexpected post-aim pose links for %s"), *Solver->GetName());
                return 22;
            }

            UEdGraphPin* PreviousSink = Pose->LinkedTo[0];
            auto* IK = Cast<UAnimGraphNode_TwoBoneIK>(PreviousSink->GetOwningNode());
            if (!IK || IK->Node.IKBone.BoneName != FName(TEXT("hand_l")))
            {
                FGraphNodeCreator<UAnimGraphNode_TwoBoneIK> Create(*Graph);
                IK = Create.CreateNode(false);
                IK->NodePosX = Solver->NodePosX + 235;
                IK->NodePosY = Solver->NodePosY + 180;
                IK->Node.JointTargetLocationSpace = BCS_BoneSpace;
                IK->Node.JointTarget.BoneReference.BoneName = TEXT("lowerarm_l");
                IK->Node.JointTargetLocation = FVector::ZeroVector;
                Create.Finalize();
                Pose->BreakLinkTo(PreviousSink);
                if (!Schema->TryCreateConnection(Pose, IK->FindPin(TEXT("ComponentPose"), EGPD_Input))
                    || !Schema->TryCreateConnection(IK->FindPin(TEXT("Pose"), EGPD_Output), PreviousSink))
                {
                    return 23;
                }
            }

            IK->Modify();
            IK->Node.IKBone.BoneName = TEXT("hand_l");
            IK->Node.EffectorLocationSpace = BCS_BoneSpace;
            IK->Node.EffectorTarget.bUseSocket = false;
            IK->Node.EffectorTarget.BoneReference.BoneName = TEXT("hand_r");
            IK->Node.AlphaInputType = EAnimAlphaInputType::Float;
            IK->Node.bAllowStretching = false;
            IK->Node.bTakeRotationFromEffectorSpace = false;
            IK->Node.bMaintainEffectorRelRot = true;
            IK->NodeComment = TEXT("LeftGrip in the evaluated hand_r space after either aim solver");

            const FName Pins[] = {TEXT("EffectorLocation"), TEXT("Alpha")};
            const FName Functions[] = {
                GET_FUNCTION_NAME_CHECKED(UHellDiverAnimInstance, GetLeftHandEffectorInRightHandSpace),
                GET_FUNCTION_NAME_CHECKED(UHellDiverAnimInstance, GetPostAimLeftHandIKAlpha)};
            for (int32 I = 0; I < UE_ARRAY_COUNT(Pins); ++I)
            {
                UEdGraphPin* Input = IK->FindPin(Pins[I], EGPD_Input);
                UFunction* Function = UHellDiverAnimInstance::StaticClass()->FindFunctionByName(Functions[I]);
                if (!Input || !Function)
                {
                    UE_LOG(LogTemp, Error, TEXT("Missing input %s or function %s"), *Pins[I].ToString(), *Functions[I].ToString());
                    return 24;
                }
                auto* Existing = Input->LinkedTo.Num() == 1
                    ? Cast<UK2Node_CallFunction>(Input->LinkedTo[0]->GetOwningNode()) : nullptr;
                if (Existing && Existing->GetTargetFunction() == Function)
                {
                    continue;
                }

                FGraphNodeCreator<UK2Node_CallFunction> Create(*Graph);
                auto* Getter = Create.CreateNode(false);
                Getter->SetFromFunction(Function);
                Getter->NodePosX = IK->NodePosX - 310;
                Getter->NodePosY = IK->NodePosY + 150 + I * 95;
                Create.Finalize();
                Input->BreakAllPinLinks();
                if (!Schema->TryCreateConnection(Getter->GetReturnValuePin(), Input))
                {
                    return 25;
                }
            }
            UE_LOG(LogTemp, Display, TEXT("Post-aim hand_l IK connected: %s"), *IK->NodeGuid.ToString());
        }

        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
        FCompilerResultsLog Results;
        FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection, &Results);
        UE_LOG(LogTemp, Display, TEXT("LeftGrip compile: errors=%d warnings=%d"), Results.NumErrors, Results.NumWarnings);
        if (Results.NumErrors || !Blueprint->GeneratedClass)
        {
            return 26;
        }

        UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
        Defaults->Modify();
        EnableField->SetPropertyValue_InContainer(Defaults, true);
        const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("LeftGripGraph/ABP_Helldiver_MK5.uasset"));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *File, Args) ? 0 : 27;
    }
}

UUpperBodyAimPatchCommandlet::UUpperBodyAimPatchCommandlet()
{
    IsClient=false; IsServer=false; IsEditor=true; LogToConsole=true;
}
int32 UUpperBodyAimPatchCommandlet::Main(const FString& Params)
{
    if (FParse::Param(*Params, TEXT("WireAimAndTurnPolicy"))) return WireAimAndTurnPolicy();
    auto* BP = LoadObject<UAnimBlueprint>(nullptr,TEXT("/Game/Blueprints/HellDiver/Animation_Locomotion/ABP_Helldiver_MK5.ABP_Helldiver_MK5"));
    if (!BP) return 1;
    if (FParse::Param(*Params, TEXT("WireStableADS"))) return WireStableADS(BP);
    if (FParse::Param(*Params, TEXT("WireLeftGrip"))) return WireLeftGrip(BP);
    FGuid LegGuid, ConvertGuid;
    FGuid::Parse(TEXT("A7FF3CB1431D17B401778386B4A2065F"), LegGuid);
    FGuid::Parse(TEXT("123FE6304D4CE11A6B4ADFBD225A90BA"), ConvertGuid);
    UAnimGraphNode_LegIK* Legs=nullptr;
    UAnimGraphNode_ComponentToLocalSpace* Conversion=nullptr;
    TArray<UEdGraph*> Graphs; BP->GetAllGraphs(Graphs);
    for (UEdGraph* G : Graphs)
        for (UEdGraphNode* N : G->Nodes)
        {
            if (Cast<UAnimGraphNode_UpperBodyAim>(N)) return 2; // Never silently stack corrections.
            if (N->NodeGuid==LegGuid) Legs=Cast<UAnimGraphNode_LegIK>(N);
            if (N->NodeGuid==ConvertGuid) Conversion=Cast<UAnimGraphNode_ComponentToLocalSpace>(N);
        }
    if (!Legs || !Conversion || Legs->GetGraph()!=Conversion->GetGraph()) return 3;
    UEdGraphPin* Source=Legs->FindPin(TEXT("Pose"), EGPD_Output);
    UEdGraphPin* Sink=Conversion->FindPin(TEXT("ComponentPose"), EGPD_Input);
    if (!Source || !Sink || Source->LinkedTo.Num()!=1 || Source->LinkedTo[0]!=Sink || Sink->LinkedTo.Num()!=1) return 4;
    const TCHAR* Inputs[][2] = {
        {TEXT("TargetPosition"),TEXT("_targetPos_Mesh")},
        {TEXT("MuzzleInHand"),TEXT("_weaponOffset")},
        {TEXT("BodyForward"),TEXT("_aimBodyForwardMesh")},
        {TEXT("BodyUp"),TEXT("_aimBodyUpMesh")},
        {TEXT("LeftGripInHand"),TEXT("_upperBodyLeftGripInHand")},
        {TEXT("LeftHandAlpha"),TEXT("_upperBodyLeftHandAlpha")},
        {TEXT("Alpha"),TEXT("_upperBodyAimAlpha")}};
    for (const auto& Input : Inputs)
        if (!FindFProperty<FProperty>(BP->ParentClass, Input[1])) return 5;
    UEdGraph* Graph=Conversion->GetGraph();
    const auto* Schema=Graph->GetSchema();
    FGraphNodeCreator<UAnimGraphNode_UpperBodyAim> Create(*Graph);
    UAnimGraphNode_UpperBodyAim* Aim=Create.CreateNode(false);
    Aim->NodePosX=Legs->NodePosX+260; Aim->NodePosY=Legs->NodePosY;
    Aim->NodeComment=TEXT("Bounded spine rotation, evaluated-pose muzzle stabilization and same-frame left grip. Prone bypasses this node.");
    Create.Finalize();
    Source->BreakLinkTo(Sink);
    if (!Schema->TryCreateConnection(Source,Aim->FindPin(TEXT("ComponentPose"),EGPD_Input)) ||
        !Schema->TryCreateConnection(Aim->FindPin(TEXT("Pose"),EGPD_Output),Sink)) return 6;
    for (int32 I=0; I<UE_ARRAY_COUNT(Inputs); ++I)
    {
        FGraphNodeCreator<UK2Node_VariableGet> C(*Graph);
        auto* Getter=C.CreateNode(false);
        Getter->SetFromProperty(FindFProperty<FProperty>(BP->ParentClass,Inputs[I][1]),true,BP->ParentClass);
        Getter->NodePosX=Aim->NodePosX-300; Getter->NodePosY=Aim->NodePosY+150+I*90;
        C.Finalize();
        if (!Schema->TryCreateConnection(Getter->GetValuePin(),Aim->FindPin(Inputs[I][0],EGPD_Input))) return 7;
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
    FCompilerResultsLog Results;
    FKismetEditorUtilities::CompileBlueprint(BP,EBlueprintCompileOptions::SkipGarbageCollection,&Results);
    UE_LOG(LogTemp,Display,TEXT("UpperBodyAim compile: errors=%d warnings=%d node=%s"), Results.NumErrors,Results.NumWarnings,*Aim->NodeGuid.ToString());
    if (Results.NumErrors || Results.NumWarnings) return 8;
    const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("UpperBodyAimPatch/ABP_Helldiver_MK5.uasset"));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
    FSavePackageArgs Save; Save.TopLevelFlags=RF_Public|RF_Standalone; Save.SaveFlags=SAVE_NoError;
    if (!UPackage::SavePackage(BP->GetOutermost(),BP,*File,Save)) return 9;
    UE_LOG(LogTemp,Display,TEXT("Staged %s"),*File);
    return 0;
}
