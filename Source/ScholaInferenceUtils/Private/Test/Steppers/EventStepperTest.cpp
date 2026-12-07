// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#include "EventStepperTestTypes.h"

#include "Events/EventNPCSource.h"
#include "Misc/AutomationTest.h"
#include "Points/BoxPoint.h"
#include "Spaces/BoxSpace.h"
#include "Steppers/EventStepper.h"
#include "UObject/StrongObjectPtr.h"

EAgentStatus UEventStepperTestAgent::GetStatus_Implementation(){
    return Status;
}

void UEventStepperTestAgent::SetStatus_Implementation(EAgentStatus NewStatus){
    Status = NewStatus;
}

void UEventStepperTestAgent::Define_Implementation(FInteractionDefinition& OutDefinition){
    OutDefinition.ObsSpaceDefn = TInstancedStruct<FSpace>::Make<FBoxSpace>(TArray<float>{0.f}, TArray<float>{10.f});
    OutDefinition.ActionSpaceDefn = TInstancedStruct<FSpace>::Make<FBoxSpace>(TArray<float>{0.f}, TArray<float>{10.f});
}

void UEventStepperTestAgent::ReceiveGameplayEvent_Implementation(UEventNPCSourceComponent* Source, FName EventName){
    ContextCalls++;
    LastEvent = EventName;
}

void UEventStepperTestAgent::Observe_Implementation(FInstancedStruct& OutObservation){
    ObserveCalls++;
    OutObservation = FInstancedStruct::Make<FBoxPoint>(FBoxPoint(TArray<float>{static_cast<float>(ContextCalls)}));
}

void UEventStepperTestAgent::Act_Implementation(const FInstancedStruct& Action){
    ActCalls++;

    if(bBroadcastNestedEventOnAct){
        bBroadcastNestedEventOnAct = false;
        if (UEventNPCSourceComponent* Source = NestedSource.Get()){
            Source->BroadcastGameplayEvent(NestedEvent);
            if(UEventStepperTestAgent* Target = NestedTarget.Get()){
                NestedTargetActsAfterBroadcast = Target->ActCalls;
            }
        }
    }

    if(bShutdownOnAct){
        bShutdownOnAct = false;
        if(UEventStepper* Stepper = StepperToShutdown.Get()){
            Stepper->Shutdown();
        }
    }

    if(const FBoxPoint* Point = Action.GetPtr<FBoxPoint>()){
        if(!Point->Values.IsEmpty()){
            LastAction = Point->Values[0];
        }
    }
}

bool UEventStepperTestPolicy::Init(const FInteractionDefinition& Definition){
    return true;
}

bool UEventStepperTestPolicy::Think(const TInstancedStruct<FPoint>& Observation, TInstancedStruct<FPoint>& OutAction){

    ThinkCalls++;
    if(bFailInference){
        return false;
    }

    OutAction = TInstancedStruct<FPoint>::Make<FBoxPoint>(FBoxPoint(TArray<float>{7.f}));
    return true;
}

bool UEventStepperTestPolicy::IsInferenceBusy() const{
    return bBusy;
}

#if WITH_DEV_AUTOMATION_TESTS

namespace EventStepperTests{
    const FName Turn(TEXT("PlayerTurnEnded"));
    const FName Alarm(TEXT("AlarmTriggered"));

    struct FFixture{
        TStrongObjectPtr<UEventStepper> Stepper;
        TStrongObjectPtr<UEventStepperTestPolicy> Policy;
        TStrongObjectPtr<UEventNPCSourceComponent> Source;
        TStrongObjectPtr<UEventNPCSourceComponent> OtherSource;
        TArray<TStrongObjectPtr<UEventStepperTestAgent>> Agents;

        explicit FFixture(int32 Count = 3)
            : Stepper(NewObject<UEventStepper>(GetTransientPackage()))
            , Policy(NewObject<UEventStepperTestPolicy>(GetTransientPackage()))
            , Source(NewObject<UEventNPCSourceComponent>(GetTransientPackage()))
            , OtherSource(NewObject<UEventNPCSourceComponent>(GetTransientPackage()))
        {
            for(int32 Index = 0; Index < Count; ++Index){
                Agents.Emplace(NewObject<UEventStepperTestAgent>(GetTransientPackage()));
            }
        }

        bool Initialize(){

            if(Agents.IsEmpty()){
                return false;
            }

            FInteractionDefinition Definition;
            IAgent::Execute_Define(Agents[0].Get(), Definition);
            if(!Policy->Init(Definition)){
                return false;
            }

            TArray<TScriptInterface<IAgent>> AgentRefs;

            for(const auto& Agent : Agents){
                TScriptInterface<IAgent> Ref;
                Ref.SetObject(Agent.Get());
                Ref.SetInterface(static_cast<IAgent*>(Agent.Get()));
                AgentRefs.Add(Ref);
            }

            TScriptInterface<IPolicy> PolicyRef;
            PolicyRef.SetObject(Policy.Get());
            PolicyRef.SetInterface(static_cast<IPolicy*>(Policy.Get()));
            return Stepper->Init(AgentRefs, PolicyRef);
        }

