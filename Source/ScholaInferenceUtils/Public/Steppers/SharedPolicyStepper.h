// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ScriptInterface.h"
#include "Policies/SharedPolicyInterface.h"
#include "Policies/SharedPolicyTypes.h"
#include "SharedPolicyStepper.generated.h"

/**
 * @brief Synchronous stepper that routes each NPC through a named shared-policy head.
 *
 * IStepper::Init only accepts IPolicy and cannot carry per-NPC heads, so this
 * class is not an IStepper. Init takes FSharedNPCBinding rows plus ISharedPolicy.
 * Step() collects observations, looks up heads with FindHeadForAgent, calls
 * BatchedThinkWithHeads, then applies actions in binding order. UpdateAgentHead()
 * moves one NPC to another head between steps.
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class SCHOLAINFERENCEUTILS_API USharedPolicyStepper : public UObject
{
	GENERATED_BODY()

public:
	/** NPC-to-head assignments, in batch order. */
	UPROPERTY(BlueprintReadOnly, Category = "Schola|SharedPolicy")
	TArray<FSharedNPCBinding> NPCBindings;

	/** Policy that implements BatchedThinkWithHeads. */
	UPROPERTY(BlueprintReadOnly, Category = "Schola|SharedPolicy")
	TScriptInterface<ISharedPolicy> Policy;

	/**
	 * @brief Stores bindings and policy after validation against the policy's registered heads.
	 *
	 * A call made while Step() runs is rejected and leaves the current bindings and policy in place.
	 *
	 * @param[in] InBindings One head per NPC. Empty, duplicate, or unknown heads fail.
	 * @param[in] InPolicy Native ISharedPolicy. Blueprint-only implementations and destroyed policies are rejected.
	 * @return True if the stepper is ready for Step().
	 */
	UFUNCTION(BlueprintCallable, Category = "Schola|Stepper")
	bool Init(const TArray<FSharedNPCBinding>& InBindings, const TScriptInterface<ISharedPolicy>& InPolicy);

	/**
	 * @brief One observe → BatchedThinkWithHeads → act cycle.
	 *
	 * Applies no actions if the policy is missing or destroyed, or if head lookup, inference, or the
	 * action count fails. A call made while Step() is already running, for example from an agent's
	 * Observe or Act, is rejected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Schola|Stepper")
	void Step();

	/**
	 * @brief Moves one bound NPC to another registered head, starting with the next Step().
	 *
	 * The updated bindings must pass SharedPolicyUtils::ValidateNPCBindings against the policy's current
	 * heads, the same check Init() applies. Only this NPC's head changes and binding order is kept.
	 * Assigning the head the NPC already uses succeeds and changes nothing. Call on the game thread
	 * between Step() calls; calls from other threads are rejected. A call made while Step() runs, for
	 * example from an agent's Observe or Act, is also rejected: Step() reads each head as it collects
	 * that NPC's row, so the change would reach only part of the batch.
	 *
	 * @param[in] Agent NPC already bound to this stepper. Matched by object, so Blueprint-implemented agents work.
	 * @param[in] NewHead Head registered on the current policy.
	 * @return True if the NPC now uses NewHead. On false, the reason is logged and no binding changes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Schola|Stepper")
	bool UpdateAgentHead(const TScriptInterface<IAgent>& Agent, FName NewHead);

private:
	/** True while Step() runs. Init(), Step(), and UpdateAgentHead() reject calls made then. */
	bool bStepping = false;
};
