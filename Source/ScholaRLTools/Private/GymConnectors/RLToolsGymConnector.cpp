// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "GymConnectors/RLToolsGymConnector.h"
#include "GymConnectors/RLToolsSpaceTranslator.h"
#include "Policies/RLToolsNPCPolicy.h"
#include "ScholaRLTools.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "Misc/ScopeExit.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Logging/StructuredLog.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogRLToolsGymConnector, Log, All);

namespace
{
    bool ParseAlgorithm(const FString& Profile, ERLToolsAlgorithm& Out)
    {
        FString Prefix;
        if (!Profile.Split(TEXT("/"), &Prefix, nullptr)) return false;
        Prefix = Prefix.ToLower();
        if (Prefix == TEXT("sac")) { Out = ERLToolsAlgorithm::SAC; return true; }
        if (Prefix == TEXT("td3")) { Out = ERLToolsAlgorithm::TD3; return true; }
        if (Prefix == TEXT("ppo")) { Out = ERLToolsAlgorithm::PPO; return true; }
        return false;
    }

    void WriteLine(FArchive& Ar, const FString& Line)
    {
        const FTCHARToUTF8 Utf8(*(Line + TEXT("\n")));
        Ar.Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
        Ar.Flush();
    }
}

URLToolsGymConnector::URLToolsGymConnector() {}
URLToolsGymConnector::~URLToolsGymConnector() {}

void URLToolsGymConnector::ApplyCommandLine()
{
    const TCHAR* Cmd = FCommandLine::Get();
    FString Profiles;
    if (FParse::Value(Cmd, TEXT("RLToolsProfile="), Profiles, false))
    {
        TArray<FString> Entries;
        Profiles.ParseIntoArray(Entries, TEXT(","));
        for (const FString& Entry : Entries)
        {
            FString Agent, Profile;
            if (Entry.Split(TEXT("="), &Agent, &Profile)) ProfileByAgent.Add(Agent, Profile);
            else DefaultProfile = Entry;
        }
    }
    FParse::Value(Cmd, TEXT("RLToolsSeed="), Settings.Seed);
    FParse::Value(Cmd, TEXT("RLToolsGradientSteps="), Settings.GradientSteps);
    FParse::Value(Cmd, TEXT("RLToolsTrainFrequency="), Settings.TrainFrequency);
    FParse::Value(Cmd, TEXT("RLToolsPPOEpochs="), Settings.PPOEpochs);
    FParse::Value(Cmd, TEXT("RLToolsLearningStarts="), Settings.LearningStarts);
    FParse::Value(Cmd, TEXT("RLToolsLearningRate="), Settings.LearningRate);
    if (FParse::Param(Cmd, TEXT("RLToolsRandom"))) bRandomActions = true;
    if (FParse::Param(Cmd, TEXT("RLToolsAsync"))) bSynchronousLearning = false;
    FParse::Value(Cmd, TEXT("BenchmarkCsv="), CsvPath);
    FParse::Value(Cmd, TEXT("BenchmarkMaxSteps="), MaxEnvSteps);
    FParse::Value(Cmd, TEXT("RLToolsSaveCheckpoint="), SaveCheckpointPath);
    FParse::Value(Cmd, TEXT("RLToolsLoadCheckpoint="), LoadCheckpointPath);
    FParse::Value(Cmd, TEXT("BenchmarkLogEvery="), LogEvery);
    LogEvery = FMath::Max<int64>(1, LogEvery);
}

FString URLToolsGymConnector::ProfileFor(const FString& AgentId) const
{
    if (const FString* Found = ProfileByAgent.Find(AgentId)) return *Found;
    // Tag reports role-prefixed ids such as "Tagger_0"; allow a profile per prefix.
    for (const TPair<FString, FString>& Pair : ProfileByAgent)
    {
        if (AgentId.StartsWith(Pair.Key)) return Pair.Value;
    }
    return DefaultProfile;
}

namespace
{
    int32 GConnectorInstances = 0;      // connectors initialized in this process (game thread only)
    bool GSharedCheckpointLoaded = false; // instance 0 finished loading the shared learner
    TWeakObjectPtr<UWorld> GConnectorWorld; // counters restart for each world (each editor Play session)
}

