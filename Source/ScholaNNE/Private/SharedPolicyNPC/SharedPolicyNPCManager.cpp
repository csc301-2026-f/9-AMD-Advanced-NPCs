// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "SharedPolicyNPC/SharedPolicyNPCManager.h"
#include "AIController.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NNEModelData.h"
#include "Policies/NNEPerHeadSharedPolicy.h"
#include "Policies/SharedPolicyTypes.h"
#include "SharedPolicyNPC/LogSharedPolicyNPC.h"
#include "SharedPolicyNPC/SharedPolicyNPCModels.h"
#include "SharedPolicyNPC/SharedPolicyPawnAgent.h"
#include "Steppers/SharedPolicyStepper.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY(LogScholaSharedPolicyNPC);

// Named, not anonymous: unity builds would collide on an anonymous helper.
namespace SharedPolicyNPCManager
{
	UNNEModelData* MakeModel(UObject* Owner, TConstArrayView<uint8> Bytes)
	{
		UNNEModelData* Model = NewObject<UNNEModelData>(Owner);
		Model->Init(TEXT("onnx"), Bytes);
		return Model;
	}

	void Start(UWorld* World)
	{
		if (!World || !World->IsGameWorld())
		{
			UE_LOG(LogScholaSharedPolicyNPC, Error,
				TEXT("Schola.SharedPolicyNPC.Start needs a game world. Run it from the console of a PIE session."));
			return;
		}
		if (TActorIterator<ASharedPolicyNPCManager>(World))
		{
			UE_LOG(LogScholaSharedPolicyNPC, Warning, TEXT("A Shared Policy NPC Manager is already running in %s."),
				*World->GetMapName());
			return;
		}
		World->SpawnActor<ASharedPolicyNPCManager>();
	}

	void Stop(UWorld* World)
	{
		if (!World || !World->IsGameWorld())
		{
			return;
		}
		for (TActorIterator<ASharedPolicyNPCManager> It(World); It; ++It)
		{
			It->Destroy();
		}
	}

	FAutoConsoleCommandWithWorld StartCommand(TEXT("Schola.SharedPolicyNPC.Start"),
		TEXT("Spawns a Shared Policy NPC Manager in this game world unless one is running."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&Start));

	FAutoConsoleCommandWithWorld StopCommand(TEXT("Schola.SharedPolicyNPC.Stop"),
		TEXT("Destroys the Shared Policy NPC Managers in this game world and restarts their NPCs' behavior trees."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&Stop));
}

ASharedPolicyNPCManager::ASharedPolicyNPCManager()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ASharedPolicyNPCManager::BeginPlay()
{
	Super::BeginPlay();
	if (!InitializePolicy())
	{
		SetActorTickEnabled(false);
	}
}

void ASharedPolicyNPCManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Only these reasons leave the NPCs playing after the manager is gone.
	if (EndPlayReason == EEndPlayReason::Destroyed || EndPlayReason == EEndPlayReason::RemovedFromWorld)
	{
		for (USharedPolicyPawnAgent* Agent : Agents)
		{
			Agent->ReleaseMovementControl();
		}
		UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("Stopped | Released %d NPCs."), Agents.Num());
	}
	Super::EndPlay(EndPlayReason);
}

void ASharedPolicyNPCManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	DecisionElapsed += DeltaSeconds;
	if (DecisionElapsed >= DecisionInterval)
	{
		DecisionElapsed = 0.f;
		RunDecision();
	}
	ApplyMovementInputs();
}

bool ASharedPolicyNPCManager::InitializePolicy()
{
	bPolicyReady = false;
	Stepper = NewObject<USharedPolicyStepper>(this);
	Policy = NewObject<UNNEPerHeadSharedPolicy>(this);
	if (PatrolHead.IsNone() || ChaseHead.IsNone() || PatrolHead == ChaseHead)
	{
		UE_LOG(LogScholaSharedPolicyNPC, Error, TEXT("Init | PatrolHead and ChaseHead must be two different names, not '%s' and '%s'."),
			*PatrolHead.ToString(), *ChaseHead.ToString());
		return false;
	}

	Policy->HeadModels.Add(PatrolHead, SharedPolicyNPCManager::MakeModel(Policy, MakeArrayView(SharedPolicyNPCModels::SelectPatrol)));
	Policy->HeadModels.Add(ChaseHead, SharedPolicyNPCManager::MakeModel(Policy, MakeArrayView(SharedPolicyNPCModels::SelectChase)));
	bPolicyReady = Policy->Init();
	if (bPolicyReady && Policy->GetObservationWidth() != USharedPolicyPawnAgent::ObservationWidth)
	{
		UE_LOG(LogScholaSharedPolicyNPC, Error, TEXT("Init | The models read %d observation values, but USharedPolicyPawnAgent writes %d."),
			Policy->GetObservationWidth(), USharedPolicyPawnAgent::ObservationWidth);
		bPolicyReady = false;
	}
	UE_LOG(LogScholaSharedPolicyNPC, Log,
		TEXT("Init | Heads: %s=SelectPatrol (action = patrol offset), %s=SelectChase (action = chase offset) | Runtime=%s | ObservationWidth=%d | PolicyInit=%s"),
		*PatrolHead.ToString(), *ChaseHead.ToString(), *Policy->RuntimeName, Policy->GetObservationWidth(),
		bPolicyReady ? TEXT("Success") : TEXT("Failed"));
	return bPolicyReady;
}

