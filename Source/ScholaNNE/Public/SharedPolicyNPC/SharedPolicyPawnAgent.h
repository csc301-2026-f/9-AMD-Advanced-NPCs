// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Agent/AgentInterface.h"
#include "SharedPolicyPawnAgent.generated.h"

class AActor;
class AAIController;
class APawn;
class UBehaviorTreeComponent;

/**
 * @brief IAgent adapter that steers one AI-controlled pawn with shared-policy actions.
 *
 * Observation: FBoxPoint [PatrolX, PatrolY, ChaseX, ChaseY]. Each pair is the world XY offset from the pawn to
 * its current patrol point or to its chase target, clamped to TargetScale and divided by it, so each pair has
 * length at most 1 and shrinks only within TargetScale of the target. A missing chase target gives a zero pair;
 * a destroyed pawn gives all zeros.
 *
 * Action: FBoxPoint [MoveX, MoveY], a world-space movement input. Act() rejects other types, other widths, and
 * non-finite values, clamps each value to [-1, 1], and points the AI controller's focus along the movement.
 * ApplyMovementInput() then feeds the input to the pawn's movement component every frame until the next action.
 *
 * The pawn is held weakly and never kept alive. ASharedPolicyNPCManager owns the adapter and calls its
 * non-IAgent functions between Step() calls.
 */
UCLASS()
class SCHOLANNE_API USharedPolicyPawnAgent : public UObject, public IAgent
{
	GENERATED_BODY()

public:
	static constexpr int32 ObservationWidth = 4;
	static constexpr int32 ActionWidth = 2;

	/** Distance, in centimeters, at which a target offset reaches length 1. */
	static constexpr float TargetScale = 100.f;

	/**
	 * @brief Binds this adapter to InPawn and places its two patrol points.
	 *
	 * The patrol points are the pawn's current location and the point PatrolDistance ahead of it along its
	 * current facing. The pawn heads for the second point first.
	 */
	void Initialize(APawn* InPawn, float PatrolDistance);

	/** Controlled pawn, or null once it is destroyed. */
	APawn* GetPawn() const { return Pawn.Get(); }

	/** Name of the pawn, kept after it is destroyed. */
	const FString& GetNPCName() const { return NPCName; }

	/** Patrol point the pawn is heading for. */
	FVector GetPatrolTarget() const { return PatrolPoints[PatrolIndex]; }

	/** Switches to the other patrol point once the pawn is within AcceptanceRadius of the current one. */
	void UpdatePatrol(float AcceptanceRadius);

	/** Actor whose offset fills the chase pair. Null gives a zero chase pair. */
	void SetChaseTarget(const AActor* Target);

	/**
	 * @brief Stops the AI controller's running behavior tree and path following, so that only this adapter moves the pawn.
	 * @return True if this call stopped a running behavior tree.
	 */
	bool TakeMovementControl();

	/**
	 * @brief Drops the movement input and gives the pawn back to its AI controller. Safe to call more than once.
	 *
	 * Clears the focus that Act() last set, on the controller it was set on, unless that controller has been given
	 * another focus since. This also works after the pawn is destroyed or unpossessed, since a controller can outlive
	 * its pawn. Restarts the behavior tree stopped by TakeMovementControl() only if the controller that owns it still
	 * possesses the pawn.
	 */
	void ReleaseMovementControl();

	/** Drops the previous action, so that the pawn stays idle until Act() accepts a new one. Called before each Step(). */
	void BeginDecision();

	/** True if Act() accepted an action for a live pawn since the last BeginDecision(). */
	bool ReceivedAction() const { return bReceivedAction; }

	/** Movement input from the last accepted action. */
	FVector2D GetMoveInput() const { return MoveInput; }

	/** Values written by the last Observe(). */
	const TArray<float>& GetLastObservation() const { return LastObservation; }

	/** Feeds the current movement input to the pawn. Call every frame. */
	void ApplyMovementInput() const;

	//~ Begin IAgent
	virtual void Define_Implementation(FInteractionDefinition& OutDefinition) override;
	virtual void Observe_Implementation(FInstancedStruct& OutObservations) override;
	virtual void Act_Implementation(const FInstancedStruct& InAction) override;
	//~ End IAgent

private:
	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<const AActor> ChaseTarget;
	TWeakObjectPtr<UBehaviorTreeComponent> StoppedBehaviorTree;
	TWeakObjectPtr<AAIController> FocusedController;
	FVector FocusedPoint = FVector::ZeroVector;
	FString NPCName;
	FVector PatrolPoints[2] = {FVector::ZeroVector, FVector::ZeroVector};
	int32 PatrolIndex = 1;
	FVector2D MoveInput = FVector2D::ZeroVector;
	TArray<float> LastObservation;
	bool bReceivedAction = false;
};