void URLToolsGymConnector::Init(const FTrainingDefinition& Definitions)
{
    ApplyCommandLine();
    if (GConnectorWorld.Get() != GetWorld())
    {
        GConnectorWorld = GetWorld();
        GConnectorInstances = 0;
        GSharedCheckpointLoaded = false;
    }
    InstanceIndex = GConnectorInstances++;
    Random.Initialize(Settings.Seed);
    Slots.Reset();
    Policies.Reset();
    LastError.Reset();

    for (int32 EnvId = 0; EnvId < Definitions.EnvironmentDefinitions.Num(); ++EnvId)
    {
        TArray<FString> AgentIds;
        Definitions.EnvironmentDefinitions[EnvId].AgentDefinitions.GetKeys(AgentIds);
        AgentIds.Sort();
        for (const FString& AgentId : AgentIds)
        {
            const FInteractionDefinition& Definition = Definitions.EnvironmentDefinitions[EnvId].AgentDefinitions[AgentId];
            FAgentSlot& Slot = Slots.AddDefaulted_GetRef();
            Slot.EnvId = EnvId;
            Slot.AgentId = AgentId;
            Slot.Profile = ProfileFor(AgentId);
            Slot.Translator = MakeShared<FRLToolsSpaceTranslator>();

            FString Error;
            if (!Slot.Translator->Init(Definition, Error))
            {
                Fail(FString::Printf(TEXT("Env %d agent %s: %s"), EnvId, *AgentId, *Error));
                return;
            }
            // Logged once per agent: this is the observation/action count the profile must declare.
            UE_LOGFMT(LogRLToolsGymConnector, Log, "Env {0} agent {1}: {2} observations, {3} actions (flattened); profile '{4}'.",
                EnvId, AgentId, Slot.Translator->GetFlatObservationCount(), Slot.Translator->GetFlatActionCount(), Slot.Profile);

            if (bRandomActions) continue;

            if (Slot.Profile.IsEmpty())
            {
                // No profile set (e.g. the Connector was just re-picked in Details): use the compiled
                // profile whose sizes match this agent, preferring PPO, then SAC, then TD3.
                for (const ERLToolsAlgorithm Candidate : { ERLToolsAlgorithm::PPO, ERLToolsAlgorithm::SAC, ERLToolsAlgorithm::TD3 })
                {
                    for (const FRLToolsConfiguration& Config : URLToolsNPCPolicy::GetAvailableConfigurations(Candidate))
                    {
                        if (Config.Observations == Slot.Translator->GetFlatObservationCount() && Config.Actions == Slot.Translator->GetFlatActionCount())
                        {
                            Slot.Profile = Config.Id;
                            break;
                        }
                    }
                    if (!Slot.Profile.IsEmpty()) break;
                }
                if (!Slot.Profile.IsEmpty())
                    UE_LOGFMT(LogRLToolsGymConnector, Log, "Agent {0}: no profile set; using '{1}', which matches its {2} observations and {3} actions.",
                        AgentId, Slot.Profile, Slot.Translator->GetFlatObservationCount(), Slot.Translator->GetFlatActionCount());
            }

            ERLToolsAlgorithm Algorithm;
            if (!ParseAlgorithm(Slot.Profile, Algorithm))
            {
                Fail(FString::Printf(TEXT("Agent %s has no usable profile ('%s'); set Default Profile on the connector (e.g. ppo/project/basic-ppo) or pass -RLToolsProfile=<algo>/project/<name>."), *AgentId, *Slot.Profile));
                return;
            }
            URLToolsNPCPolicy* Policy = NewObject<URLToolsNPCPolicy>(GetOuter());
            Policy->Algorithm = Algorithm;
            Policy->Configuration = Slot.Profile;
            Policy->Settings = Settings;
            // Every environment's copy of a role trains one learner (vectorized maps pool experience).
            Policy->SharedGroup = FName(*Slot.Profile);
            if (!Policy->Init(Slot.Translator->GetFlatDefinition()))
            {
                Fail(FString::Printf(TEXT("Agent %s policy init failed: %s"), *AgentId, *Policy->GetLastError()));
                return;
            }
            Slot.Policy = Policy;
            Policies.Add(Policy);
        }
    }

    if (!CsvPath.IsEmpty())
    {
        if (InstanceIndex > 0)
            CsvPath = FPaths::Combine(FPaths::GetPath(CsvPath), FString::Printf(TEXT("%s_%d.csv"), *FPaths::GetBaseFilename(CsvPath), InstanceIndex));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(CsvPath), true);
        Csv.Reset(IFileManager::Get().CreateFileWriter(*CsvPath));
        if (Csv) WriteLine(*Csv, TEXT("env_steps,wall_seconds,gradient_updates,episode,env,agent,episode_reward,episode_length,terminated,truncated,waiting_frames"));
        else Fail(TEXT("Could not open benchmark CSV ") + CsvPath);
    }
}

