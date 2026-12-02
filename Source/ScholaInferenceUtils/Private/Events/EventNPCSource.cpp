#include "Events/EventNPCSource.h"

void UEventNPCSourceComponent::BroadcastGameplayEvent(FName EventName)
{
    if(EventName.IsNone()){
        UE_LOG(LogTemp, Warning, TEXT("EventNPCSource: ignored unnamed event"));
        return;
    }

    OnGameplayEvent.Broadcast(this, EventName);
}