        ~FFixture(){
            if(Stepper.IsValid()){
                Stepper->Shutdown();
            }
        }
    };
}

#define EVENT_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperFilteringTest, "Schola.EventNPC.Filtering", EVENT_TEST_FLAGS)

bool FEventStepperFilteringTest::RunTest(const FString& Parameters){
    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize three agents"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Turn/agent0 subscription"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestTrue(TEXT("Turn/agent1 subscription"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[1].Get()));
    TestTrue(TEXT("Alarm/agent2 subscription"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Alarm, F.Agents[2].Get()));

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Agent 0 acted"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Agent 1 acted"), F.Agents[1]->ActCalls, 1);
    TestEqual(TEXT("Agent 2 did not act"), F.Agents[2]->ActCalls, 0);
    TestEqual(TEXT("Two policy decisions"), F.Policy->ThinkCalls, 2);
    TestEqual(TEXT("Context before observe (agent 0)"), F.Agents[0]->ContextCalls, 1);
    TestEqual(TEXT("Policy action received"), F.Agents[0]->LastAction, 7.f);
    TestEqual(TEXT("Recorded event"), F.Stepper->GetLastEventName(), Turn);

    F.Source->BroadcastGameplayEvent(Alarm);
    TestEqual(TEXT("Alarm subscriber acted"), F.Agents[2]->ActCalls, 1);
    TestEqual(TEXT("Total policy decisions"), F.Policy->ThinkCalls, 3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperUnsubscribeTest, "Schola.EventNPC.Unsubscribe", EVENT_TEST_FLAGS)

bool FEventStepperUnsubscribeTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    for (const auto& Agent : F.Agents){
        TestTrue(TEXT("Subscribe"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, Agent.Get()));
    }

    F.Source->BroadcastGameplayEvent(Turn);
    TestTrue(TEXT("Remove only agent 0"), F.Stepper->UnsubscribeAgentFromEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestEqual(TEXT("Two subscriptions remain"), F.Stepper->GetSubscriptionCount(), 2);

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Agent 0 stayed at one act"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Agent 1 acted twice"), F.Agents[1]->ActCalls, 2);
    TestEqual(TEXT("Agent 2 acted twice"), F.Agents[2]->ActCalls, 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperDuplicateTest, "Schola.EventNPC.InvalidAndDuplicateSubscriptions", EVENT_TEST_FLAGS)

