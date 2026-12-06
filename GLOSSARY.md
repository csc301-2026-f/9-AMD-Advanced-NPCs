# Advanced NPCs (Schola native adaptive learning)

Terms specific to migrating chase-style online-learning experiments from the
example-owned SAC prototype onto the Schola plugin's native backend
(`ScholaRLTools` / `URLToolsNPCPolicy`).

## Language

**Profile**:
A pre-compiled RLtools configuration (observation count, action count, algorithm,
network/batch/replay settings) that `URLToolsNPCPolicy` must resolve before it can
construct a learner. Declared in a project's `Config/ScholaRLTools.json` and
compiled by the generator commandlet; `Init` fails if no matching profile exists.
_Avoid_: shape, configuration (alone, without "profile")

**Driving loop**:
The per-tick glue that runs observe → decide → act → learn against an adaptive
policy (`RequestDecision` → `TryGetDecision` → apply → `SubmitExperience`). The
Chase demo hand-writes one. The reusable form is `UAdaptiveStepper`, which drives
any agent that implements `IAgent` and `IAdaptiveAgent`.
_Avoid_: "coordinator"

**Gym connector**:
The Schola component that sits between a training environment (one that
reports per-agent observations, rewards and terminated/truncated) and whatever
trains it. `UExternalGymConnector` sends steps over gRPC to Python (the SB3
backend). A connector that trains in-engine instead is the RLtools backend's
counterpart.
_Avoid_: "gRPC connection" as a synonym (gRPC is just one connector's transport)

**Frozen**:
In the plugin, a `SubmitExperience` rejection reason returned when
`SetLearningEnabled(false)` is active — admission is paused, nothing else.
It does **not** affect whether actions are sampled or deterministic; that is
`SetInferenceMode`. (The old prototype's `ChaseSession::SetFrozen` combined both
effects in one flag — that combined behavior does not exist in the plugin and
must be reproduced by setting `SetLearningEnabled(false)` and
`SetInferenceMode(Deterministic)` together.)
_Avoid_: using "frozen" to mean deterministic inference alone

**Backend**:
Where training happens for a benchmark run. **RLtools backend**: the learner
runs inside the Unreal process through `URLToolsNPCPolicy`. **SB3 backend**:
Unreal sends steps over gRPC to a Python gym environment, and Stable-Baselines3
trains there. A benchmark compares the two on the same game with matched work
per step.
_Avoid_: "mode", "connection" (the gRPC link is only one part of the SB3 backend)

**Chase task**:
The pursuit scenario (chaser NPC vs. a scripted runner) used to exercise the
learner. Its specific observation layout, reward shaping, and visuals are
disposable test material, not a fixed contract — they may be redesigned for
the Unreal migration as long as the same kind of adaptation claim (learns,
then recovers after the runner's behavior changes) is being tested.
_Avoid_: treating ChaseWorld's exact fields as something that must be ported
