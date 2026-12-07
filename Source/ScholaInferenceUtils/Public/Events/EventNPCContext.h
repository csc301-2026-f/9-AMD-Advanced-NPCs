// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "EventNPCContext.generated.h"

class UEventNPCSourceComponent;

UINTERFACE(BlueprintType, Blueprintable)
class SCHOLAINFERENCEUTILS_API UEventNPCContextReceiver : public UInterface{
    GENERATED_BODY()
};

class SCHOLAINFERENCEUTILS_API IEventNPCContextReceiver{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Schola|Events")
    void ReceiveGameplayEvent(UEventNPCSourceComponent* Source, FName EventName);

    virtual void ReceiveGameplayEvent_Implementation(UEventNPCSourceComponent* Source, FName EventName){}

};