void ASharedPolicyNPCManager::RunDecision()
{
	if (!bPolicyReady)
	{
		return;
	}

	SyncHeads();
	if (RefreshRoster() || !bRosterChecked)
	{
		bRosterChecked = true;
		RebuildBindings();
	}
	if (!bBindingsReady)
	{
		return;
	}

	const AActor* ChaseTarget = UGameplayStatics::GetPlayerPawn(this, 0);
	for (USharedPolicyPawnAgent* Agent : Agents)
	{
		if (Agent->TakeMovementControl())
		{
			UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("NPC=%s | Controller=%s | BehaviorTree=Stopped | Movement=SharedPolicy"),
				*Agent->GetNPCName(), *GetNameSafe(Agent->GetPawn()->GetController()));
		}
		Agent->UpdatePatrol(PatrolAcceptanceRadius);
		Agent->SetChaseTarget(ChaseTarget);
		Agent->BeginDecision();
	}

	const int64 CallsBefore = Policy->GetModelCallCount();
	Stepper->Step();
	LastModelCalls = Policy->GetModelCallCount() - CallsBefore;
	LastActionsApplied = 0;
	for (const USharedPolicyPawnAgent* Agent : Agents)
	{
		LastActionsApplied += Agent->ReceivedAction();
	}
	++StepNumber;

	if (LastActionsApplied != Agents.Num())
	{
		UE_LOG(LogScholaSharedPolicyNPC, Warning, TEXT("Step=%d | Only %d of %d NPCs received an action; the others stand still."),
			StepNumber, LastActionsApplied, Agents.Num());
	}
	if (bLogNextStep || StepNumber == 1 || StepNumber % FMath::Max(1, MetricsLogInterval) == 0)
	{
		bLogNextStep = false;
		LogStep();
	}
}

void ASharedPolicyNPCManager::ApplyMovementInputs() const
{
	for (const USharedPolicyPawnAgent* Agent : Agents)
	{
		Agent->ApplyMovementInput();
	}
}

USharedPolicyPawnAgent* ASharedPolicyNPCManager::FindAgent(const APawn* Pawn) const
{
	for (USharedPolicyPawnAgent* Agent : Agents)
	{
		if (Pawn && Agent->GetPawn() == Pawn)
		{
			return Agent;
		}
	}
	return nullptr;
}

FName ASharedPolicyNPCManager::GetBoundHead(const APawn* Pawn) const
{
	FName Head = NAME_None;
	USharedPolicyPawnAgent* Agent = FindAgent(Pawn);
	if (Agent && Stepper)
	{
		SharedPolicyUtils::FindHeadForAgent(Stepper->NPCBindings, TScriptInterface<IAgent>(Agent), Head);
	}
	return Head;
}

bool ASharedPolicyNPCManager::ReadDesiredHead(const APawn& Pawn, FName& OutHead) const
{
	const FNameProperty* Property = FindFProperty<FNameProperty>(Pawn.GetClass(), DesiredHeadProperty);
	if (!Property)
	{
		return false;
	}
	OutHead = Property->GetPropertyValue_InContainer(&Pawn);
	return true;
}

bool ASharedPolicyNPCManager::IsEligible(const APawn* Pawn) const
{
	FName Head;
	return IsValid(Pawn) && !Pawn->IsPlayerControlled() && Cast<AAIController>(Pawn->GetController())
		&& ReadDesiredHead(*Pawn, Head);
}

FName ASharedPolicyNPCManager::ResolveHead(const APawn& Pawn)
{
	FName Desired = NAME_None;
	ReadDesiredHead(Pawn, Desired);
	if (Desired == PatrolHead || Desired == ChaseHead)
	{
		return Desired;
	}
	if (!ReportedUnknownHeads.Contains(Desired))
	{
		ReportedUnknownHeads.Add(Desired);
		UE_LOG(LogScholaSharedPolicyNPC, Warning, TEXT("NPC=%s | %s '%s' is not a registered head; using %s."),
			*Pawn.GetName(), *DesiredHeadProperty.ToString(), *Desired.ToString(), *PatrolHead.ToString());
	}
	return PatrolHead;
}

