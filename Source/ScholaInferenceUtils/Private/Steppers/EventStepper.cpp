// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#include "Steppers/EventStepper.h"

#include "Events/EventNPCContext.h"
#include "Events/EventNPCSource.h"
#include "LogScholaInferenceUtils.h"
#include "UObject/Class.h"

bool UEventStepper::Init(const TArray<TScriptInterface<IAgent>>& InAgents, const TScriptInterface<IPolicy>& InPolicy){

    if (bExecutingInference){
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: cannot reinitialize during inference");
        return false;
    }

    if (InAgents.IsEmpty() || !IsValid(InPolicy.GetObject()) || !InPolicy.GetInterface()){
        UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: Init requires agents and a policy");
        return false;
    }

    TSet<UObject*> UniqueAgents;
    for (const TScriptInterface<IAgent>& Agent : InAgents){
        UObject* AgentObject = Agent.GetObject();
        if (!IsValid(AgentObject) || !AgentObject->GetClass()->ImplementsInterface(UAgent::StaticClass()) || UniqueAgents.Contains(AgentObject)){
            UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: Function received an invalid or duplicate agent");
            return false;
        }
        UniqueAgents.Add(AgentObject);
    }

    Shutdown();
    Agents = InAgents;
    Policy = InPolicy;
    UE_LOGFMT(LogScholaInferenceUtils, Log, "EventStepper initialized with {0} agents", Agents.Num());
    return true;
}

bool UEventStepper::IsRegisteredAgent(const UObject* Agent) const{

    if (!IsValid(Agent)){
        return false;
    }

    for (const auto& Entry : Agents){
        if(Entry.GetObject() == Agent){
            return true;
        }
    }
    return false;
}

bool UEventStepper::HasSubscription(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent, bool bAllAgents) const{

    for(const FEventSubscription& Entry : Subscriptions){
        if(Entry.Source.Get() == Source && Entry.EventName == EventName && Entry.bAllAgents == bAllAgents && (bAllAgents || Entry.Agent.Get() == Agent)){
            return true;
        }
    }
    return false;
}

bool UEventStepper::SubscribeToEvent(UEventNPCSourceComponent* Source, FName EventName){

    if(bPendingShutdown || !IsValid(Source) || EventName.IsNone() || Agents.IsEmpty() || !IsValid(Policy.GetObject()) || HasSubscription(Source, EventName, nullptr, true)){
        return false;
    }

    Source->OnGameplayEvent.AddUniqueDynamic(this, &UEventStepper::HandleGameplayEvent);

    Subscriptions.RemoveAll(
        [Source, EventName](const FEventSubscription& Entry){
            return Entry.Source.Get() == Source && Entry.EventName == EventName;
        });

    FEventSubscription& Entry = Subscriptions.AddDefaulted_GetRef();
    Entry.Source = Source;
    Entry.EventName = EventName;
    Entry.bAllAgents = true;
    return true;
}

bool UEventStepper::SubscribeAgentToEvent(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent){

    if(bPendingShutdown || !IsValid(Source) || EventName.IsNone() || !IsRegisteredAgent(Agent) || !IsValid(Policy.GetObject()) || HasSubscription(Source, EventName, Agent, false)){
        return false;
    }

    for (FEventSubscription& Entry : Subscriptions){
        if(Entry.Source.Get() == Source && Entry.EventName == EventName && Entry.bAllAgents){
            const int32 Index = Entry.ExcludedAgents.IndexOfByPredicate(
                [Agent](const TWeakObjectPtr<UObject>& Excluded){
                    return Excluded.Get() == Agent;
                });
            if(Index == INDEX_NONE){
                return false;
            }
            Entry.ExcludedAgents.RemoveAt(Index);
            return true;
        }
    }

    Source->OnGameplayEvent.AddUniqueDynamic(this, &UEventStepper::HandleGameplayEvent);

    FEventSubscription& Entry = Subscriptions.AddDefaulted_GetRef();
    Entry.Source = Source;
    Entry.EventName = EventName;
    Entry.Agent = Agent;
    Entry.bAllAgents = false;
    return true;
}

void UEventStepper::RemoveBindingIfUnused(UEventNPCSourceComponent* Source){
    if(!IsValid(Source)){
        return;
    }

    for (const FEventSubscription& Entry : Subscriptions){
        if(Entry.Source.Get() == Source){
            return;
        }
    }

    Source->OnGameplayEvent.RemoveDynamic(this, &UEventStepper::HandleGameplayEvent);
}

