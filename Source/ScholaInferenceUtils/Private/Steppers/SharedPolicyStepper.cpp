// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "Steppers/SharedPolicyStepper.h"
#include "Agent/AgentInterface.h"
#include "LogScholaInferenceUtils.h"

bool USharedPolicyStepper::Init(const TArray<FSharedNPCBinding>& InBindings,
	const TScriptInterface<ISharedPolicy>& InPolicy)
{
	if (bStepping)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Init(): Cannot initialize during Step()!");
		return false;
	}

	NPCBindings.Reset();
	Policy = nullptr;

	ISharedPolicy* Shared = InPolicy.GetInterface();
	if (!IsValid(InPolicy.GetObject()) || !Shared)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::Init(): Initialized with no native ISharedPolicy!");
		return false;
	}

	TSet<FName> RegisteredHeads;
	Shared->GetRegisteredHeads(RegisteredHeads);
	FString Error;
	if (!SharedPolicyUtils::ValidateNPCBindings(InBindings, RegisteredHeads, &Error))
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Init(): {0}", Error);
		return false;
	}

	NPCBindings = InBindings;
	Policy = InPolicy;
	return true;
}

void USharedPolicyStepper::Step()
{
	if (bStepping)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Step(): Step() is already running!");
		return;
	}
	TGuardValue<bool> StepGuard(bStepping, true);
	if (NPCBindings.Num() == 0)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Step(): No NPC bindings to step!");
		return;
	}

	ISharedPolicy* Shared = Policy.GetInterface();
	if (!IsValid(Policy.GetObject()) || !Shared)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Step(): No policy to use for stepping!");
		return;
	}

	TArray<TInstancedStruct<FPoint>> Observations;
	TArray<FName> Heads;
	Observations.Reserve(NPCBindings.Num());
	Heads.Reserve(NPCBindings.Num());

	for (const FSharedNPCBinding& Binding : NPCBindings)
	{
		UObject* AgentObject = Binding.Agent.GetObject();
		if (!IsValid(AgentObject))
		{
			UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Step(): Binding has no valid agent!");
			return;
		}

		FName Head;
		if (!SharedPolicyUtils::FindHeadForAgent(NPCBindings, Binding.Agent, Head))
		{
			UE_LOGFMT(LogScholaInferenceUtils, Error,
				"USharedPolicyStepper::Step(): No head for agent '{0}'!", AgentObject->GetName());
			return;
		}

		TInstancedStruct<FPoint> Observation;
		IAgent::Execute_Observe(AgentObject, Observation);
		Observations.Add(MoveTemp(Observation));
		Heads.Add(Head);
	}

	TArray<TInstancedStruct<FPoint>> Actions;
	if (!Shared->BatchedThinkWithHeads(Observations, Heads, Actions))
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::Step(): Policy failed to think!");
		return;
	}
	if (Actions.Num() != NPCBindings.Num())
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::Step(): Number of actions ({0}) does not match number of agents ({1})!",
			Actions.Num(), NPCBindings.Num());
		return;
	}

	for (int32 Index = 0; Index < NPCBindings.Num(); ++Index)
	{
		UObject* AgentObject = NPCBindings[Index].Agent.GetObject();
		if (IsValid(AgentObject))
		{
			IAgent::Execute_Act(AgentObject, Actions[Index]);
		}
	}
}

bool USharedPolicyStepper::UpdateAgentHead(const TScriptInterface<IAgent>& Agent, FName NewHead)
{
	if (!IsInGameThread())
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::UpdateAgentHead(): Must be called on the game thread!");
		return false;
	}

	if (bStepping)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::UpdateAgentHead(): Cannot change heads during Step()!");
		return false;
	}

	ISharedPolicy* Shared = Policy.GetInterface();
	if (!IsValid(Policy.GetObject()) || !Shared)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::UpdateAgentHead(): No valid policy; call Init() first!");
		return false;
	}

	const UObject* AgentObject = Agent.GetObject();
	if (!IsValid(AgentObject))
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::UpdateAgentHead(): No valid agent to update!");
		return false;
	}

	// Match by object: Blueprint-implemented agents have no native interface pointer.
	const int32 Index = NPCBindings.IndexOfByPredicate(
		[AgentObject](const FSharedNPCBinding& Binding) { return Binding.Agent.GetObject() == AgentObject; });
	if (Index == INDEX_NONE)
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error,
			"USharedPolicyStepper::UpdateAgentHead(): Agent '{0}' is not bound to this stepper!", AgentObject->GetName());
		return false;
	}

	TArray<FSharedNPCBinding> UpdatedBindings = NPCBindings;
	UpdatedBindings[Index].Head = NewHead;
	TSet<FName> RegisteredHeads;
	Shared->GetRegisteredHeads(RegisteredHeads);
	FString Error;
	if (!SharedPolicyUtils::ValidateNPCBindings(UpdatedBindings, RegisteredHeads, &Error))
	{
		UE_LOGFMT(LogScholaInferenceUtils, Error, "USharedPolicyStepper::UpdateAgentHead(): {0}", Error);
		return false;
	}

	NPCBindings[Index].Head = NewHead;
	return true;
}
