#include "Steppers/EventStepper.h"

#include "Events/EventNPCContext.h"
#include "Events/EventNPCSource.h"
#include "LogScholaInferenceUtils.h"

bool UEventStepper::Init(const TArray<TScriptInterface<IAgent>>& InAgents, const TScriptInterface<IPolicy>& InPolicy){

    if (bExecutingInference){
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: cannot reinitialize during inference");
        return false;
    }

    Shutdown();

    if (InAgents.IsEmpty() || !IsValid(InPolicy.GetObject())){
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

    if(!IsValid(Source) || EventName.IsNone() || Agents.IsEmpty() || !IsValid(Policy.GetObject()) || HasSubscription(Source, EventName, nullptr, true)){
        return false;
    }

    Source->OnGameplayEvent.AddUniqueDynamic(this, &UEventStepper::HandleGameplayEvent);

    FEventSubscription& Entry = Subscriptions.AddDefaulted_GetRef();
    Entry.Source = Source;
    Entry.EventName = EventName;
    Entry.bAllAgents = true;
    return true;
}

bool UEventStepper::SubscribeAgentToEvent(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent){

    if(!IsValid(Source) || EventName.IsNone() || !IsRegisteredAgent(Agent) || !IsValid(Policy.GetObject()) || HasSubscription(Source, EventName, Agent, false)){
        return false;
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
    if (!IsValid(Source) || EventName.IsNone() || !IsValid(Agent)){
        return false;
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
}

void UEventStepper::Shutdown(){

    if (bExecutingInference){
        UE_LOGFMT(LogScholaInferenceUtils, Warning, "EventStepper: Shutdown deferred by caller until inference finishes");
        return;
    }

    UnsubscribeFromAllEvents();
    Agents.Empty();
    Policy = TScriptInterface<IPolicy>();
    LastEventName = NAME_None;
}

void UEventStepper::BeginDestroy(){

    UnsubscribeFromAllEvents();
    Super::BeginDestroy();
}

void UEventStepper::HandleGameplayEvent(UEventNPCSourceComponent* Source, FName EventName){

    if (!IsValid(Source) || EventName.IsNone() || bExecutingInference){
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

            if(Entry.Source.Get() == Source && Entry.EventName == EventName && (Entry.bAllAgents || Entry.Agent.Get() == AgentObject)){
                bMatches = true;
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


    TGuardValue<bool> Guard(bExecutingInference, true);
    LastEventName = EventName;


    for (const TScriptInterface<IAgent>& Agent : SelectedAgents){
        UObject* AgentObject = Agent.GetObject();

        if (!IsValid(AgentObject)){
            UE_LOG(LogTemp, Warning, TEXT("EventStepper: selected agent is invalid during context delivery"));
            continue;
        }

        const bool bHasContextReceiver = AgentObject->GetClass()->ImplementsInterface(UEventNPCContextReceiver::StaticClass());
        UE_LOG(LogTemp, Warning, TEXT("EventStepper context: agent=%s, supportsContext=%s, event=%s"), *GetNameSafe(AgentObject), bHasContextReceiver ? TEXT("YES") : TEXT("NO"), *EventName.ToString());

        if (IEventNPCContextReceiver* NativeReceiver = Cast<IEventNPCContextReceiver>(AgentObject)){
            NativeReceiver->ReceiveGameplayEvent_Implementation(Source, EventName);
            UE_LOG(LogTemp, Warning, TEXT("EventStepper context: native callback delivered to %s"), *GetNameSafe(AgentObject));
        }
        else if (bHasContextReceiver){
            IEventNPCContextReceiver::Execute_ReceiveGameplayEvent(AgentObject, Source, EventName);
            UE_LOG(LogTemp, Warning, TEXT("EventStepper context: Blueprint callback dispatched to %s"), *GetNameSafe(AgentObject));
        }
    }

    UE_LOGFMT(LogScholaInferenceUtils, Log, "EventStepper: event {0} selected {1} agent(s)", *EventName.ToString(), SelectedAgents.Num());
    RunInference(SelectedAgents);
}

void UEventStepper::TriggerInference(){

    if (bExecutingInference){
        return;
    }

    TGuardValue<bool> Guard(bExecutingInference, true);
    LastEventName = NAME_None;
    RunInference(Agents);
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
        UObject* AgentObject = Agent.GetObject();
        if (!IsValid(AgentObject)){
            continue;
        }
        TInstancedStruct<FPoint> Observation;
        IAgent::Execute_Observe(AgentObject, Observation);
        Observations.Add(MoveTemp(Observation));
        LiveAgents.Add(Agent);
    }

    if (LiveAgents.IsEmpty()){
        return false;
    }

    TArray<TInstancedStruct<FPoint>> Actions;
    if (!Policy->BatchedThink(Observations, Actions)){
        UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: policy inference failed");
        return false;
    }

    if (Actions.Num() != LiveAgents.Num()){
        UE_LOGFMT(LogScholaInferenceUtils, Error, "EventStepper: action count mismatch ({0} vs {1})", Actions.Num(), LiveAgents.Num());
        return false;
    }

    for (int32 Index = 0; Index < LiveAgents.Num(); Index++){
        if (UObject* AgentObject = LiveAgents[Index].GetObject()){
            if (IsValid(AgentObject)){
                IAgent::Execute_Act(AgentObject, Actions[Index]);
            }
        }
    }
    return true;

}
