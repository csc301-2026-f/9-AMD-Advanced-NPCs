# Upstream provenance

Imported from [GPUOpen-LibrariesAndSDKs/ScholaExamples](https://github.com/GPUOpen-LibrariesAndSDKs/ScholaExamples)
at commit `e167642c743ae0ecee53a36876ca855114aee16a` (UE 5.7, Schola 2.1).

Kept as upstream, unmodified:
- `Content/Examples/{Basic,3DBall,MazeSolver,Tag,Common}` and the assets they
  reference (`Characters/`, `StarterContent/`, `LevelPrototyping/` subsets only).
- `Source/ScholaExamples` (Tag C++).
- `Config/`.

Changed for this repo:
- `ScholaBenchmarks.uproject`: UE 5.8; RaceTrack module and ChaosVehiclesPlugin removed.
- `ScholaExamples.Build.cs`: dropped the unused `RaceTrack` dependency.
- `Config/DefaultGame.ini`: `ProjectName`.
- Plugin is this repo's Schola, linked by `Prepare-ScholaBenchmarks.ps1`.

The game logic must stay identical to upstream, so the SB3 and RLtools
backends train the same code (see Docs/adr/0003).

## Game-logic fixes (apply to every backend)

- **Basic: `BasicEnvironment` never updated `PositionX`.** `GetStatus` and
  `GetReward` read the environment's `PositionX`, which stayed 0 while the agent
  moved, so the goal and episode end could never trigger (reward was always the
  -0.01 step penalty). The placed agent (`basic_lildude`) moves only its actor
  location; its own `PositionX` also stays 0. Fix: in `Step`, after `Act`, set
  `PositionX` to `VisualActor` → `Get Actor Location` → X (the environment and
  `StartX` are at 0, so location X is in `MinX`..`MaxX` units). `Reset` already
  sets `PositionX = StartX`. Verified: random actions now finish 138 episodes per
  5,000 steps, 60% at the goal (2026-12-07).
