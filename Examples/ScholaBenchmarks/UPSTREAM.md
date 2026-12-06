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
  -0.01 step penalty). Fix: `Step` and `Reset` set `PositionX` from the agent's
  X location before `GetStatus`/`GetReward` run. Found by tracing per-step
  observations vs. the environment variable (2026-12-06).
