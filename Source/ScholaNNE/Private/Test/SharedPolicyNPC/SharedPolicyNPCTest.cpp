// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "Points/BoxPoint.h"
#include "Points/MultiDiscretePoint.h"
#include "Policies/NNEPerHeadSharedPolicy.h"
#include "SharedPolicyNPC/SharedPolicyNPCManager.h"
#include "SharedPolicyNPC/SharedPolicyPawnAgent.h"
#include "SharedPolicyNPCTestTypes.h"
#include "Spaces/BoxSpace.h"
#include "Steppers/SharedPolicyStepper.h"
#include "Tests/AutomationCommon.h"

#include <limits>

// Named, not anonymous: unity builds would collide on an anonymous helper.
namespace SharedPolicyNPCTest
{
    const FName Patrol(TEXT("expert_0"));
    const FName Chase(TEXT("expert_1"));

    /** Head and action expected for one NPC after a decision step. */
    struct FExpected
    {
        ASharedPolicyNPCTestPawn* Pawn;
        FName Head;
        FVector2D Action;
    };

    /** Starts play with a plain game mode, so that the host project's game mode spawns nothing. */
    bool BeginPlay(FAutomationTestBase& Test, FTestWorldWrapper& Wrapper)
    {
        if (!Wrapper.CreateTestWorld(EWorldType::Game))
        {
            Test.AddError(TEXT("Could not create a test world."));
            return false;
        }
        Wrapper.GetTestWorld()->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
        if (!Wrapper.BeginPlayInTestWorld())
        {
            Test.AddError(TEXT("Could not begin play in the test world."));
            return false;
        }
        return true;
    }

