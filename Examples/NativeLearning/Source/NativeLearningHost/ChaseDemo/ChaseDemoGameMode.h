// Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
// Minimal, watchable chase: a chaser learns (via the real Schola plugin, URLToolsNPCPolicy) to
// catch a scripted runner. Plan step 3 (scene) + step 4 (driving loop). No hand-authored map
// content: both actors are spawned in BeginPlay using engine basic-shape meshes.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Camera/CameraActor.h"
#include "Engine/DirectionalLight.h"
#include "Policies/RLToolsNPCPolicy.h"
#include "ChaseDemoRunnerPatterns.h"
#include "ChaseDemoGameMode.generated.h"

class AChaseDemoActor;

/** Plain 2D task state. Disposable test material (see GLOSSARY.md "Chase task") -- deliberately
 * not a port of Examples/AdaptiveTag's ChaseWorld, to avoid recoupling to the old prototype.
 */
USTRUCT(BlueprintType)
struct FChaseDemoState
{
    GENERATED_BODY()

    UPROPERTY()
    FVector2D ChaserPosition = FVector2D(10, 10);

    UPROPERTY()
    FVector2D RunnerPosition = FVector2D(40, 40);

    UPROPERTY()
    int32 StepsThisEpisode = 0;

    UPROPERTY()
    int32 EpisodesCompleted = 0;

    UPROPERTY()
    int32 CatchesThisEpisodeWindow = 0;
};

/**
 * Autonomous-only for now (Q12): the runner follows a fixed scripted pattern, the chaser is driven
 * by URLToolsNPCPolicy. ApplyChaserAction (below) is the one seam to swap in player input later (Q15)
 * -- do not move its logic elsewhere.
 */
UCLASS()
class NATIVELEARNINGHOST_API AChaseDemoGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AChaseDemoGameMode();

    /** Compiled profile id for the chase-demo-sac profile in Config/ScholaRLTools.json. Named
     * distinctly from the chase adaptation test's own chase-sac profile.
     * Project-generated profiles are identified as "<algorithm>/project/<name>", not "<algorithm>/<name>"
     * (that second form is only for the three shipped example profiles).
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    FString ConfigurationId = TEXT("sac/project/chase-demo-sac");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float BoardSize = 100.0f;

    // Per-step distance. The chaser is 1.5x faster than the runner so a sensible pursuit catches
    // within a few seconds: early rounds end quickly and the learner sees catches (the big reward)
    // almost immediately, which is what makes improvement visible within seconds.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float ChaserMaxSpeed = 0.9f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float RunnerSpeed = 0.6f;

    /** Same six behaviors as Examples/AdaptiveTag's terminal chase demo
     * (ChaseDemoRunnerPatterns.h, ported from RunnerPatterns.h/.cpp). Press 1-6 in-game to pick
     * one directly (shown on the HUD); this is just the initial value.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    EChaseDemoRunnerPattern RunnerPattern = EChaseDemoRunnerPattern::RightTurn;

    /** How many chase steps run per real engine tick; F cycles 1/4/12, matching TagArena's own
     * speed-up control. Unlike a DeltaSeconds multiplier, this matches the terminal demo's model
     * where movement is a fixed distance per step, not a continuous real-time velocity.
     */
    UPROPERTY(BlueprintReadOnly, Category = "ChaseDemo")
    int32 StepsPerTick = 4;

    /** Space toggles this. While true, StepChase never runs -- the board, HUD counters and
     * training all freeze, same as TagArena's own bPaused.
     */
    UPROPERTY(BlueprintReadOnly, Category = "ChaseDemo")
    bool bPaused = false;

    /** Tab toggles this. WASD then drives the runner directly (same per-step distance model as
     * the chaser) instead of RunnerPattern's scripted behavior. The chaser keeps learning either
     * way -- SubmitExperience doesn't know or care what moved the runner.
     */
    UPROPERTY(BlueprintReadOnly, Category = "ChaseDemo")
    bool bPlayerControlsRunner = false;

    /** L toggles this (same key TagArena uses). While true the policy keeps acting but stops
     * training -- the plugin's "Frozen" (GLOSSARY.md).
     */
    UPROPERTY(BlueprintReadOnly, Category = "ChaseDemo")
    bool bLearningFrozen = false;

    /** Rounds in the HUD's rolling catch rate (the terminal demo's stats_window). Cleared when the
     * runner pattern, runner control or learning state changes, so a drop-and-recover after a
     * switch is visible instead of averaged away into an all-time total. Small, so the rate
     * reacts within seconds.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    int32 RecentWindowSize = 10;

    /** On-screen size of each circle, in board units. Purely visual: catching still uses
     * CatchDistance. The grey floor is drawn one radius larger than the board on every side, so a
     * circle sitting on the edge of the board stays fully inside the arena.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float ActorDiameter = 5.0f;

    /** How much of the screen's shorter side the arena fills (0.85 = 85%). Re-applied every frame
     * from the real viewport shape, so the whole arena stays visible in any window size.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float ArenaScreenFraction = 0.85f;

    /** Training updates per chase move. The learner trains at a fixed number of updates per
     * second, so fewer per move means it keeps up with more moves per second.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    int32 GradientStepsPerMove = 6;

    /** Moves collected before the first training update. Equal to the profile's batch size
     * (32), so training starts about a second after Play instead of waiting on a large buffer.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    int32 LearningStartsMoves = 32;

    /** How long the white catch-flash and the "CAUGHT!" banner hold before the episode resets.
     * Change this value to retune it -- nothing else needs editing.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float CatchFlashDuration = 0.3f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float CatchDistance = 3.0f;

    /** Reward shaping lives here, not in the SAC profile (see docs/adr/0002, step 1 correction). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    float CatchBonus = 2C0.0f;

    /** Short rounds: many rounds per minute means the rolling catch rate moves within seconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ChaseDemo")
    int32 MaxEpisodeSteps = 160;

    UPROPERTY(BlueprintReadOnly, Category = "ChaseDemo")
    FChaseDemoState State;

    /** Read by ChaseDemoHUD. Owned here so the HUD stays a pure display, no logic of its own. */
    UFUNCTION(BlueprintPure, Category = "ChaseDemo")
    FRLToolsLearningStats GetDisplayStats() const;

    UFUNCTION(BlueprintPure, Category = "ChaseDemo")
    URLToolsNPCPolicy* GetPolicy() const { return Policy; }

    /** True for CatchFlashDuration seconds after a catch -- the HUD uses this to draw the
     * "CAUGHT!" banner for exactly as long as the actors are flashing white.
     */
    UFUNCTION(BlueprintPure, Category = "ChaseDemo")
    bool IsCatchFlashActive() const { return CatchFlashTimeRemaining > 0.0f; }

    /** Catch rate over the last RecentWindowSize rounds (0 when none yet). */
    float GetRecentCatchRate() const;

    /** Rounds currently in the rolling window. */
    int32 GetRecentCount() const { return RecentOutcomes.Num(); }

    /** World point at the middle of the arena's right edge, where the HUD draws "CAUGHT!". The
     * camera looks straight down with board +Y to the screen's right.
     */
    FVector GetArenaRightEdgeWorld() const
    {
        return FVector(BoardSize * 0.5f, BoardSize + ActorDiameter * 0.5f, 0.0f);
    }