bool URLToolsGymConnector::CheckForStart()
{
    if (!LastError.IsEmpty() || Slots.Num() == 0) return false;
    for (const FAgentSlot& Slot : Slots)
    {
        if (!bRandomActions && (!Slot.Policy || Slot.Policy->GetSessionState() != EAdaptiveSessionState::Ready))
        {
            if (Slot.Policy && Slot.Policy->GetSessionState() == EAdaptiveSessionState::Failed)
                Fail(TEXT("Learner failed to start: ") + Slot.Policy->GetLastError());
            return false;
        }
    }
    if (!bRandomActions && !LoadCheckpointPath.IsEmpty() && InstanceIndex > 0 && !GSharedCheckpointLoaded)
        return false; // the learner is shared; wait for instance 0 to load it
    if (!bRandomActions && !LoadCheckpointPath.IsEmpty() && InstanceIndex == 0 && !bCheckpointLoaded)
    {
        bool bOk = false;
        if (!PollCheckpoint(false, bOk)) return false;
        if (!bOk) { Fail(TEXT("Could not load checkpoint ") + LoadCheckpointPath); return false; }
        bCheckpointLoaded = true;
        GSharedCheckpointLoaded = true;
        UE_LOGFMT(LogRLToolsGymConnector, Log, "Loaded checkpoint {0}.", LoadCheckpointPath);
        return false; // loading starts a new learner session; start once the policies report Ready again
    }
    StartSeconds = FPlatformTime::Seconds();
    bResetRequested = true;
    SetStatus(EConnectorStatus::Running);
    UE_LOGFMT(LogRLToolsGymConnector, Log, "All {0} agents ready ({1}); starting.", Slots.Num(), bRandomActions ? TEXT("random baseline") : TEXT("RLtools"));
    return true;
}

