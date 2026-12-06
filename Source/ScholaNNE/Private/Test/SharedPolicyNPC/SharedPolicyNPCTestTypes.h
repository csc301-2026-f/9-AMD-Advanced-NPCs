// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/DefaultPawn.h"
#include "SharedPolicyNPCTestTypes.generated.h"

/** Test-only pawn with the DesiredPolicyHead variable that the Lyra demo's StateTree tasks set. */
UCLASS(NotPlaceable, HideDropdown)
class ASharedPolicyNPCTestPawn : public ADefaultPawn
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FName DesiredPolicyHead = TEXT("expert_0");
};