protected:
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    /** The one seam for later player input (Q15): replaces this call's result with player input,
     * nothing else in Tick changes. Returns the actually-applied action (post speed-cap), which is
     * what SubmitExperience must report as ExecutedAction -- never the raw policy output.
     */
    FVector2D ApplyChaserAction(const FVector2D& RequestedVelocity) const;

    /** Runs one chase step (one decision resolve + one movement update for both actors). Returns
     * false only when a decision could not be requested/resolved this call, so the StepsPerTick
     * loop in Tick knows to stop early rather than skip ahead.
     */
    bool StepChase();
    TArray<float> BuildObservation() const;
    void ResetEpisode(bool bCountAsEpisode);

    /** WASD direction for the player-controlled runner (Tab), same W/A/S/D-to-XY mapping
     * TagArenaPawn uses. Returns zero if no player controller or no keys held.
     */
    FVector2D GetPlayerRunnerInput() const;

    /** A single flat colored square matching the board, so the arena reads as a bounded play
     * area instead of a void with two shapes floating in it. Plain and solid-colored by request
     * -- no Content/ asset needed.
     */
    void BuildArena();

    /** Keeps the whole arena framed at ArenaScreenFraction of the viewport's shorter side. */
    void FitCameraToViewport();

    /** Appends one round's outcome to the rolling catch-rate window. */
    void RecordOutcome(bool bCaught);

    UPROPERTY()
    TObjectPtr<URLToolsNPCPolicy> Policy;

    UPROPERTY()
    TObjectPtr<AChaseDemoActor> ChaserActor;

    UPROPERTY()
    TObjectPtr<AChaseDemoActor> RunnerActor;

    // No player pawn exists (Q12: autonomous-only for now), so PIE has no camera to view through
    // unless we spawn and possess one ourselves.
    UPROPERTY()
    TObjectPtr<ACameraActor> OverviewCamera;

    // The Entry map has no light actors of its own, and the basic-shape meshes use a lit
    // material: without a movable light, the scene renders solid black regardless of camera setup.
    UPROPERTY()
    TObjectPtr<ADirectionalLight> SunLight;

    // Driving-loop bookkeeping (Q3/Q13: throwaway, experiment-scoped, not a reusable stepper).
    int64 PendingDecisionId = INDEX_NONE;
    bool bHasPendingDecision = false;
    // The exact point sent with RequestDecision, kept verbatim so the experience we submit
    // records what was actually asked, never a re-derived approximation of it.
    TInstancedStruct<FPoint> PendingObservationPoint;
    // Last applied action, in action-space units ([-1, 1] per axis) -- feeds the next
    // observation's velocity terms. Zero at episode start (chaser considered stationary).
    FVector2D LastChaserActionSpace = FVector2D::ZeroVector;
    FVector2D LastRunnerVelocityUnit = FVector2D::ZeroVector;

    // Runner pattern bookkeeping (ChaseDemoRunnerPatterns.h), ported from the terminal demo.
    FChaseDemoRunnerState RunnerPatternState;
    FRandomStream RunnerRng;

    // Counts down from CatchFlashDuration once a catch happens; StepChase stays paused and
    // ResetEpisode is deferred until it reaches zero (see Tick), so the catch is actually visible
    // for one real-time window instead of resetting in the same frame it occurred.
    float CatchFlashTimeRemaining = 0.0f;

    // Rolling window of round outcomes (true = caught), oldest first.
    TArray<bool> RecentOutcomes;
};