FTrainingStateUpdate* URLToolsGymConnector::ResolveEnvironmentStateUpdate()
{
    Update = FTrainingStateUpdate();
    if (!LastError.IsEmpty())
    {
        Update.Status = EConnectorStatusUpdate::ERRORED;
        return &Update;
    }
    if (MaxEnvSteps > 0 && EnvSteps >= MaxEnvSteps)
    {
        if (!bRandomActions && !SaveCheckpointPath.IsEmpty() && InstanceIndex == 0)
        {
            bool bOk = false;
            if (!PollCheckpoint(true, bOk)) return nullptr; // keep ticking until the save finishes
            if (bOk) UE_LOGFMT(LogRLToolsGymConnector, Log, "Saved checkpoint {0}.", SaveCheckpointPath);
            else UE_LOGFMT(LogRLToolsGymConnector, Error, "Could not save checkpoint {0}.", SaveCheckpointPath);
            SaveCheckpointPath.Empty();
        }
        UE_LOGFMT(LogRLToolsGymConnector, Log, "Reached {0} env steps; closing.", EnvSteps);
        Update.Status = EConnectorStatusUpdate::CLOSED;
        UKismetSystemLibrary::QuitGame(GetWorld(), nullptr, EQuitPreference::Quit, false);
        return &Update;
    }
    UpdateDemoPacing();
    if (bResetRequested)
    {
        bResetRequested = false;
        Update.UpdateType = ETrainingUpdateType::RESET;
        return &Update;
    }

    // Matched work: training finishes what the last steps owe before the game advances (as in SB3).
    // The learner trains on its own worker thread and reschedules itself while work remains, so the game thread
    // can block here like SB3's env does during gradient steps. Bounded so a stuck learner cannot hang the game.
    if (bSynchronousLearning && !bRandomActions && !LearnersCaughtUp())
    {
        const double WaitStart = FPlatformTime::Seconds();
        ON_SCOPE_EXIT { LearnerWaitSeconds += FPlatformTime::Seconds() - WaitStart; };
        const double Deadline = WaitStart + 2.0;
        while (!LearnersCaughtUp())
        {
            if (FPlatformTime::Seconds() > Deadline)
            {
                for (const URLToolsNPCPolicy* Policy : Policies)
                {
                    FRLToolsLearningStats Stats;
                    if (Policy && Policy->GetLearningStats(Stats))
                        UE_LOGFMT(LogRLToolsGymConnector, Warning, "Learner still busy after 2s at step {0}: queued {1}, pending updates {2}, stored {3}, updates {4}, accepted {5}, training {6}, running {7}, learning {8}",
                            EnvSteps, Stats.Queued, Stats.PendingUpdates, Stats.Stored, Stats.Updates, Stats.Accepted, Stats.bTraining, Stats.bRunning, Stats.bLearningEnabled);
                }
                ++WaitingFrames;
                return nullptr;
            }
            FPlatformProcess::SleepNoStats(0.0001f); // do not hammer the learner's admission mutex
        }
    }

    // Lockstep: every running agent needs its action before any environment advances.
    for (FAgentSlot& Slot : Slots)
    {
        if (Slot.bRunning && !Slot.bHasApplied && !PollDecision(Slot))
        {
            ++WaitingFrames;
            return nullptr;
        }
    }

    Update.UpdateType = ETrainingUpdateType::STEP;
    Update.StepData.EnvSteps.SetNum(Environments.Num());
    for (FAgentSlot& Slot : Slots)
    {
        if (Slot.bRunning) Update.StepData.EnvSteps[Slot.EnvId].Actions.Add(Slot.AgentId, Slot.SourceAction);
    }
    ++EnvSteps;
    if (EnvSteps % LogEvery == 0) LogProgress();
    return &Update;
}

bool URLToolsGymConnector::BeginDecision(FAgentSlot& Slot, const TInstancedStruct<FPoint>& SourceObservation)
{
    FString Error;
    TInstancedStruct<FPoint> Flat;
    if (!Slot.Translator->FlattenObservation(SourceObservation, Flat, Error))
    {
        Fail(FString::Printf(TEXT("Agent %s: %s"), *Slot.AgentId, *Error));
        return false;
    }
    Slot.bRunning = true;
    Slot.bHasApplied = false;
    UE_LOGFMT(LogRLToolsGymConnector, Verbose, "Step {0} agent {1} obs {2}", EnvSteps, Slot.AgentId, Flat.Get<FPoint>().ToString());
    Slot.PendingObservation = MoveTemp(Flat);
    if (bRandomActions)
    {
        Slot.Translator->SampleRandomAction(Random, Slot.SourceAction);
        UE_LOGFMT(LogRLToolsGymConnector, Verbose, "  random action {0}", Slot.SourceAction.Get<FPoint>().ToString());
        Slot.AppliedObservation = Slot.PendingObservation;
        Slot.bHasApplied = true;
        return true;
    }
    int64 Ticket = INDEX_NONE;
    if (!Slot.Policy->RequestDecision(Slot.PendingObservation, Ticket, 5.0f))
    {
        Fail(FString::Printf(TEXT("Agent %s RequestDecision failed: %s"), *Slot.AgentId, *Slot.Policy->GetLastError()));
        return false;
    }
    Slot.PendingTicket = Ticket;
    PollDecision(Slot); // RLtools decides synchronously once Ready
    return true;
}