bool UEventStepper::UnsubscribeFromEvent(UEventNPCSourceComponent* Source, FName EventName){

    if (!IsValid(Source) || EventName.IsNone()){
        return false;
    }

    const int32 Count = Subscriptions.RemoveAll(
        [Source, EventName](const FEventSubscription& Entry)
        {
            return Entry.Source.Get() == Source &&
                   Entry.EventName == EventName;
        });

    RemoveBindingIfUnused(Source);
    return Count > 0;
}

bool UEventStepper::UnsubscribeAgentFromEvent(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent){
    if (!IsValid(Source) || EventName.IsNone() || !IsRegisteredAgent(Agent)){
        return false;
    }

    for (FEventSubscription& Entry : Subscriptions){
        if(Entry.Source.Get() == Source && Entry.EventName == EventName && Entry.bAllAgents){
            const bool bExcluded = Entry.ExcludedAgents.ContainsByPredicate(
                [Agent](const TWeakObjectPtr<UObject>& Excluded){
                    return Excluded.Get() == Agent;
                });
            if(bExcluded){
                return false;
            }
            Entry.ExcludedAgents.Add(Agent);
            return true;
        }
    }

    const int32 Count = Subscriptions.RemoveAll(
        [Source, EventName, Agent](const FEventSubscription& Entry)
        {
            return Entry.Source.Get() == Source &&
                   Entry.EventName == EventName &&
                   !Entry.bAllAgents && Entry.Agent.Get() == Agent;
        });

    RemoveBindingIfUnused(Source);
    return Count > 0;
}

void UEventStepper::UnsubscribeFromAllEvents(){

    for (const FEventSubscription& Entry : Subscriptions){
        if (UEventNPCSourceComponent* Source = Entry.Source.Get()){
            if (IsValid(Source)){
                Source->OnGameplayEvent.RemoveDynamic(this, &UEventStepper::HandleGameplayEvent);
            }
        }
    }
    Subscriptions.Empty();
    PendingEvents.Empty();
}

void UEventStepper::Shutdown(){

    if (bExecutingInference){
        bPendingShutdown = true;
        PendingEvents.Empty();
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: Shutdown will finish when inference returns");
        return;
    }

    UnsubscribeFromAllEvents();
    Agents.Empty();
    Policy = TScriptInterface<IPolicy>();
    LastEventName = NAME_None;
    bPendingShutdown = false;
}

void UEventStepper::BeginDestroy(){

    UnsubscribeFromAllEvents();
    Super::BeginDestroy();
}

void UEventStepper::HandleGameplayEvent(UEventNPCSourceComponent* Source, FName EventName){

    if (!IsValid(Source) || EventName.IsNone() || bPendingShutdown){
        return;
    }

    if (bExecutingInference){
        if (PendingEvents.Num() >= 64){
            UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: event queue full; dropping event {0}", *EventName.ToString());
            return;
        }

        FPendingGameplayEvent& Pending = PendingEvents.AddDefaulted_GetRef();
        Pending.Source = Source;
        Pending.EventName = EventName;
        return;
    }

    bExecutingInference = true;
    ProcessGameplayEvent(Source, EventName);
    FinishInvocation();
}


