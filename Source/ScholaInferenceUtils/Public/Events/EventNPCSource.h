// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EventNPCSource.generated.h"

class UEventNPCSourceComponent;


DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnNPCGameplayEvent, UEventNPCSourceComponent*, Source, FName, EventName);


UCLASS(ClassGroup=(Schola), meta=(BlueprintSpawnableComponent))
class SCHOLAINFERENCEUTILS_API UEventNPCSourceComponent : public UActorComponent{
    GENERATED_BODY()

public:

    UPROPERTY(BlueprintAssignable, Category="Schola|Events")
    FOnNPCGameplayEvent OnGameplayEvent;

    UFUNCTION(BlueprintCallable, Category="Schola|Events")
    void BroadcastGameplayEvent(FName EventName);
};
