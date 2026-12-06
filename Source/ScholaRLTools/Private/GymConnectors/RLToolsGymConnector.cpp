// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#include "GymConnectors/RLToolsGymConnector.h"
#include "GymConnectors/RLToolsSpaceTranslator.h"
#include "Policies/RLToolsNPCPolicy.h"
#include "ScholaRLTools.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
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
    FParse::Value(Cmd, TEXT("BenchmarkCsv="), CsvPath);
    FParse::Value(Cmd, TEXT("BenchmarkMaxSteps="), MaxEnvSteps);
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

void URLToolsGymConnector::Init(const FTrainingDefinition& Definitions)
{
    ApplyCommandLine();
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

            ERLToolsAlgorithm Algorithm;
            if (!ParseAlgorithm(Slot.Profile, Algorithm))
            {
                Fail(FString::Printf(TEXT("Agent %s has no usable profile ('%s'); pass -RLToolsProfile=<algo>/project/<name>."), *AgentId, *Slot.Profile));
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
        UE_LOGFMT(LogRLToolsGymConnector, Log, "Reached {0} env steps; closing.", EnvSteps);
        Update.Status = EConnectorStatusUpdate::CLOSED;
        UKismetSystemLibrary::QuitGame(GetWorld(), nullptr, EQuitPreference::Quit, false);
        return &Update;
    }
    if (bResetRequested)
    {
        bResetRequested = false;
        Update.UpdateType = ETrainingUpdateType::RESET;
        return &Update;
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
    if (EnvSteps % 5000 == 0) LogProgress();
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

void URLToolsGymConnector::LogProgress()
{
    int64 Updates = 0;
    for (const FAgentSlot& Slot : Slots)
    {
        FRLToolsLearningStats Stats;
        if (Slot.Policy && Slot.Policy->GetLearningStats(Stats)) Updates = FMath::Max(Updates, Stats.Updates);
    }
    const double Seconds = FPlatformTime::Seconds() - StartSeconds;
    UE_LOGFMT(LogRLToolsGymConnector, Log, "Progress: {0} steps, {1} episodes, {2} updates, {3} steps/s, mean reward/transition {4}",
        EnvSteps, Episodes, Updates, Seconds > 0 ? FMath::RoundToInt(EnvSteps / Seconds) : 0,
        WindowTransitions > 0 ? WindowReward / WindowTransitions : 0.0);
    WindowReward = 0.0;
    WindowTransitions = 0;
}

void URLToolsGymConnector::Fail(const FString& Error)
{
    if (LastError.IsEmpty()) LastError = Error;
    UE_LOGFMT(LogRLToolsGymConnector, Error, "URLToolsGymConnector: {0}", Error);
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
