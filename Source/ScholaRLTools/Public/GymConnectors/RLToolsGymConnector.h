// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GymConnectors/AbstractGymConnector.h"
#include "Policies/AdaptiveLearningTypes.h"
#include "RLToolsPolicyTypes.h"
#include "RLToolsGymConnector.generated.h"

class URLToolsNPCPolicy;
class FRLToolsSpaceTranslator;

/**
 * A gym connector that trains in-engine with RLtools instead of sending steps to Python.
 *
 * It drives the same Schola gym environments as the gRPC connector (their Step, Reset, rewards and
 * episode ends are unchanged), so the RLtools and SB3 backends train identical game code.
 *
 * Lockstep: the environments are stepped only when every running agent has an action. Agents of
 * the same role (the same profile) across all environments share one learner via SharedGroup.
 *
 * Command-line overrides (all optional):
 *   -RLToolsProfile=<name>           profile for every agent (or Agent=Profile pairs, comma separated)
 *   -RLToolsSeed=<n>                 learner and random-baseline seed
 *   -RLToolsRandom                   random actions, no learning (the no-learning baseline)
 *   -RLToolsGradientSteps=<n>        gradient updates per training round (off-policy)
 *   -RLToolsTrainFrequency=<n>       env steps per training round (off-policy)
 *   -RLToolsPPOEpochs=<n>            PPO epochs per rollout
 *   -RLToolsLearningStarts=<n>       stored experiences before off-policy training
 *   -RLToolsLearningRate=<x>         optimizer learning rate
 *   -RLToolsAsync                    let the game run ahead of training (default: synchronous, like SB3)
 *   -BenchmarkCsv=<path>             write one CSV row per finished episode
 *   -BenchmarkLogEvery=<n>           env steps between progress log lines (default 5000)
 *   -RLToolsSaveCheckpoint=<path>    save the learner when -BenchmarkMaxSteps is reached
 *   -RLToolsLoadCheckpoint=<path>    load a learner checkpoint before the first step
 *   -BenchmarkMaxSteps=<n>           request engine exit after this many env steps
 */
UCLASS(Blueprintable, EditInlineNew, DefaultToInstanced)
class SCHOLARLTOOLS_API URLToolsGymConnector : public UAbstractGymConnector
{
    GENERATED_BODY()

public:
    URLToolsGymConnector();
    virtual ~URLToolsGymConnector();

    /** Profile used for agents with no entry in ProfileByAgent. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools")
    FString DefaultProfile;

    /** Agent id (as reported by the environment) -> profile name. Tag: one profile per role. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools")
    TMap<FString, FString> ProfileByAgent;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools")
    FRLToolsRuntimeSettings Settings;

    /** Ignore the learner and act uniformly at random: the no-learning baseline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools")
    bool bRandomActions = false;

    /**
     * Hold the environments until every learner has stored all submitted experience and finished the gradient
     * updates it owes. This matches SB3, where the environment waits for training, so both backends do the same
     * learning work per env step. Off, the game runs ahead and RLtools trains on whatever it keeps up with.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools")
    bool bSynchronousLearning = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Benchmark")
    FString CsvPath;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Benchmark", meta = (ClampMin = "0"))
    int64 MaxEnvSteps = 0;

    /** Demo pacing: slow for the first DemoIntroSeconds (untrained behavior is visible), then full speed while
     * learning, then slow again once all of the last 20 episodes terminated with a return of at least DemoSolvedReturn
     * and averaged at most DemoMaxMeanLength steps. Sets t.MaxFPS. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Demo")
    bool bDemoPacing = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Demo", meta = (EditCondition = "bDemoPacing"))
    float DemoIntroSeconds = 4.0f;

    /** An episode counts as solved when its return is at least this (Basic: goal = ~0.95, left end = ~0.05). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Demo", meta = (EditCondition = "bDemoPacing"))
    float DemoSolvedReturn = 0.5f;

    /** ...and the last 20 episodes must average at most this many steps (Basic's shortest path is 5). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Demo", meta = (EditCondition = "bDemoPacing"))
    float DemoMaxMeanLength = 7.0f;

    /** Frames (= agent steps) per second while slowed down. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Schola|RLtools|Demo", meta = (EditCondition = "bDemoPacing"))
    float DemoSlowFps = 6.0f;

    /** Demo support: save the trained learner here when MaxEnvSteps is reached (-RLToolsSaveCheckpoint=). */
    UPROPERTY(EditAnywhere, Category = "Schola|RLtools")
    FString SaveCheckpointPath;

