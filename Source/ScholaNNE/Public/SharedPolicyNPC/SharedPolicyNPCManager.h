// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SharedPolicyNPCManager.generated.h"

class APawn;
class UNNEPerHeadSharedPolicy;
class USharedPolicyPawnAgent;
class USharedPolicyStepper;
struct FSharedNPCBinding;

/**
 * @brief Drives every eligible AI pawn in the world through one shared policy and one USharedPolicyStepper.
 *
 * A pawn is eligible while an AAIController possesses it and its class has an FName property named
 * DesiredHeadProperty, such as a Blueprint variable that a StateTree task sets. Player-controlled pawns are never
 * registered. Each eligible pawn gets one USharedPolicyPawnAgent, and every agent shares one
 * UNNEPerHeadSharedPolicy (Architecture C) with two embedded deterministic models: PatrolHead returns the agent's
 * patrol offset and ChaseHead returns its offset to player 0's pawn.
 *
 * Every DecisionInterval the manager moves agents whose desired head changed with UpdateAgentHead(), rebuilds the
 * bindings if pawns appeared or disappeared, and runs one Step(). Every frame it feeds each pawn its latest action
 * as movement input. A registered pawn's behavior tree is stopped so that it cannot compete for movement. The
 * manager releases each pawn when it leaves the roster or when the manager is destroyed during play; see
 * USharedPolicyPawnAgent::ReleaseMovementControl().
 *
 * The policy runs its models on NNERuntimeORTCpu, so the NNERuntimeORT plugin must be enabled.
 */
UCLASS(ClassGroup = Schola, meta = (DisplayName = "Shared Policy NPC Manager"))
class SCHOLANNE_API ASharedPolicyNPCManager : public AActor
{
	GENERATED_BODY()

public:
	ASharedPolicyNPCManager();

	/** Seconds between decision steps. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC", meta = (ClampMin = "0.05"))
	float DecisionInterval = 0.2f;

	/** FName property on each NPC pawn that holds the head the NPC requests. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC")
	FName DesiredHeadProperty = TEXT("DesiredPolicyHead");

	/** Head that steers toward the NPC's patrol points. NPCs that request an unknown head use it as well. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC")
	FName PatrolHead = TEXT("expert_0");

	/** Head that steers toward player 0's pawn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC")
	FName ChaseHead = TEXT("expert_1");

	/** Distance from an NPC's first patrol point, where it was registered, to its second, along its facing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC", meta = (ClampMin = "0"))
	float PatrolDistance = 600.f;

	/** Distance at which an NPC has reached its patrol point and turns toward the other one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC", meta = (ClampMin = "0"))
	float PatrolAcceptanceRadius = 150.f;

	/** Decision steps between metric log lines. The step after a head or roster change is always logged. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schola|SharedPolicyNPC", meta = (ClampMin = "1"))
	int32 MetricsLogInterval = 10;

	/** Creates the stepper and the policy with its two head models. Called by BeginPlay. */
	bool InitializePolicy();

	/** Syncs desired heads, refreshes the roster, and runs one Step(). Called every DecisionInterval. */
	void RunDecision();

	/** Feeds every agent's latest action to its pawn. Called every frame. */
	void ApplyMovementInputs() const;

	UNNEPerHeadSharedPolicy* GetPolicy() const { return Policy; }
	USharedPolicyStepper* GetStepper() const { return Stepper; }
	const TArray<TObjectPtr<USharedPolicyPawnAgent>>& GetAgents() const { return Agents; }

	/** Agent registered for Pawn, or null. */
	USharedPolicyPawnAgent* FindAgent(const APawn* Pawn) const;

	/** Head that the stepper binds to Pawn's agent, or NAME_None. */
	FName GetBoundHead(const APawn* Pawn) const;

	/** Model calls made by the last step. */
	int64 GetLastModelCalls() const { return LastModelCalls; }

	/** Agents that received an action in the last step. */
	int32 GetLastActionsApplied() const { return LastActionsApplied; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	bool ReadDesiredHead(const APawn& Pawn, FName& OutHead) const;
	bool IsEligible(const APawn* Pawn) const;
	FName ResolveHead(const APawn& Pawn);
	void SyncHeads();
	bool RefreshRoster();
	void RebuildBindings();
	FString DescribeHeadCounts(const TArray<FSharedNPCBinding>& Bindings) const;
	void LogStep() const;

	UPROPERTY(Transient)
	TObjectPtr<UNNEPerHeadSharedPolicy> Policy;

	UPROPERTY(Transient)
	TObjectPtr<USharedPolicyStepper> Stepper;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USharedPolicyPawnAgent>> Agents;

	TSet<FName> ReportedUnknownHeads;
	float DecisionElapsed = 0.f;
	int32 StepNumber = 0;
	int64 LastModelCalls = 0;
	int32 LastActionsApplied = 0;
	bool bPolicyReady = false;
	bool bRosterChecked = false;
	bool bBindingsReady = false;
	bool bLogNextStep = false;
};