bool URLToolsGymConnector::PollDecision(FAgentSlot& Slot)
{
    if (Slot.bHasApplied) return true;
    if (Slot.PendingTicket == INDEX_NONE)
    {
        // A previous request was abandoned; ask again with the same observation.
        int64 Ticket = INDEX_NONE;
        if (!Slot.Policy->RequestDecision(Slot.PendingObservation, Ticket, 5.0f)) return false;
        Slot.PendingTicket = Ticket;
    }
    FAdaptiveDecision Decision;
    switch (Slot.Policy->TryGetDecision(Slot.PendingTicket, Decision))
    {
    case EAdaptiveRequestStatus::Pending:
        return false;
    case EAdaptiveRequestStatus::Ready:
    {
        FString Error;
        if (!Slot.Translator->UnflattenAction(Decision.Action, Slot.SourceAction, Error))
        {
            Fail(FString::Printf(TEXT("Agent %s: %s"), *Slot.AgentId, *Error));
            return false;
        }
        Slot.Applied = MoveTemp(Decision);
        Slot.AppliedObservation = MoveTemp(Slot.PendingObservation);
        Slot.PendingTicket = INDEX_NONE;
        Slot.bHasApplied = true;
        return true;
    }
    default:
        Slot.PendingTicket = INDEX_NONE;
        return false;
    }
}

void URLToolsGymConnector::CloseInterval(FAgentSlot& Slot, const FAgentState& State)
{
    Slot.EpisodeReturn += State.Reward;
    WindowReward += State.Reward;
    UE_LOGFMT(LogRLToolsGymConnector, Verbose, "  agent {0} reward {1} terminated {2} truncated {3}", Slot.AgentId, State.Reward, State.bTerminated, State.bTruncated);
    ++WindowTransitions;
    ++Slot.EpisodeLength;
    const bool bDone = State.bTerminated || State.bTruncated;

    if (!bRandomActions)
    {
        FString Error;
        TInstancedStruct<FPoint> NextFlat;
        if (!Slot.Translator->FlattenObservation(State.Observations, NextFlat, Error))
        {
            Fail(FString::Printf(TEXT("Agent %s: %s"), *Slot.AgentId, *Error));
            return;
        }
        FAdaptiveExperience Experience;
        Experience.SessionId = Slot.Applied.SessionId;
        Experience.AgentId = Slot.Applied.AgentId;
        Experience.EpisodeId = Slot.Applied.EpisodeId;
        Experience.DecisionId = Slot.Applied.DecisionId;
        Experience.PolicyVersion = Slot.Applied.PolicyVersion;
        Experience.Observation = Slot.AppliedObservation;
        Experience.ExecutedAction = Slot.Applied.Action;
        Experience.Reward = State.Reward;
        Experience.NextObservation = MoveTemp(NextFlat);
        Experience.bTerminated = State.bTerminated;
        Experience.bTruncated = State.bTruncated;
        // Submit before ResetEpisode: the policy rejects experience from an episode that is no longer current.
        Slot.Policy->SubmitExperience(Experience);
        if (bDone) Slot.Policy->ResetEpisode();
    }

    Slot.bHasApplied = false;
    if (bDone)
    {
        RecordEpisode(Slot, State.bTerminated, State.bTruncated);
        Slot.bRunning = false;
        Slot.EpisodeReturn = 0.0;
        Slot.EpisodeLength = 0;
    }
}

void URLToolsGymConnector::RecordEpisode(const FAgentSlot& Slot, bool bTerminated, bool bTruncated)
{
    if (bDemoPacing)
    {
        RecentWins.Add(bTerminated && Slot.EpisodeReturn >= DemoSolvedReturn);
        RecentLengths.Add(Slot.EpisodeLength);
        if (RecentWins.Num() > 20) { RecentWins.RemoveAt(0); RecentLengths.RemoveAt(0); }
    }
    ++Episodes;
    if (!Csv) return;
    int64 Updates = 0;
    if (Slot.Policy)
    {
        FRLToolsLearningStats Stats;
        if (Slot.Policy->GetLearningStats(Stats)) Updates = Stats.Updates;
    }
    WriteLine(*Csv, FString::Printf(TEXT("%lld,%.3f,%lld,%lld,%d,%s,%.6f,%d,%d,%d,%lld"),
        EnvSteps, FPlatformTime::Seconds() - StartSeconds, Updates, Episodes, Slot.EnvId, *Slot.AgentId,
        Slot.EpisodeReturn, Slot.EpisodeLength, bTerminated ? 1 : 0, bTruncated ? 1 : 0, WaitingFrames));
}

