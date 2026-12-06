// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "SharedPolicyNPC/SharedPolicyPawnAgent.h"
#include "AIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "GameFramework/Pawn.h"
#include "Points/BoxPoint.h"
#include "SharedPolicyNPC/LogSharedPolicyNPC.h"
#include "Spaces/BoxSpace.h"

// Named, not anonymous: unity builds would collide on an anonymous helper.
namespace SharedPolicyPawnAgent
{
	/** Distance ahead of the pawn at which Act() places the controller's focal point. */
	constexpr float FocusDistance = 1000.f;

	FVector2f ScaledOffset(const FVector& From, const FVector& To)
	{
		const float Scale = USharedPolicyPawnAgent::TargetScale;
		return FVector2f(FVector2D(To - From).GetClampedToMaxSize(Scale) / Scale);
	}

	AAIController* GetAIController(const APawn* Pawn)
	{
		return Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	}
}

void USharedPolicyPawnAgent::Initialize(APawn* InPawn, float PatrolDistance)
{
	Pawn = InPawn;
	NPCName = GetNameSafe(InPawn);
	PatrolIndex = 1;
	if (InPawn)
	{
		const FVector Start = InPawn->GetActorLocation();
		PatrolPoints[0] = Start;
		PatrolPoints[1] = Start + InPawn->GetActorForwardVector().GetSafeNormal2D() * PatrolDistance;
	}
}

void USharedPolicyPawnAgent::UpdatePatrol(float AcceptanceRadius)
{
	const APawn* Controlled = Pawn.Get();
	if (Controlled
		&& FVector::DistSquared2D(Controlled->GetActorLocation(), PatrolPoints[PatrolIndex]) <= FMath::Square(AcceptanceRadius))
	{
		PatrolIndex = 1 - PatrolIndex;
	}
}

void USharedPolicyPawnAgent::SetChaseTarget(const AActor* Target)
{
	ChaseTarget = Target;
}

bool USharedPolicyPawnAgent::TakeMovementControl()
{
	AAIController* Controller = SharedPolicyPawnAgent::GetAIController(Pawn.Get());
	UBehaviorTreeComponent* Tree = Controller ? Controller->FindComponentByClass<UBehaviorTreeComponent>() : nullptr;
	if (!Tree || !Tree->IsRunning())
	{
		return false;
	}
	Tree->StopLogic(TEXT("Shared policy NPC manager owns movement"));
	Controller->StopMovement();
	StoppedBehaviorTree = Tree;
	return true;
}

void USharedPolicyPawnAgent::ReleaseMovementControl()
{
	MoveInput = FVector2D::ZeroVector;
	// Any other focal point was set after Act(), for example by the tree of a controller reused for a respawned pawn.
	AAIController* Focused = FocusedController.Get();
	if (Focused && Focused->GetFocalPointForPriority(EAIFocusPriority::Gameplay) == FocusedPoint)
	{
		Focused->ClearFocus(EAIFocusPriority::Gameplay);
	}
	FocusedController.Reset();

	// A controller without its pawn restarts its own tree when it possesses the next one.
	AAIController* Controller = SharedPolicyPawnAgent::GetAIController(Pawn.Get());
	UBehaviorTreeComponent* Tree = StoppedBehaviorTree.Get();
	if (Tree && Controller && Tree->GetOwner() == Controller)
	{
		Tree->RestartLogic();
	}
	StoppedBehaviorTree.Reset();
}

void USharedPolicyPawnAgent::BeginDecision()
{
	bReceivedAction = false;
	MoveInput = FVector2D::ZeroVector;
}

void USharedPolicyPawnAgent::ApplyMovementInput() const
{
	APawn* Controlled = Pawn.Get();
	if (Controlled && !MoveInput.IsZero())
	{
		Controlled->AddMovementInput(FVector(MoveInput, 0.f));
	}
}

void USharedPolicyPawnAgent::Define_Implementation(FInteractionDefinition& OutDefinition)
{
	TArray<float> ObservationLow, ObservationHigh, ActionLow, ActionHigh;
	ObservationLow.Init(-1.f, ObservationWidth);
	ObservationHigh.Init(1.f, ObservationWidth);
	ActionLow.Init(-1.f, ActionWidth);
	ActionHigh.Init(1.f, ActionWidth);
	OutDefinition = FInteractionDefinition(TInstancedStruct<FSpace>::Make<FBoxSpace>(ObservationLow, ObservationHigh),
		TInstancedStruct<FSpace>::Make<FBoxSpace>(ActionLow, ActionHigh));
}

void USharedPolicyPawnAgent::Observe_Implementation(FInstancedStruct& OutObservations)
{
	LastObservation.Init(0.f, ObservationWidth);
	if (const APawn* Controlled = Pawn.Get())
	{
		const FVector Location = Controlled->GetActorLocation();
		const FVector2f Patrol = SharedPolicyPawnAgent::ScaledOffset(Location, PatrolPoints[PatrolIndex]);
		LastObservation[0] = Patrol.X;
		LastObservation[1] = Patrol.Y;
		if (const AActor* Target = ChaseTarget.Get())
		{
			const FVector2f Chase = SharedPolicyPawnAgent::ScaledOffset(Location, Target->GetActorLocation());
			LastObservation[2] = Chase.X;
			LastObservation[3] = Chase.Y;
		}
	}
	OutObservations.InitializeAs<FBoxPoint>(LastObservation);
}

void USharedPolicyPawnAgent::Act_Implementation(const FInstancedStruct& InAction)
{
	const FBoxPoint* Action = InAction.GetPtr<FBoxPoint>();
	if (!Action || Action->Values.Num() != ActionWidth)
	{
		UE_LOG(LogScholaSharedPolicyNPC, Error, TEXT("NPC=%s | Rejected action: expected a FBoxPoint with %d values."),
			*NPCName, ActionWidth);
		return;
	}
	if (!FMath::IsFinite(Action->Values[0]) || !FMath::IsFinite(Action->Values[1]))
	{
		UE_LOG(LogScholaSharedPolicyNPC, Error, TEXT("NPC=%s | Rejected action: non-finite value."), *NPCName);
		return;
	}
	APawn* Controlled = Pawn.Get();
	if (!Controlled)
	{
		return;
	}

	MoveInput = FVector2D(FMath::Clamp(Action->Values[0], -1.f, 1.f), FMath::Clamp(Action->Values[1], -1.f, 1.f));
	bReceivedAction = true;
	AAIController* Controller = SharedPolicyPawnAgent::GetAIController(Controlled);
	if (Controller && !MoveInput.IsNearlyZero())
	{
		const FVector Direction(MoveInput.GetSafeNormal(), 0.f);
		FocusedPoint = Controlled->GetPawnViewLocation() + Direction * SharedPolicyPawnAgent::FocusDistance;
		Controller->SetFocalPoint(FocusedPoint, EAIFocusPriority::Gameplay);
		FocusedController = Controller;
	}
}