bool FEventStepperDuplicateTest::RunTest(const FString& Parameters){
    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }
    TestTrue(TEXT("First subscription succeeds"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestFalse(TEXT("Exact duplicate rejected"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestFalse(TEXT("Unnamed event rejected"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), NAME_None, F.Agents[0].Get()));
    TestFalse(TEXT("Null source rejected"), F.Stepper->SubscribeAgentToEvent(nullptr, Turn, F.Agents[0].Get()));

    TStrongObjectPtr<UEventStepperTestAgent> Stranger(NewObject<UEventStepperTestAgent>(GetTransientPackage()));
    TestFalse(TEXT("Unregistered agent rejected"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, Stranger.Get()));
    TestEqual(TEXT("Only one subscription"), F.Stepper->GetSubscriptionCount(), 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperSourceIsolationTest, "Schola.EventNPC.SourceIsolationAndRepeatedEvents", EVENT_TEST_FLAGS)

bool FEventStepperSourceIsolationTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe source A"),
        F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    F.OtherSource->BroadcastGameplayEvent(Turn);
    F.Source->BroadcastGameplayEvent(Alarm);
    TestEqual(TEXT("Wrong source/event ignored"), F.Agents[0]->ActCalls, 0);

    F.Source->BroadcastGameplayEvent(Turn);
    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Two correct broadcasts run twice"), F.Agents[0]->ActCalls, 2);
    TestEqual(TEXT("No action from others"), F.Agents[1]->ActCalls, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperShutdownTest, "Schola.EventNPC.Shutdown", EVENT_TEST_FLAGS)

bool FEventStepperShutdownTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe all agents"), F.Stepper->SubscribeToEvent(F.Source.Get(), Turn));
    F.Source->BroadcastGameplayEvent(Turn);

    for(const auto& Agent : F.Agents){
        TestEqual(TEXT("All three ran exactly once"), Agent->ActCalls, 1);
    }

    F.Stepper->Shutdown();
    TestEqual(TEXT("Subscriptions cleared"), F.Stepper->GetSubscriptionCount(), 0);
    TestEqual(TEXT("Event state cleared"), F.Stepper->GetLastEventName(), NAME_None);
    F.Source->BroadcastGameplayEvent(Turn);
    for (const auto& Agent : F.Agents){
        TestEqual(TEXT("No further actions after shutdown"), Agent->ActCalls, 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperBusyTest, "Schola.EventNPC.BusyPolicy", EVENT_TEST_FLAGS)

bool FEventStepperBusyTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F(1);

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe agent"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    F.Policy->bBusy = true;
    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("No action when policy busy"), F.Agents[0]->ActCalls, 0);
    TestEqual(TEXT("No think when policy busy"), F.Policy->ThinkCalls, 0);

    F.Policy->bBusy = false;
    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Runs when no longer busy"), F.Agents[0]->ActCalls, 1);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperWildcardExclusionTest, "Schola.EventNPC.WildcardExclusion", EVENT_TEST_FLAGS)

bool FEventStepperWildcardExclusionTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F;

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe all three"), F.Stepper->SubscribeToEvent(F.Source.Get(), Turn));
    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Agent 0 initially acted"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Agent 1 initially acted"), F.Agents[1]->ActCalls, 1);
    TestEqual(TEXT("Agent 2 initially acted"), F.Agents[2]->ActCalls, 1);

    TestTrue(TEXT("Exclude agent 0 from wildcard"), F.Stepper->UnsubscribeAgentFromEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestEqual(TEXT("Wildcard remains a single subscription"), F.Stepper->GetSubscriptionCount(), 1);
    TestFalse(TEXT("Second removal is rejected"), F.Stepper->UnsubscribeAgentFromEvent(F.Source.Get(), Turn, F.Agents[0].Get()));

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Excluded agent 0 did not act again"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Agent 1 acted twice"), F.Agents[1]->ActCalls, 2);
    TestEqual(TEXT("Agent 2 acted twice"), F.Agents[2]->ActCalls, 2);

    TestTrue(TEXT("Resubscribe excluded agent"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestEqual(TEXT("Restored wildcard still uses one record"), F.Stepper->GetSubscriptionCount(), 1);

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Agent 0 restored"), F.Agents[0]->ActCalls, 2);
    TestEqual(TEXT("Agent 1 acted three times"), F.Agents[1]->ActCalls, 3);
    TestEqual(TEXT("Agent 2 acted three times"), F.Agents[2]->ActCalls, 3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperNestedQueueTest, "Schola.EventNPC.NestedEventQueue", EVENT_TEST_FLAGS)

bool FEventStepperNestedQueueTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F(2);

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe turn agent"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));
    TestTrue(TEXT("Subscribe alarm agent"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Alarm, F.Agents[1].Get()));

    F.Agents[0]->bBroadcastNestedEventOnAct = true;
    F.Agents[0]->NestedSource = F.Source.Get();
    F.Agents[0]->NestedEvent = Alarm;
    F.Agents[0]->NestedTarget = F.Agents[1].Get();

    F.Source->BroadcastGameplayEvent(Turn);

    TestEqual(TEXT("First event executed"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Nested event executed once"), F.Agents[1]->ActCalls, 1);
    TestEqual(TEXT("Nested event was not executed recursively"), F.Agents[0]->NestedTargetActsAfterBroadcast, 0);
    TestEqual(TEXT("Both events reached policy"), F.Policy->ThinkCalls, 2);
    TestEqual(TEXT("Nested event context delivered"), F.Agents[1]->LastEvent, Alarm);
    TestEqual(TEXT("Last event is queued event"), F.Stepper->GetLastEventName(), Alarm);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperInvalidReinitTest, "Schola.EventNPC.InvalidReinitPreservesState", EVENT_TEST_FLAGS)

bool FEventStepperInvalidReinitTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F(1);

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe before reinitialization"), F.Stepper->SubscribeAgentToEvent(F.Source.Get(), Turn, F.Agents[0].Get()));

    const TArray<TScriptInterface<IAgent>> EmptyAgents;
    const TScriptInterface<IPolicy> EmptyPolicy;
    AddExpectedError(TEXT("EventStepper: Init requires agents and a policy"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Invalid reinitialization fails"), F.Stepper->Init(EmptyAgents, EmptyPolicy));

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("Old configuration still infers"), F.Agents[0]->ActCalls, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEventStepperDeferredShutdownTest, "Schola.EventNPC.DeferredShutdown", EVENT_TEST_FLAGS)

bool FEventStepperDeferredShutdownTest::RunTest(const FString& Parameters){

    using namespace EventStepperTests;
    FFixture F(2);

    if(!TestTrue(TEXT("Initialize"), F.Initialize())){
        return false;
    }

    TestTrue(TEXT("Subscribe all agents"), F.Stepper->SubscribeToEvent(F.Source.Get(), Turn));

    F.Agents[0]->bShutdownOnAct = true;
    F.Agents[0]->StepperToShutdown = F.Stepper.Get();
    F.Source->BroadcastGameplayEvent(Turn);

    TestEqual(TEXT("First agent executed action"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("Second agent skipped after shutdown request"), F.Agents[1]->ActCalls, 0);
    TestEqual(TEXT("Subscriptions cleared after invocation"), F.Stepper->GetSubscriptionCount(), 0);
    TestEqual(TEXT("Event name reset on shutdown"), F.Stepper->GetLastEventName(), NAME_None);

    F.Source->BroadcastGameplayEvent(Turn);
    TestEqual(TEXT("No further actions"), F.Agents[0]->ActCalls, 1);
    TestEqual(TEXT("No actions for other agent"), F.Agents[1]->ActCalls, 0);
    return true;
}

#undef EVENT_TEST_FLAGS
#endif