URLToolsGymConnector::FAgentSlot* URLToolsGymConnector::FindSlot(int32 EnvId, const FString& AgentId)
{
    return Slots.FindByPredicate([&](const FAgentSlot& Slot) { return Slot.EnvId == EnvId && Slot.AgentId == AgentId; });
}

void URLToolsGymConnector::SubmitInitialState(const FInitialState& Initial)
{
    for (const TPair<int, FInitialEnvironmentState>& Env : Initial.EnvironmentStates)
    {
        for (const TPair<FString, FInitialAgentState>& Agent : Env.Value.AgentStates)
        {
            FAgentSlot* Slot = FindSlot(Env.Key, Agent.Key);
            if (!Slot)
            {
                Fail(FString::Printf(TEXT("Env %d reset reported unknown agent %s."), Env.Key, *Agent.Key));
                return;
            }
            // A reset abandons any open interval: it has no outcome to learn from.
            if (Slot->PendingTicket != INDEX_NONE && Slot->Policy) Slot->Policy->CancelDecision(Slot->PendingTicket);
            Slot->PendingTicket = INDEX_NONE;
            Slot->EpisodeReturn = 0.0;
            Slot->EpisodeLength = 0;
            if (!BeginDecision(*Slot, Agent.Value.Observations)) return;
        }
    }
}

void URLToolsGymConnector::SubmitState(const FTrainingState& State)
{
    SubmitStateWithInitialState(State, FInitialState());
}

void URLToolsGymConnector::SubmitStateWithInitialState(const FTrainingState& State, const FInitialState& Initial)
{
    for (FAgentSlot& Slot : Slots)
    {
        if (!Slot.bRunning || !State.EnvironmentStates.IsValidIndex(Slot.EnvId)) continue;
        const FAgentState* AgentState = State.EnvironmentStates[Slot.EnvId].AgentStates.Find(Slot.AgentId);
        if (!AgentState) continue;
        CloseInterval(Slot, *AgentState);
        if (!LastError.IsEmpty()) return;
        // Still playing: decide on the new observation. Finished agents wait for their environment's reset.
        if (Slot.bRunning && !BeginDecision(Slot, AgentState->Observations)) return;
    }
    // Environments that finished were reset in the same step; their agents start fresh episodes.
    SubmitInitialState(Initial);
}

bool URLToolsGymConnector::PollCheckpoint(bool bSave, bool& bOk)
{
    // One learner per profile; the demo games use a single profile, so the first policy holds the whole learner.
    URLToolsNPCPolicy* Policy = Policies.Num() > 0 ? Policies[0].Get() : nullptr;
    if (!Policy) { bOk = false; return true; }
    if (!CheckpointOperation.IsValid())
    {
        const FAdaptiveOperationResult Started = bSave
            ? Policy->SaveCheckpoint(SaveCheckpointPath, ERLToolsCheckpointMode::TrainingState)
            : Policy->LoadCheckpoint(LoadCheckpointPath);
        if (Started.Status != EAdaptiveOperationStatus::Pending && Started.Status != EAdaptiveOperationStatus::Succeeded)
        {
            UE_LOGFMT(LogRLToolsGymConnector, Error, "Checkpoint {0} refused: {1}", bSave ? TEXT("save") : TEXT("load"), Started.Diagnostic);
            bOk = false;
            return true;
        }
        CheckpointOperation = Started.OperationId;
    }
    const FAdaptiveOperationResult Result = Policy->GetOperationResult(CheckpointOperation);
    if (Result.Status == EAdaptiveOperationStatus::Pending) return false;
    if (Result.Status != EAdaptiveOperationStatus::Succeeded)
        UE_LOGFMT(LogRLToolsGymConnector, Error, "Checkpoint {0} failed: {1}", bSave ? TEXT("save") : TEXT("load"), Result.Diagnostic);
    bOk = Result.Status == EAdaptiveOperationStatus::Succeeded;
    CheckpointOperation.Invalidate();
    return true;
}

