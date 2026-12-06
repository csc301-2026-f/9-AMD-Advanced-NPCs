# 0003: Schola example benchmarks use an RLtools gym connector, not the adaptive stepper

## Status

Accepted (2026-12-06)

## Context

The AMD partner asked us to take the upstream Schola examples (Basic, 3D Ball,
Maze Solver, Tag), "sub out [the] gRPC gym connection for RLtools", and
"compare RLtools training vs in-python SB3 … be able to swap between the two …
check if same work as the same number of steps".

The repo already has `UAdaptiveStepper` + `IAdaptiveAgent`, the reusable
driving loop for in-game adaptive NPCs. It is agent-centric: each agent
supplies its own reward and episode status.

The upstream examples are gym environments instead. Their reward, termination
and reset logic lives in the environment's `Step`/`Reset`, which a gym
connector calls. Basic, 3D Ball and Maze are Blueprint-only.

## Decision

Add `URLToolsGymConnector`, a `UAbstractGymConnector` that drives the existing
environments and trains with `URLToolsNPCPolicy` (using `SharedGroup` per role).
The games stay unmodified. Switching backends means choosing which connector
the environment uses.

## Alternatives considered

- **Use `UAdaptiveStepper` directly.** Rejected for these reasons:
  - every game's Blueprints would need `IAdaptiveAgent` added by hand;
  - reward and done logic would have to move out of the environments, because
    the stepper never calls the environment's `Step`;
  - SB3 would then train different game code than RLtools, which breaks the
    "same work" comparison;
  - per-agent resets don't match the whole-environment resets in 3D Ball and Tag.
- **A connector built on an extracted stepper core.** Rejected for now because
  it would refactor code another team owns, put its tests and guide at risk,
  and add coordination cost.

## Consequences

- The stepper remains the path for in-game NPCs (Chase, Lyra, crowds); the
  connector is for gym-style training environments.
- The connector re-implements the poll/apply/submit interval logic and needs
  its own tests.
- The RLtools backend accepts flat Box spaces only, so the connector flattens
  Dict observations and maps each Discrete(N) action to N scores (the highest
  one is chosen). Real categorical PPO support is deferred unless a discrete
  game fails to learn.