    template <typename T>
    T* Spawn(UWorld* World, const FVector& Location, float Yaw = 0.f)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags = RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        return World->SpawnActor<T>(T::StaticClass(), FTransform(FRotator(0.f, Yaw, 0.f), Location), Params);
    }

    /** Spawns a pawn that has the head variable, possessed by a new ControllerT. */
    template <typename ControllerT = AAIController>
    ASharedPolicyNPCTestPawn* SpawnNPC(UWorld* World, const FVector& Location, float Yaw, FName Head)
    {
        ASharedPolicyNPCTestPawn* Pawn = Spawn<ASharedPolicyNPCTestPawn>(World, Location, Yaw);
        Pawn->DesiredPolicyHead = Head;
        Spawn<ControllerT>(World, Location)->Possess(Pawn);
        return Pawn;
    }

    TInstancedStruct<FPoint> MakeBox(TArray<float> Values)
    {
        return TInstancedStruct<FPoint>::Make<FBoxPoint>(MoveTemp(Values));
    }

    void TestValues(FAutomationTestBase& Test, const FString& Label, const TInstancedStruct<FPoint>& Point,
        const TArray<float>& Expected)
    {
        const FBoxPoint* Box = Point.GetPtr<FBoxPoint>();
        if (!Test.TestNotNull(*FString::Printf(TEXT("%s is a FBoxPoint"), *Label), Box)
            || !Test.TestEqual(*FString::Printf(TEXT("%s width"), *Label), Box->Values.Num(), Expected.Num()))
        {
            return;
        }
        for (int32 Index = 0; Index < Expected.Num(); ++Index)
        {
            Test.TestEqual(*FString::Printf(TEXT("%s value %d"), *Label, Index), Box->Values[Index], Expected[Index], 1e-4f);
        }
    }

    void TestVector(FAutomationTestBase& Test, const FString& Label, const FVector2D& Actual, const FVector2D& Expected)
    {
        Test.TestTrue(*FString::Printf(TEXT("%s: expected %s, got %s"), *Label, *Expected.ToString(), *Actual.ToString()),
            Actual.Equals(Expected, 1e-4));
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyNPCAdapterTest, "Schola.Inference.SharedPolicy.NPC.Adapter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedPolicyNPCAdapterTest::RunTest(const FString&)
{
    using namespace SharedPolicyNPCTest;

    FTestWorldWrapper Wrapper;
    if (!BeginPlay(*this, Wrapper))
    {
        return false;
    }
    UWorld* World = Wrapper.GetTestWorld();

    // Faces +Y, so its second patrol point is 600 cm toward +Y.
    ASharedPolicyNPCTestPawn* Pawn = SpawnNPC(World, FVector(1000.f, 0.f, 0.f), 90.f, Patrol);
    ASharedPolicyNPCTestPawn* Target = Spawn<ASharedPolicyNPCTestPawn>(World, FVector(1030.f, -40.f, 0.f));
    auto* Agent = NewObject<USharedPolicyPawnAgent>();
    Agent->Initialize(Pawn, 600.f);
    TestTrue(TEXT("The agent controls its pawn"), Agent->GetPawn() == Pawn);
    TestTrue(TEXT("The first patrol target is 600 cm ahead"), Agent->GetPatrolTarget().Equals(FVector(1000.f, 600.f, 0.f), 0.1));

    FInteractionDefinition Definition;
    IAgent::Execute_Define(Agent, Definition);
    const FBoxSpace* ObservationSpace = Definition.ObsSpaceDefn.GetPtr<FBoxSpace>();
    const FBoxSpace* ActionSpace = Definition.ActionSpaceDefn.GetPtr<FBoxSpace>();
    TestTrue(TEXT("The observation space is a box of 4 values"), ObservationSpace && ObservationSpace->GetNumDimensions() == 4);
    TestTrue(TEXT("The action space is a box of 2 values"), ActionSpace && ActionSpace->GetNumDimensions() == 2);

    // Far targets give unit offsets; a target 50 cm away gives an offset of length 0.5. No chase target gives zeros.
    TInstancedStruct<FPoint> Observation;
    IAgent::Execute_Observe(Agent, Observation);
    TestValues(*this, TEXT("Observation without a chase target"), Observation, {0.f, 1.f, 0.f, 0.f});
    Agent->SetChaseTarget(Target);
    IAgent::Execute_Observe(Agent, Observation);
    TestValues(*this, TEXT("Observation with a chase target"), Observation, {0.f, 1.f, 0.3f, -0.4f});

    Agent->BeginDecision();
    IAgent::Execute_Act(Agent, MakeBox({0.6f, -0.8f}));
    TestTrue(TEXT("A valid action is accepted"), Agent->ReceivedAction());
    TestVector(*this, TEXT("Accepted movement input"), Agent->GetMoveInput(), FVector2D(0.6, -0.8));
    Agent->ApplyMovementInput();
    TestTrue(TEXT("The pawn receives the action as movement input"),
        Pawn->GetPendingMovementInputVector().Equals(FVector(0.6, -0.8, 0.0), 1e-4));
    Pawn->ConsumeMovementInputVector();
    const AAIController* Controller = Cast<AAIController>(Pawn->GetController());
    TestTrue(TEXT("The controller faces the movement direction"), Controller
        && (Controller->GetFocalPoint() - Pawn->GetPawnViewLocation()).GetSafeNormal2D().Equals(FVector(0.6, -0.8, 0.0), 1e-3));

    Agent->BeginDecision();
    IAgent::Execute_Act(Agent, MakeBox({2.f, -3.f}));
    TestVector(*this, TEXT("Out-of-range values are clamped"), Agent->GetMoveInput(), FVector2D(1.0, -1.0));

    AddExpectedError(TEXT("Rejected action"), EAutomationExpectedErrorFlags::Contains, 3);
    Agent->BeginDecision();
    TInstancedStruct<FPoint> Discrete;
    Discrete.InitializeAs<FMultiDiscretePoint>(TArray<int>{1});
    IAgent::Execute_Act(Agent, Discrete);
    IAgent::Execute_Act(Agent, MakeBox({0.1f, 0.2f, 0.3f}));
    IAgent::Execute_Act(Agent, MakeBox({std::numeric_limits<float>::quiet_NaN(), 0.f}));
    TestFalse(TEXT("Wrong types, wrong widths, and NaN are rejected"), Agent->ReceivedAction());
    TestTrue(TEXT("A rejected action leaves the pawn idle"), Agent->GetMoveInput().IsZero());

    Pawn->SetActorLocation(FVector(1000.f, 560.f, 0.f));
    Agent->UpdatePatrol(150.f);
    TestTrue(TEXT("Reaching a patrol point turns the pawn back"), Agent->GetPatrolTarget().Equals(FVector(1000.f, 0.f, 0.f), 0.1));

    Pawn->Destroy();
    TestNull(TEXT("A destroyed pawn is dropped"), Agent->GetPawn());
    IAgent::Execute_Observe(Agent, Observation);
    TestValues(*this, TEXT("Observation of a destroyed pawn"), Observation, {0.f, 0.f, 0.f, 0.f});
    Agent->BeginDecision();
    IAgent::Execute_Act(Agent, MakeBox({0.6f, -0.8f}));
    TestFalse(TEXT("No action is applied to a destroyed pawn"), Agent->ReceivedAction());
    Agent->ApplyMovementInput();
    Agent->ReleaseMovementControl();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyNPCFocusReleaseTest, "Schola.Inference.SharedPolicy.NPC.FocusRelease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedPolicyNPCFocusReleaseTest::RunTest(const FString&)
{
    using namespace SharedPolicyNPCTest;

    FTestWorldWrapper Wrapper;
    if (!BeginPlay(*this, Wrapper))
    {
        return false;
    }
    UWorld* World = Wrapper.GetTestWorld();

    // As in Lyra, the controller unpossesses each dying pawn, outlives it, and possesses the respawned pawn.
    ASharedPolicyNPCTestPawn* First = SpawnNPC(World, FVector(1000.f, 0.f, 0.f), 0.f, Patrol);
    AAIController* Controller = Cast<AAIController>(First->GetController());
    if (!TestNotNull(TEXT("The NPC has an AI controller"), Controller))
    {
        return false;
    }
    const auto Focus = [Controller] { return Controller->GetFocalPointForPriority(EAIFocusPriority::Gameplay); };
    const auto MakeAgent = [](APawn* Pawn)
    {
        auto* Agent = NewObject<USharedPolicyPawnAgent>();
        Agent->Initialize(Pawn, 600.f);
        return Agent;
    };

    USharedPolicyPawnAgent* FirstAgent = MakeAgent(First);
    IAgent::Execute_Act(FirstAgent, MakeBox({1.f, 0.f}));
    TestTrue(TEXT("Act() focuses the controller"), FAISystem::IsValidLocation(Focus()));
    Controller->UnPossess();
    First->Destroy();
    FirstAgent->ReleaseMovementControl();
    TestFalse(TEXT("Releasing a destroyed pawn clears the focus its controller kept"), FAISystem::IsValidLocation(Focus()));

    // The second pawn dies too, and the agent of the respawned third pawn acts before the second agent is released.
    ASharedPolicyNPCTestPawn* Second = Spawn<ASharedPolicyNPCTestPawn>(World, FVector(0.f, 1000.f, 0.f));
    Controller->Possess(Second);
    USharedPolicyPawnAgent* SecondAgent = MakeAgent(Second);
    IAgent::Execute_Act(SecondAgent, MakeBox({0.f, 1.f}));
    Controller->UnPossess();
    Second->Destroy();
    ASharedPolicyNPCTestPawn* Third = Spawn<ASharedPolicyNPCTestPawn>(World, FVector(0.f, -1000.f, 0.f));
    Controller->Possess(Third);
    USharedPolicyPawnAgent* ThirdAgent = MakeAgent(Third);
    IAgent::Execute_Act(ThirdAgent, MakeBox({-1.f, 0.f}));
    const FVector ThirdFocus = Focus();
    TestTrue(TEXT("The new agent focuses the reused controller"), FAISystem::IsValidLocation(ThirdFocus));
    SecondAgent->ReleaseMovementControl();
    TestEqual(TEXT("Releasing the old agent keeps the new agent's focus"), Focus(), ThirdFocus);

    // A focus set after Act(), for example by the restarted behavior tree, survives any number of releases.
    const FVector TreeFocus(5.f, 5.f, 5.f);
    Controller->SetFocalPoint(TreeFocus);
    ThirdAgent->ReleaseMovementControl();
    ThirdAgent->ReleaseMovementControl();
    TestEqual(TEXT("Releasing twice keeps a focus set after Act()"), Focus(), TreeFocus);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedPolicyNPCManagerTest, "Schola.Inference.SharedPolicy.NPC.Manager",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedPolicyNPCManagerTest::RunTest(const FString&)
{
    using namespace SharedPolicyNPCTest;

    FTestWorldWrapper Wrapper;
    if (!BeginPlay(*this, Wrapper))
    {
        return false;
    }
    UWorld* World = Wrapper.GetTestWorld();

    // Player 0 stands at the origin. As in Lyra, its pawn has the head variable, but it must never be registered.
    ASharedPolicyNPCTestPawn* Player = SpawnNPC<APlayerController>(World, FVector::ZeroVector, 0.f, Chase);
    // Neither a pawn without a controller nor an AI pawn without the head variable is an NPC.
    Spawn<ASharedPolicyNPCTestPawn>(World, FVector(-500.f, 500.f, 0.f));
    Spawn<AAIController>(World, FVector::ZeroVector)->Possess(Spawn<ADefaultPawn>(World, FVector(500.f, -500.f, 0.f)));

    // Each patrol pair points along the NPC's facing; each chase pair points at the player.
    ASharedPolicyNPCTestPawn* A = SpawnNPC(World, FVector(1000.f, 0.f, 0.f), 90.f, Patrol); // patrol (0, 1), chase (-1, 0)
    ASharedPolicyNPCTestPawn* B = SpawnNPC(World, FVector(0.f, 1000.f, 0.f), 0.f, Chase); // patrol (1, 0), chase (0, -1)
    ASharedPolicyNPCTestPawn* C = SpawnNPC(World, FVector(30.f, -40.f, 0.f), 180.f, Chase); // patrol (-1, 0), chase (-0.3, 0.4)

    ASharedPolicyNPCManager* Manager = Spawn<ASharedPolicyNPCManager>(World, FVector::ZeroVector);
    if (!TestNotNull(TEXT("Manager"), Manager) || !TestNotNull(TEXT("BeginPlay created the policy"), Manager->GetPolicy())
        || !TestTrue(TEXT("The policy loaded both models"), Manager->GetPolicy()->IsReady()))
    {
        return false;
    }
    UNNEPerHeadSharedPolicy* Policy = Manager->GetPolicy();
    USharedPolicyStepper* Stepper = Manager->GetStepper();
    TSet<FName> Heads;
    Policy->GetRegisteredHeads(Heads);
    TestTrue(TEXT("The policy registers exactly expert_0 and expert_1"),
        Heads.Num() == 2 && Heads.Contains(Patrol) && Heads.Contains(Chase));

    // Runs one decision step, then checks every NPC's bound head and the action the real models produced for it.
    const auto Step = [&](const TCHAR* Label, int64 ModelCalls, std::initializer_list<FExpected> Rows)
    {
        Manager->RunDecision();
        TestEqual(*FString::Printf(TEXT("%s: registered NPCs"), Label), Manager->GetAgents().Num(), int32(Rows.size()));
        TestEqual(*FString::Printf(TEXT("%s: one model call per active head"), Label), Manager->GetLastModelCalls(), ModelCalls);
        TestEqual(*FString::Printf(TEXT("%s: actions applied"), Label), Manager->GetLastActionsApplied(), int32(Rows.size()));
        TestTrue(*FString::Printf(TEXT("%s: the same stepper and policy serve every step"), Label),
            Manager->GetStepper() == Stepper && Manager->GetPolicy() == Policy);
        for (const FExpected& Row : Rows)
        {
            const FString NPC = FString::Printf(TEXT("%s: %s"), Label, *Row.Pawn->GetName());
            TestEqual(*(NPC + TEXT(" head")), Manager->GetBoundHead(Row.Pawn), Row.Head);
            const USharedPolicyPawnAgent* Agent = Manager->FindAgent(Row.Pawn);
            if (TestNotNull(*(NPC + TEXT(" is registered")), Agent))
            {
                TestVector(*this, NPC + TEXT(" action"), Agent->GetMoveInput(), Row.Action);
            }
        }
    };

    Step(TEXT("Initial heads"), 2, {{A, Patrol, {0, 1}}, {B, Chase, {0, -1}}, {C, Chase, {-0.3, 0.4}}});
    TestNull(TEXT("The player's pawn is never registered"), Manager->FindAgent(Player));

    B->DesiredPolicyHead = Patrol;
    Step(TEXT("B switches to patrol"), 2, {{A, Patrol, {0, 1}}, {B, Patrol, {1, 0}}, {C, Chase, {-0.3, 0.4}}});

    C->DesiredPolicyHead = Patrol;
    Step(TEXT("All patrol"), 1, {{A, Patrol, {0, 1}}, {B, Patrol, {1, 0}}, {C, Patrol, {-1, 0}}});

    A->DesiredPolicyHead = Chase;
    Step(TEXT("A switches to chase"), 2, {{A, Chase, {-1, 0}}, {B, Patrol, {1, 0}}, {C, Patrol, {-1, 0}}});

    AddExpectedMessage(TEXT("is not a registered head"), ELogVerbosity::Warning);
    A->DesiredPolicyHead = FName(TEXT("Unknown"));
    Step(TEXT("An unknown head falls back to patrol"), 1, {{A, Patrol, {0, 1}}, {B, Patrol, {1, 0}}, {C, Patrol, {-1, 0}}});

    // As in Lyra, C's controller unpossesses C before C is destroyed, outlives it, and possesses the respawned D.
    AAIController* ControllerC = Cast<AAIController>(C->GetController());
    if (!TestNotNull(TEXT("C has an AI controller"), ControllerC))
    {
        return false;
    }
    const auto IsFocused = [ControllerC]
    {
        return FAISystem::IsValidLocation(ControllerC->GetFocalPointForPriority(EAIFocusPriority::Gameplay));
    };
    TestTrue(TEXT("C's action focuses its controller"), IsFocused());
    ControllerC->UnPossess();
    C->Destroy();
    Step(TEXT("C is destroyed"), 1, {{A, Patrol, {0, 1}}, {B, Patrol, {1, 0}}});
    TestFalse(TEXT("Dropping C from the roster clears its controller's focus"), IsFocused());

    ASharedPolicyNPCTestPawn* D = Spawn<ASharedPolicyNPCTestPawn>(World, FVector(0.f, -1000.f, 0.f)); // chase (0, 1)
    D->DesiredPolicyHead = Chase;
    ControllerC->Possess(D);
    Step(TEXT("D spawns"), 2, {{A, Patrol, {0, 1}}, {B, Patrol, {1, 0}}, {D, Chase, {0, 1}}});
    TestTrue(TEXT("D's action focuses the reused controller"), IsFocused());

    // Fewer frames than one decision interval: the manager's Tick feeds the last actions to the pawns every frame.
    const FVector StartA = A->GetActorLocation();
    const FVector StartB = B->GetActorLocation();
    const FVector StartD = D->GetActorLocation();
    const FVector StartPlayer = Player->GetActorLocation();
    for (int32 Frame = 0; Frame < 10; ++Frame)
    {
        Wrapper.TickTestWorld(0.016f);
    }
    const auto MovedAlong = [](const FVector& Start, const AActor* Actor, const FVector& Direction)
    {
        const FVector Delta = Actor->GetActorLocation() - Start;
        return Delta.Size2D() > 1.0 && FVector::DotProduct(Delta.GetSafeNormal2D(), Direction) > 0.99;
    };
    TestTrue(TEXT("A walks toward its patrol point"), MovedAlong(StartA, A, FVector(0, 1, 0)));
    TestTrue(TEXT("B walks toward its patrol point"), MovedAlong(StartB, B, FVector(1, 0, 0)));
    TestTrue(TEXT("D walks toward the player"), MovedAlong(StartD, D, FVector(0, 1, 0)));
    TestTrue(TEXT("The player's pawn is not moved"), Player->GetActorLocation().Equals(StartPlayer, 0.01));

    Manager->Destroy();
    for (const ASharedPolicyNPCTestPawn* NPC : {A, B, D})
    {
        const AAIController* Controller = Cast<AAIController>(NPC->GetController());
        TestTrue(*FString::Printf(TEXT("Stopping clears the focus of %s's controller"), *NPC->GetName()),
            Controller && !FAISystem::IsValidLocation(Controller->GetFocalPointForPriority(EAIFocusPriority::Gameplay)));
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
