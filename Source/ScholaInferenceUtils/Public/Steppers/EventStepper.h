// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Steppers/StepperInterface.h"
#include "Agent/AgentInterface.h"
#include "Policies/PolicyInterface.h"
#include "EventStepper.generated.h"

class UEventNPCSourceComponent;

UCLASS(BlueprintType, Blueprintable)
class SCHOLAINFERENCEUTILS_API UEventStepper : public UObject, public IStepper
{
    GENERATED_BODY()

public:

    UFUNCTION(BlueprintCallable, Category="Schola|Stepper")
    bool Init(const TArray<TScriptInterface<IAgent>>& InAgents, const TScriptInterface<IPolicy>& InPolicy) override;

    UFUNCTION(BlueprintCallable, Category="Schola|Stepper")
    void TriggerInference();

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    bool SubscribeToEvent(UEventNPCSourceComponent* Source, FName EventName);

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    bool SubscribeAgentToEvent(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent);

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    bool UnsubscribeFromEvent(UEventNPCSourceComponent* Source, FName EventName);

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    bool UnsubscribeAgentFromEvent(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent);

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    void UnsubscribeFromAllEvents();

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    void Shutdown();

    UFUNCTION(BlueprintPure, Category="Schola|Events")
    FName GetLastEventName() const { return LastEventName; }

    UFUNCTION(BlueprintPure, Category="Schola|Events")
    int32 GetSubscriptionCount() const { return Subscriptions.Num(); }

    virtual void BeginDestroy() override;

private:
    struct FEventSubscription
    {
        TWeakObjectPtr<UEventNPCSourceComponent> Source;
        FName EventName = NAME_None;
        TWeakObjectPtr<UObject> Agent;
        bool bAllAgents = false;
        TArray<TWeakObjectPtr<UObject>> ExcludedAgents;
    };

    struct FPendingGameplayEvent
    {
        TWeakObjectPtr<UEventNPCSourceComponent> Source;
        FName EventName = NAME_None;
    };

    UPROPERTY()
    TArray<TScriptInterface<IAgent>> Agents;

    UPROPERTY()
    TScriptInterface<IPolicy> Policy;

    TArray<FEventSubscription> Subscriptions;
    TArray<FPendingGameplayEvent> PendingEvents;
    bool bExecutingInference = false;
    bool bPendingShutdown = false;
    FName LastEventName = NAME_None;

    UFUNCTION()
    void HandleGameplayEvent(UEventNPCSourceComponent* Source, FName EventName);

    bool IsRegisteredAgent(const UObject* Agent) const;
    bool HasSubscription(UEventNPCSourceComponent* Source, FName EventName, UObject* Agent, bool bAllAgents) const;
    void RemoveBindingIfUnused(UEventNPCSourceComponent* Source);
    void ProcessGameplayEvent(UEventNPCSourceComponent* Source, FName EventName);
    void FinishInvocation();
    bool RunInference(const TArray<TScriptInterface<IAgent>>& SelectedAgents);
};