void ASharedPolicyNPCManager::SyncHeads()
{
	if (!bBindingsReady)
	{
		return;
	}
	for (USharedPolicyPawnAgent* Agent : Agents)
	{
		const APawn* Pawn = Agent->GetPawn();
		const TScriptInterface<IAgent> AgentInterface(Agent);
		FName Current;
		if (!IsEligible(Pawn) || !SharedPolicyUtils::FindHeadForAgent(Stepper->NPCBindings, AgentInterface, Current))
		{
			continue;
		}
		const FName Requested = ResolveHead(*Pawn);
		if (Requested == Current)
		{
			continue;
		}
		const bool bUpdated = Stepper->UpdateAgentHead(AgentInterface, Requested);
		UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("NPC=%s | Head %s -> %s | Update=%s"), *Agent->GetNPCName(),
			*Current.ToString(), *Requested.ToString(), bUpdated ? TEXT("Success") : TEXT("Failed"));
		bLogNextStep = true;
	}
}

bool ASharedPolicyNPCManager::RefreshRoster()
{
	TArray<FString> Removed;
	for (int32 Index = Agents.Num() - 1; Index >= 0; --Index)
	{
		if (!IsEligible(Agents[Index]->GetPawn()))
		{
			Agents[Index]->ReleaseMovementControl();
			Removed.Insert(Agents[Index]->GetNPCName(), 0);
			Agents.RemoveAt(Index);
		}
	}

	TSet<const APawn*> Registered;
	for (const USharedPolicyPawnAgent* Agent : Agents)
	{
		Registered.Add(Agent->GetPawn());
	}
	TArray<FString> Added;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		APawn* Pawn = *It;
		if (!Registered.Contains(Pawn) && IsEligible(Pawn))
		{
			USharedPolicyPawnAgent* Agent = NewObject<USharedPolicyPawnAgent>(this);
			Agent->Initialize(Pawn, PatrolDistance);
			Agents.Add(Agent);
			Added.Add(Agent->GetNPCName());
		}
	}

	if (Added.IsEmpty() && Removed.IsEmpty())
	{
		return false;
	}
	UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("Roster | Agents=%d | Added=[%s] | Removed=[%s]"), Agents.Num(),
		*FString::Join(Added, TEXT(", ")), *FString::Join(Removed, TEXT(", ")));
	return true;
}

void ASharedPolicyNPCManager::RebuildBindings()
{
	bBindingsReady = false;
	bLogNextStep = true;
	if (Agents.IsEmpty())
	{
		UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("Stepper | No eligible AI NPCs yet; waiting."));
		return;
	}

	TArray<FSharedNPCBinding> Bindings;
	for (USharedPolicyPawnAgent* Agent : Agents)
	{
		Bindings.Emplace(TScriptInterface<IAgent>(Agent), ResolveHead(*Agent->GetPawn()));
	}
	bBindingsReady = Stepper->Init(Bindings, TScriptInterface<ISharedPolicy>(Policy.Get()));
	if (!bBindingsReady)
	{
		for (USharedPolicyPawnAgent* Agent : Agents)
		{
			Agent->BeginDecision();
		}
	}
	UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("Stepper Init | Agents=%d | %s | Result=%s"), Bindings.Num(),
		*DescribeHeadCounts(Bindings), bBindingsReady ? TEXT("Success") : TEXT("Failed"));
}

FString ASharedPolicyNPCManager::DescribeHeadCounts(const TArray<FSharedNPCBinding>& Bindings) const
{
	int32 PatrolCount = 0;
	int32 ChaseCount = 0;
	for (const FSharedNPCBinding& Binding : Bindings)
	{
		PatrolCount += Binding.Head == PatrolHead;
		ChaseCount += Binding.Head == ChaseHead;
	}
	return FString::Printf(TEXT("%s=%d | %s=%d"), *PatrolHead.ToString(), PatrolCount, *ChaseHead.ToString(), ChaseCount);
}

void ASharedPolicyNPCManager::LogStep() const
{
	UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("Step=%d | Agents=%d | %s | ModelCalls=%lld | ActionsApplied=%d"), StepNumber,
		Agents.Num(), *DescribeHeadCounts(Stepper->NPCBindings), LastModelCalls, LastActionsApplied);
	for (const FSharedNPCBinding& Binding : Stepper->NPCBindings)
	{
		const USharedPolicyPawnAgent* Agent = Cast<USharedPolicyPawnAgent>(Binding.Agent.GetObject());
		if (!Agent)
		{
			continue;
		}
		const FString Observation = FString::JoinBy(Agent->GetLastObservation(), TEXT(", "),
			[](float Value) { return FString::Printf(TEXT("%.2f"), Value); });
		const FVector2D Move = Agent->GetMoveInput();
		UE_LOG(LogScholaSharedPolicyNPC, Log, TEXT("  NPC=%s | Head=%s | Obs=[%s] | Action=[%.2f, %.2f]"), *Agent->GetNPCName(),
			*Binding.Head.ToString(), *Observation, Move.X, Move.Y);
	}
}