void UEventStepper::ProcessGameplayEvent(UEventNPCSourceComponent* Source, FName EventName){

    if (bPendingShutdown || !IsValid(Source) || EventName.IsNone()){
        return;
    }

    TArray<TScriptInterface<IAgent>> SelectedAgents;

    for (const TScriptInterface<IAgent>& Agent : Agents){
        UObject* AgentObject = Agent.GetObject();

        if(!IsValid(AgentObject)){
            continue;
        }

        bool bMatches = false;
        for (const FEventSubscription& Entry : Subscriptions){

            if(Entry.Source.Get() != Source || Entry.EventName != EventName){
                continue;
            }

            if(Entry.bAllAgents){
                bMatches = !Entry.ExcludedAgents.ContainsByPredicate([AgentObject](const TWeakObjectPtr<UObject>& Excluded){
                    return Excluded.Get() == AgentObject;
                });
            } else {
                bMatches = Entry.Agent.Get() == AgentObject;
            }

            if(bMatches){
                break;
            }
        }

        if (bMatches){
            SelectedAgents.Add(Agent);
        }
    }

    if (SelectedAgents.IsEmpty()){
        return;
    }

    LastEventName = EventName;

    for (const TScriptInterface<IAgent>& Agent : SelectedAgents){
        if(bPendingShutdown){
            return;
        }

        UObject* AgentObject = Agent.GetObject();

        if (!IsValid(AgentObject)){
            UE_LOG(LogTemp, Warning, TEXT("EventStepper: selected agent is invalid during context delivery"));
            continue;
        }

        const bool bHasContextReceiver = AgentObject->GetClass()->ImplementsInterface(UEventNPCContextReceiver::StaticClass());
        if (!bHasContextReceiver){
            continue;
        }

        const UFunction* Callback = AgentObject->FindFunction(FName(TEXT("ReceiveGameplayEvent")));
        const UClass* CallbackOwner = Callback ? Callback->GetOuterUClass() : nullptr;
        const bool bBlueprintOverride = CallbackOwner && CallbackOwner->HasAnyClassFlags(CLASS_CompiledFromBlueprint);

        if (IEventNPCContextReceiver* NativeReceiver = Cast<IEventNPCContextReceiver>(AgentObject)){
            if(!bBlueprintOverride){
                NativeReceiver->ReceiveGameplayEvent_Implementation(Source, EventName);
                continue;
            }
        }

        IEventNPCContextReceiver::Execute_ReceiveGameplayEvent(AgentObject, Source, EventName);
    }

    if(bPendingShutdown){
        return;
    }

    UE_LOGFMT(LogScholaInferenceUtils, Log, "EventStepper: event {0} selected {1} agent(s)", *EventName.ToString(), SelectedAgents.Num());
    RunInference(SelectedAgents);
}

void UEventStepper::FinishInvocation(){

    int32 Processed = 0;
    while (!bPendingShutdown && !PendingEvents.IsEmpty() && Processed < 256){
        const FPendingGameplayEvent Pending = PendingEvents[0];
        PendingEvents.RemoveAt(0);
        Processed++;

        if (UEventNPCSourceComponent* Source = Pending.Source.Get()){
            if (IsValid(Source)){
                ProcessGameplayEvent(Source, Pending.EventName);
            }
        }
    }

    if (!PendingEvents.IsEmpty()){
        if(!bPendingShutdown){
            UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: event drain limit reached; dropping {0} pending events", PendingEvents.Num());
        }
        PendingEvents.Empty();
    }

    bExecutingInference = false;
    if(bPendingShutdown){
        Shutdown();
    }
}

void UEventStepper::TriggerInference(){

    if (bExecutingInference || bPendingShutdown){
        return;
    }

    bExecutingInference = true;
    LastEventName = NAME_None;
    RunInference(Agents);
    FinishInvocation();
}

bool UEventStepper::RunInference(const TArray<TScriptInterface<IAgent>>& SelectedAgents){

    if (SelectedAgents.IsEmpty() || !IsValid(Policy.GetObject())){
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: inference skipped (uninitialized or no agents)");
        return false;
    }

    if (Policy->IsInferenceBusy()){
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: policy busy; event skipped");
        return false;
    }

    TArray<TScriptInterface<IAgent>> LiveAgents;
    TArray<TInstancedStruct<FPoint>> Observations;
    LiveAgents.Reserve(SelectedAgents.Num());
    Observations.Reserve(SelectedAgents.Num());

    for (const TScriptInterface<IAgent>& Agent : SelectedAgents){
        if(bPendingShutdown){
            return false;
        }

        UObject* AgentObject = Agent.GetObject();
        if (!IsValid(AgentObject)){
            continue;
        }
        TInstancedStruct<FPoint> Observation;
        IAgent::Execute_Observe(AgentObject, Observation);
        Observations.Add(MoveTemp(Observation));
        LiveAgents.Add(Agent);
    }

    if (bPendingShutdown || LiveAgents.IsEmpty()){
        return false;
    }

    TArray<TInstancedStruct<FPoint>> Actions;
    if (!Policy->BatchedThink(Observations, Actions)){
        UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: policy inference failed");
        return false;
    }

    if(bPendingShutdown){
        return false;
    }

    if (Actions.Num() != LiveAgents.Num()){
        UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: action count mismatch ({0} vs {1})", Actions.Num(), LiveAgents.Num());
        return false;
    }

    for (int32 Index = 0; Index < LiveAgents.Num(); Index++){
        if(bPendingShutdown){
            return false;
        }

        if (UObject* AgentObject = LiveAgents[Index].GetObject()){
            if (IsValid(AgentObject)){
                IAgent::Execute_Act(AgentObject, Actions[Index]);
            }
        }
    }
    return true;

}