    /** Demo support: load this checkpoint before the first step (-RLToolsLoadCheckpoint=). */
    UPROPERTY(EditAnywhere, Category = "Schola|RLtools")
    FString LoadCheckpointPath;

    UFUNCTION(BlueprintPure, Category = "Schola|RLtools|Benchmark")
    int64 GetEnvSteps() const { return EnvSteps; }

    UFUNCTION(BlueprintPure, Category = "Schola|RLtools|Benchmark")
    int64 GetEpisodes() const { return Episodes; }

    /** Frames the environments were held because a learner was not ready. */
    UFUNCTION(BlueprintPure, Category = "Schola|RLtools|Benchmark")
    int64 GetWaitingFrames() const { return WaitingFrames; }

    UFUNCTION(BlueprintPure, Category = "Schola|RLtools")
    FString GetLastError() const { return LastError; }

    // UAbstractGymConnector
    virtual void Init(const FTrainingDefinition& AgentDefinitions) override;
    virtual bool CheckForStart() override;
    virtual FTrainingStateUpdate* ResolveEnvironmentStateUpdate() override;
    virtual void SubmitState(const FTrainingState& InTrainingState) override;
    virtual void SubmitStateWithInitialState(const FTrainingState& InTrainingState, const FInitialState& InInitialAgentStates) override;
    virtual void SubmitInitialState(const FInitialState& InInitialAgentStates) override;
    virtual EAutoResetType GetAutoResetType() override { return EAutoResetType::SameStep; }
    virtual void BeginDestroy() override;

private:
    struct FAgentSlot
    {
        int32 EnvId = 0;
        FString AgentId;
        FString Profile;
        TSharedPtr<FRLToolsSpaceTranslator> Translator;
        TObjectPtr<URLToolsNPCPolicy> Policy;
        bool bRunning = false;          // has an observation and is not done
        int64 PendingTicket = INDEX_NONE;
        TInstancedStruct<FPoint> PendingObservation; // flat
        bool bHasApplied = false;
        FAdaptiveDecision Applied;      // flat action, ids
        TInstancedStruct<FPoint> AppliedObservation; // flat
        TInstancedStruct<FPoint> SourceAction;       // action in the environment's own space
        double EpisodeReturn = 0.0;
        int32 EpisodeLength = 0;
    };

    void ApplyCommandLine();
    FString ProfileFor(const FString& AgentId) const;
    FAgentSlot* FindSlot(int32 EnvId, const FString& AgentId);
    bool BeginDecision(FAgentSlot& Slot, const TInstancedStruct<FPoint>& SourceObservation);
    bool PollDecision(FAgentSlot& Slot);
    void CloseInterval(FAgentSlot& Slot, const FAgentState& State);
    void RecordEpisode(const FAgentSlot& Slot, bool bTerminated, bool bTruncated);
    void Fail(const FString& Error);

    TArray<FAgentSlot> Slots;
    /** Keeps the slots' policies alive: FAgentSlot is not a reflected struct, so GC cannot see them there. */
    UPROPERTY(Transient)
    TArray<TObjectPtr<URLToolsNPCPolicy>> Policies;
    FTrainingStateUpdate Update;
    bool bResetRequested = false;
    FRandomStream Random;
    double StartSeconds = 0.0;
    int64 EnvSteps = 0;
    int64 Episodes = 0;
    int64 WaitingFrames = 0;
    double WindowReward = 0.0;
    double LearnerWaitSeconds = 0.0;
    FGuid CheckpointOperation;
    bool bCheckpointLoaded = false;
    /** Order this connector was initialized in this process. Vectorized maps run one connector per environment;
     * instance 0 owns the shared learner's checkpoint and the others write numbered CSVs. */
    int32 InstanceIndex = 0;
    TArray<bool> RecentWins;
    TArray<int32> RecentLengths;
    bool bDemoLearned = false;
    float AppliedMaxFps = -1.0f;
    void UpdateDemoPacing();
    /** Starts (once) or polls the checkpoint operation; true when finished, with bOk set. */
    bool PollCheckpoint(bool bSave, bool& bOk);
    int64 LogEvery = 5000;
    int64 WindowTransitions = 0;
    void LogProgress();
    bool LearnersCaughtUp() const;
    TUniquePtr<FArchive> Csv;
    FString LastError;
};
