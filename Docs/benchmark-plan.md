# Schola Examples Benchmark Plan: RLtools vs SB3

Goal: show that the native RLtools learner **learns on games other than the Chase
task**, and measure whether training inside Unreal is **faster than the stock
Schola + Python SB3 pipeline** when both do the same work per step.

Terms (**Backend**, **Gym connector**, **Profile**, **Driving loop**) are defined
in [`GLOSSARY.md`](../GLOSSARY.md). Architecture decision:
[ADR 0003](adr/0003-benchmarks-use-rltools-gym-connector.md).

## 1. What the AMD partner asked for

| Partner note | Meaning in this plan |
|---|---|
| "run unreal with benchmark, lock fps → runs faster than real time, but keeps engine running in real time" | Run with a fixed timestep (`-benchmark -fixedtimestep -fps=60 -nullrhi`). Each frame advances the game by exactly 1/60 s, so physics stays identical, while wall-clock speed is uncapped. |
| "check w/o schola" | A **no-learning baseline** per game: random actions, no learner. This is the fastest the game itself can go. |
| "compare RLtools training vs in-python SB3 … be able to swap between the two. how many steps per second" | Two **Backends** on identical game code, switched by one setting. The main metric is env steps/sec. |
| "control how fast gradient updates … check if same work as the same number of steps" | Both backends use the same update-to-data ratio, batch size, network and algorithm (SB3 defaults are the reference). |
| "move the plugin to use my version … sub out GRPc gym connection for RLtools" | ScholaExamples' `Plugins/Schola` points at this repo. A new `URLToolsGymConnector` replaces `UExternalGymConnector`. |
| "basic, 3d ball, maze solver, tag (multi agent) ← stress tests" | The four games in scope. |

Python is used **only** for the SB3 comparison and for offline charts. The
product (RLtools backend) has no Python dependency.

## 2. Architecture

```
            ┌──────────────── same game code ────────────────┐
            │  Upstream gym environment (Basic / 3DBall /    │
            │  MazeSolver / Tag) — Step, Reset, rewards       │
            └───────────────┬───────────────────┬────────────┘
                            │                   │
             UExternalGymConnector       URLToolsGymConnector   (new)
              (gRPC → Python SB3)        (in-engine RLtools)
                  SB3 backend              RLtools backend
```

`URLToolsGymConnector` (in `ScholaRLTools`, subclass of `UAbstractGymConnector`):

- Creates one `URLToolsNPCPolicy` per agent. Agents of the same role share a
  `SharedGroup` (Tag: `Taggers`, `Runners`).
- **Space translation** (the RLtools backend accepts flat Box spaces only):
  - observations: Dict of Box entries are concatenated; Discrete entries become one-hot;
  - actions: Box entries are split back out; a Discrete(N) entry becomes N
    continuous scores, and the highest score is chosen.
- **Sync over async**: gym is lockstep, while RLtools decisions are tickets.
  The connector **does not call the environment's `Step` until every agent's
  action is Ready**. It never steps with stale or default actions. Waiting
  frames are counted and reported.
- Transitions are submitted with the environment's own reward and
  terminated/truncated flags. Environment-level resets follow the gym
  auto-reset semantics.
- It reuses the *approach* of `UAdaptiveStepper` (poll → apply → close interval
  → submit) but does not modify the stepper.

## 3. Repo layout

- Branch: `feat/schola-examples-benchmark`, cut from latest `main` (the chase
  fixes ship separately).
- New UE 5.8 project, `Examples/ScholaBenchmarks/`, imported from
  `GPUOpen-LibrariesAndSDKs/ScholaExamples` (UE 5.7 assets, upgraded):
  - `Content/Examples/{Basic,3DBall,MazeSolver,Tag}/`
  - `Source/ScholaBenchmarks/{Basic,Ball3D,MazeSolver,Tag}/` (only if C++ is needed)
  - `Plugins/Schola` linked to this repo's plugin
  - `Config/ScholaRLTools.json`: one Profile per game/role
  - `Config/BenchmarkThresholds.json`: pass thresholds (editable, see §6)
- `Examples/NativeLearning` (Chase) is untouched.

