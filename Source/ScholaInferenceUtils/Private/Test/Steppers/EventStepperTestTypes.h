// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Agent/AgentInterface.h"
#include "Policies/PolicyInterface.h"
#include "Events/EventNPCContext.h"
#include "EventStepperTestTypes.generated.h"

class UEventStepper;

UCLASS(Transient)
class UEventStepperTestAgent : public UObject, public IAgent, public IEventNPCContextReceiver{
    GENERATED_BODY()

public:
    int32 ObserveCalls = 0;
    int32 ActCalls = 0;
    int32 ContextCalls = 0;
    FName LastEvent = NAME_None;
    float LastAction = 0.f;
    EAgentStatus Status = EAgentStatus::Running;

    bool bBroadcastNestedEventOnAct = false;
    bool bShutdownOnAct = false;
    TWeakObjectPtr<UEventNPCSourceComponent> NestedSource;
    FName NestedEvent = NAME_None;
    TWeakObjectPtr<UEventStepperTestAgent> NestedTarget;
    TWeakObjectPtr<UEventStepper> StepperToShutdown;
    int32 NestedTargetActsAfterBroadcast = -1;

    virtual EAgentStatus GetStatus_Implementation() override;
    virtual void SetStatus_Implementation(EAgentStatus NewStatus) override;
    virtual void Define_Implementation(FInteractionDefinition& OutDefinition) override;
    virtual void Observe_Implementation(FInstancedStruct& OutObservation) override;
    virtual void Act_Implementation(const FInstancedStruct& Action) override;
    virtual void ReceiveGameplayEvent_Implementation(UEventNPCSourceComponent* Source, FName EventName) override;
};

UCLASS(Transient)
class UEventStepperTestPolicy : public UObject, public IPolicy{
    GENERATED_BODY()

public:
    int32 ThinkCalls = 0;
    bool bBusy = false;
    bool bFailInference = false;

    virtual bool Init(const FInteractionDefinition& Definition) override;
    virtual bool Think(const TInstancedStruct<FPoint>& Observation, TInstancedStruct<FPoint>& OutAction) override;
    virtual bool IsInferenceBusy() const override;
};