void URLToolsGymConnector::UpdateDemoPacing()
{
    if (!bDemoPacing || InstanceIndex != 0) return;
    if (!bDemoLearned && RecentWins.Num() >= 20)
    {
        int32 Wins = 0, Steps = 0;
        for (const bool bWin : RecentWins) Wins += bWin ? 1 : 0;
        for (const int32 Length : RecentLengths) Steps += Length;
        if (Wins >= 20 && Steps <= DemoMaxMeanLength * RecentLengths.Num())
        {
            bDemoLearned = true;
            UE_LOGFMT(LogRLToolsGymConnector, Log, "Learned: {0} of the last 20 episodes reached the goal (mean length within target) after {1} steps ({2} s); slowing down to show it.",
                Wins, EnvSteps, FPlatformTime::Seconds() - StartSeconds);
        }
    }
    const bool bSlow = bDemoLearned || FPlatformTime::Seconds() - StartSeconds < DemoIntroSeconds;
    const float Target = bSlow ? FMath::Max(1.0f, DemoSlowFps) : 0.0f;
    if (Target != AppliedMaxFps)
    {
        AppliedMaxFps = Target;
        if (IConsoleVariable* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
            MaxFps->Set(Target, ECVF_SetByCode);
    }
}

bool URLToolsGymConnector::LearnersCaughtUp() const
{
    for (const URLToolsNPCPolicy* Policy : Policies)
    {
        FRLToolsLearningStats Stats;
        if (Policy && Policy->GetLearningStats(Stats) && (Stats.Queued > 0 || Stats.PendingUpdates > 0)) return false;
    }
    return true;
}

void URLToolsGymConnector::LogProgress()
{
    int64 Updates = 0;
    for (const FAgentSlot& Slot : Slots)
    {
        FRLToolsLearningStats Stats;
        if (Slot.Policy && Slot.Policy->GetLearningStats(Stats)) Updates = FMath::Max(Updates, Stats.Updates);
    }
    const double Seconds = FPlatformTime::Seconds() - StartSeconds;
    int64 Dropped = 0, Stale = 0;
    double BurstMs = 0.0;
    for (const URLToolsNPCPolicy* Policy : Policies)
    {
        FRLToolsLearningStats Stats;
        if (Policy && Policy->GetLearningStats(Stats)) { Dropped = FMath::Max(Dropped, Stats.Dropped); Stale = FMath::Max(Stale, Stats.Stale); BurstMs = Stats.LastBurstMilliseconds; }
    }
    UE_LOGFMT(LogRLToolsGymConnector, Log, "Timing: {0}s waiting on learner of {1}s total; last burst {2} ms", LearnerWaitSeconds, FPlatformTime::Seconds() - StartSeconds, BurstMs);
    const int64 StepsPerSecond = Seconds > 0 ? FMath::RoundToInt64(EnvSteps / Seconds) : 0;
    const double MeanReward = WindowTransitions > 0 ? WindowReward / WindowTransitions : 0.0;
    UE_LOG(LogRLToolsGymConnector, Log, TEXT("Progress: %lld steps, %lld episodes, %lld updates (%lld dropped, %lld stale), %lld steps/s, mean reward/transition %.4f"),
        EnvSteps, Episodes, Updates, Dropped, Stale, StepsPerSecond, MeanReward);
    WindowReward = 0.0;
    WindowTransitions = 0;
}

void URLToolsGymConnector::Fail(const FString& Error)
{
    if (LastError.IsEmpty()) LastError = Error;
    UE_LOGFMT(LogRLToolsGymConnector, Error, "URLToolsGymConnector: {0}", Error);
    // An unattended benchmark must not hang on a failed learner: exit so the harness sees the error.
    if (FParse::Param(FCommandLine::Get(), TEXT("unattended")) && GetWorld())
        UKismetSystemLibrary::QuitGame(GetWorld(), nullptr, EQuitPreference::Quit, false);
}

void URLToolsGymConnector::BeginDestroy()
{
    for (FAgentSlot& Slot : Slots)
    {
        if (Slot.Policy) Slot.Policy->Shutdown();
    }
    Slots.Reset();
    Policies.Reset();
    if (Csv) Csv->Close();
    Csv.Reset();
    Super::BeginDestroy();
}