## 4. Algorithms and matched work

| Game | Agents | RLtools | SB3 |
|---|---|---|---|
| Basic | 1 | PPO + score-per-option actions | PPO (native) |
| 3D Ball | 1 (or vec) | SAC | SAC |
| Maze Solver | 1 | PPO + score-per-option actions | PPO (native) |
| Tag | multi, 2 roles, both learn | PPO per role (`SharedGroup`) | PPO (upstream setup) |

The RLtools Profiles copy SB3 defaults: SAC uses 1 gradient update per env
step and batch 256. PPO uses n_steps 2048, batch 64 and 10 epochs. The same
network sizes are used on both sides. Any tuning beyond this is reported
separately, never mixed into the matched comparison.

## 5. Harness

`Examples/ScholaBenchmarks/Run-Benchmark.ps1 -Game <Basic|Ball3D|Maze|Tag> -Backend <RLtools|SB3|Random> -Seed <n> [-Steps <n>]`

- Always launches with `-benchmark -fixedtimestep -fps=60 -nullrhi`.
- `Random` = the no-learning baseline (also the speed ceiling).
- `SB3` launches stock `Resources/python/schola` SB3 training via
  `UExternalGymConnector`, unmodified except for matched hyperparameters.
- Logs each game's resolved observation and action spaces on startup.
- Writes CSV to `Saved/Benchmarks/<game>/<backend>/seed<n>.csv` with columns
  `env_steps, wall_seconds, gradient_updates, episode, episode_reward,
  episode_length, success, waiting_frames`.
- Seeds: 3 per (game, backend). Step budgets (starting points, adjusted once
  SB3 shows convergence): Basic 50k, 3D Ball 300k, Maze 500k, Tag 1M.

## 6. Pass criteria ("it learns")

RLtools passes a game when its mean over 3 seeds, over the last 100 episodes, meets:

| Game | Default threshold |
|---|---|
| Basic | ≥ 95% episodes reach the goal |
| 3D Ball | mean episode length ≥ 90% of max |
| Maze Solver | solve rate ≥ 80% |
| Tag | taggers ≥ 1.5× random catch rate; runners ≥ 1.5× random survival time |

Fallback: if stock SB3 also can't reach a threshold, the target becomes
"within 10% of SB3's final score".

**Thresholds are deliberately adjustable.** They live in
`Config/BenchmarkThresholds.json`, not in code. Any change is recorded in the
results report with the reason, so tuning stays visible.

## 7. Report

`Docs/benchmark-results.md`, per game:

1. **Learning curve**: reward vs env steps, mean ± spread over seeds, with
   RLtools, SB3 and Random lines.
2. **Pass/fail** against §6, plus the threshold values used.
3. **Speed table**: env steps/sec, gradient updates/sec, wall-clock time to
   threshold, and RLtools waiting frames, for each backend. The Random baseline
   steps/sec is the ceiling.

Charts are generated by an offline Python plotting script from the CSVs. This
is a reporting tool only.

## 8. Milestones

1. **Branch + import**: branch from `main`; import ScholaExamples into
   `Examples/ScholaBenchmarks`, upgrade to 5.8, link the plugin; all four games
   open and run with the Random backend. Record the logged spaces.
2. **Connector core**: `URLToolsGymConnector` with space translation and the
   lockstep wait. Automation tests (modelled on `AdaptiveStepperTest.cpp`):
   flattening round-trip, discrete mapping, no step until all agents are Ready,
   transitions aligned to the action that caused them, resets.
3. **Basic learns** on RLtools (the smallest end-to-end proof).
4. **3D Ball learns** (SAC, continuous).
5. **Maze Solver learns** (sparse reward).
6. **Tag learns** (two roles, `SharedGroup`s, multi-agent stress).
7. **SB3 side**: stock pipeline with matched hyperparameters on all four games.
8. **Harness + full runs**: 4 games × 3 backends × 3 seeds.
9. **Report**: `benchmark-results.md` with charts, pass/fail and the speed table.

Escalation: if a discrete game fails under score-per-option actions, add real
categorical PPO support to `ScholaRLTools` (deferred, see ADR 0003).
