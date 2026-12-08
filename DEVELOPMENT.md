# Maintainer guide

How to set up, build, test, extend and release this fork of AMD Schola. Read the [README](README.md) first
for what each NPC type does. Upstream Schola's contribution rules ([CONTRIBUTING.md](CONTRIBUTING.md)) and
installation notes ([README-Schola.md](README-Schola.md)) still apply. This guide covers what this project
added.

## Contents

- [Repository layout](#repository-layout)
- [Toolchains](#toolchains)
- [First-time setup](#first-time-setup)
- [Shared Policy runtime](#shared-policy-runtime)
- [Testing](#testing)
- [Continuous integration](#continuous-integration)
- [Extending each NPC type](#extending-each-npc-type)
- [Conventions](#conventions)
- [Releases](#releases)
- [Open work](#open-work)

## Repository layout

The repository root is the Schola plugin (`Schola.uplugin`). Unreal compiles every module under `Source/`.

| Path | Contents | Feature |
| --- | --- | --- |
| [`Source/ScholaInferenceUtils`](Source/ScholaInferenceUtils) | Policies, steppers and the background scheduler. Shared Policy: [`ISharedPolicy`](Source/ScholaInferenceUtils/Public/Policies/SharedPolicyInterface.h), [`FSharedNPCBinding`](Source/ScholaInferenceUtils/Public/Policies/SharedPolicyTypes.h), [`USharedPolicyStepper`](Source/ScholaInferenceUtils/Public/Steppers/SharedPolicyStepper.h), and [binding/stepper tests](Source/ScholaInferenceUtils/Private/Test) | All |
| `Source/ScholaRLTools` | `URLToolsNPCPolicy`, world learner service, configuration assets, checkpoints. Engine-independent learner in `Private/Learning` | Adaptive |
| [`Source/ScholaNNE`](Source/ScholaNNE) | NNE policies and background batch backend; [`UNNESharedPolicy`](Source/ScholaNNE/Public/Policies/NNESharedPolicy.h) (A), [`UNNEPerHeadSharedPolicy`](Source/ScholaNNE/Public/Policies/NNEPerHeadSharedPolicy.h) (C), and [policy contract tests](Source/ScholaNNE/Private/Test) | Background, Shared Policy |
| [`Source/ScholaNNE/Public/SharedPolicyNPC`](Source/ScholaNNE/Public/SharedPolicyNPC), [`Source/ScholaNNE/Private/SharedPolicyNPC`](Source/ScholaNNE/Private/SharedPolicyNPC) | Lyra demo integration: `ASharedPolicyNPCManager`, `USharedPolicyPawnAgent`, and embedded [`SharedPolicyNPCModels.h`](Source/ScholaNNE/Private/SharedPolicyNPC/SharedPolicyNPCModels.h) | Shared Policy |
| [`Source/ScholaNNE/Private/Test/SharedPolicyNPC`](Source/ScholaNNE/Private/Test/SharedPolicyNPC) | NPC manager, adapter, and focus-release automation tests | Shared Policy |
| `Source/ScholaMass` | Mass gather/apply processors, fragments and the inference subsystem | Background |
| `Source/ThirdParty/RLTools` | RLtools headers pinned to `b32d9985c65a5e098a6bbf190fd994962d288b99`, with its license | Adaptive |
| `Source/Schola*` (other) | Upstream Schola: core, training, imitation, protobuf, StateTree, editor | Upstream |
| `Tools/ScholaRLToolsNative` | Engine-free builds of the RLtools learner: checkpoint tests, chase adaptation, scaling benchmark | Adaptive |
| `Examples/NativeLearning` | Minimal UE 5.8 host that links the whole plugin and runs the adaptive and RLtools tests | Adaptive |
| `Examples/AdaptiveTag` | Tag arena game (UE 5.7), `chase_sim` simulator, and the example-owned SAC runtime shared with AdaptiveSAC | Adaptive (demos) |
| `Examples/AdaptiveSAC` | UE 5.8 host for the example SAC learner behind `UAdaptiveNPCPolicy` | Adaptive (legacy) |
| [`Examples/BackgroundNPCs`](Examples/BackgroundNPCs) | 20,000-agent Mass crowd; host for the full Shared Policy Unreal suite and the separate NNE benchmark matrix | Background, Shared Policy |
| `Examples/CampusCrowd` | North Campus crowd (Git LFS assets) | Background |
| [`Tools/Lyra`](Tools/Lyra) | [macOS setup and build scripts](Docs/Lyra-Integration.md), compatibility patch, [StateTree demo assets](Tools/Lyra/DemoContent/README.md), and [ONNX header generator](Tools/Lyra/generate_shared_policy_npc_models.py) | Shared Policy |
| [`Prototypes/SharedPolicy`](Prototypes/SharedPolicy) | Python reference model, ONNX export, and A–E architecture benchmarks | Shared Policy |
| `Prototypes/NativeLearning` | CMake build of the plugin learner for Windows | Adaptive |
| `Test/` | Upstream Python tests; `Test/rltools_generation` checks the configuration generator in C# | Upstream, Adaptive |
| `Docs/Sphinx/guides` | Developer guides; `Docs/Diagrams` holds architecture diagrams | All |
| `Resources/python` | Upstream Schola Python package (training, gym adapters) | Upstream |
| `deliverables/` | Course submissions and evidence (D1–D4), team records | Course |

Native test programs live under `Tools/`, never under `Source/`: Unreal compiles every `.cpp` under
`Source/`, so a `main()` there breaks the plugin build.

## Toolchains

| Work | Platform | Tools |
| --- | --- | --- |
| Unreal modules, NativeLearning, AdaptiveSAC | Windows | UE **5.8.4**, Visual Studio 2022 with *Game development with C++*, a Windows SDK |
| BackgroundNPCs, CampusCrowd | Linux (validated), Windows (untested) | UE **5.8.3+** with NNERuntimeORT, clang. Recording also needs X11, ffmpeg and xdotool |
| Unreal on Apple Silicon | macOS | UE 5.8, Xcode; see [Docs/macOS-Setup.md](Docs/macOS-Setup.md) |
| Shared Policy Unreal and Lyra demo | macOS ARM64 (verified) | UE **5.8.4**, Xcode and command-line tools, Metal toolchain, macOS gRPC/protobuf archives, and `NNERuntimeORT` for `NNERuntimeORTCpu`. Lyra Starter Game is obtained separately |
| Tag arena | Windows | UE **5.7**, Visual Studio 2022, CMake 3.20+ for its native tests |
| Native learner, chase, scaling | macOS, Linux | clang++ or g++ with C++20 |
| Shared Policy prototype | Any | Python 3.12, [`uv`](https://docs.astral.sh/uv/) |
| Configuration generator tests | Windows | The .NET runtime bundled with UE 5.8 (`Run.ps1` finds it from `-EnginePath`, or pass `-DotNetPath`) |
| Docs | Any | Sphinx (`Docs/Sphinx`) |

Scripts find the engine through the Epic launcher registry, `-EnginePath`, or `UE_ENGINE_ROOT`.

## First-time setup

Install Git and Git LFS, then clone the source checkout:

```sh
git clone https://github.com/csc301-2026-f/9-AMD-Advanced-NPCs.git
cd 9-AMD-Advanced-NPCs
git lfs pull          # gRPC build libraries and CampusCrowd geometry
```

Then pick the part you are working on. Every example host links the plugin itself, so no copy step is
needed:

- **Adaptive, Unreal:** `./Examples/NativeLearning/Test-NativeLearning.ps1 -EnginePath <UE_5.8>`. This
  creates `Examples/NativeLearning/Plugins/Schola` as junctions to this repository, builds
  `NativeLearningEditor`, and runs the tests. Open `NativeLearning.uproject` in the editor afterwards to
  work interactively.
- **Adaptive, no Unreal:** `Tools/ScholaRLToolsNative/build.sh`.
- **Background and CampusCrowd:** open the repository in the [Docker devcontainer](README.md#docker-devcontainer).
  `Examples/CampusCrowd/Scripts/build.sh` and `Scripts/package.sh` in the example use
  `UE_ENGINE_ROOT` from the image and create the project’s Schola links. Run **Dev Containers: Rebuild
  Container** after changing the Dockerfile or container configuration. If dependency setup needs
  to be rerun, run `bash .devcontainer/post-create.sh` from the repository root inside the container.
  For the older host comparison example, run `Examples/BackgroundNPCs/Scripts/build.sh`.
- **Shared Policy, Python experiments:** `cd Prototypes/SharedPolicy && uv sync --locked --python 3.12`.
  This does not build the Unreal plugin.
- **Shared Policy, reusable Unreal code:** complete [macOS setup](Docs/macOS-Setup.md) and build the
  [BackgroundNPCs test host](#shared-policy-unreal-automation-on-macos). Lyra is not needed for this.
- **Shared Policy, Lyra gameplay:** obtain Lyra separately, follow the [Lyra setup and build guide](Docs/Lyra-Integration.md),
  then [install the four demo assets and run the demo](Tools/Lyra/DemoContent/README.md).
- **Tag arena:** `cd Examples/AdaptiveTag && ./Prepare-LearningDemo.ps1 && ./Build.ps1`.

The first Unreal C++ build takes several minutes. Generated `Binaries/`, `Intermediate/`, `Saved/` and
`Plugins/` links are git-ignored. Never commit them.

### Rendering CampusCrowd in Docker

The default devcontainer supports headless validation. For a rendered smoke test, first create the
Linux package using the [README](README.md#docker-devcontainer). On a Linux host with NVIDIA Container
Toolkit, run from the repository root:

```bash
docker build -t schola-dev .devcontainer
docker run --rm --gpus all -e NVIDIA_DRIVER_CAPABILITIES=all --shm-size=8g \
  --mount "type=bind,src=$PWD,dst=/repo" -w /repo/Examples/CampusCrowd \
  --entrypoint bash schola-dev -lc '
    export XDG_RUNTIME_DIR="$(mktemp -d)"
    xvfb-run -a -s "-screen 0 1600x900x24" Saved/Package/Linux/CampusCrowd.sh \
      -UseGlobalVulkanLoader -Demo=Scale -Students=32 -MigrationTimeScale=16 \
      -windowed -unattended -nosound -WarmupSeconds=2 -CaptureSeconds=3 \
      -Report="$PWD/Saved/package-vulkan.json"
  '
```

For live interaction, pass an authorized X11 display into the GPU-enabled container and launch the
game on that display with `-Demo=Four`. The virtual display above is suitable for automated rendering
or recording. The headless smoke test uses `-nullrhi` and works without either a GPU or a display.

## Shared Policy runtime

The reusable pieces are `IAgent`, `ISharedPolicy`, `FSharedNPCBinding`, `USharedPolicyStepper` and the
NNE policy implementations. The manager, pawn adapter, StateTree tasks and embedded steering models
wire those pieces into the Lyra demo; other games can supply their own agents and behavior selection.

```text
NPC StateTree task -> Pawn.DesiredPolicyHead
                            |
                            v
ASharedPolicyNPCManager (owns adapters, one stepper and one policy)
    | sync heads; rebuild bindings when the roster changes
    v
USharedPolicyStepper::Step
    | Observe via USharedPolicyPawnAgent; pass observations and heads
    v
UNNEPerHeadSharedPolicy
    | one NNE batch per active head: Patrol and/or Chase
    | restore actions to original row order
    v
USharedPolicyStepper -> Act on the corresponding USharedPolicyPawnAgent
```

The manager reads the requested heads before each decision. It releases ineligible pawns (such as
bots that died or lost possession), registers eligible replacements, and rebuilds the stepper's bindings
without reloading the policy or its models. The adapter caches each action and applies movement input
every frame. It stops the original Behavior Tree while managing movement; StateTree keeps running.
On release, the adapter clears its Gameplay focus if the controller still has the focal point it set,
and restarts only the tree it stopped if it still belongs to the pawn's current controller. A controller
that has moved on to a respawned pawn is responsible for starting that pawn's tree.

## Testing

Run the checks for every area you touch before opening a PR. Expected results are the current baseline;
a lower number means a test went missing.

| Area | Command (from the repository root unless noted) | Expected |
| --- | --- | --- |
| Native learner + checkpoints | `Tools/ScholaRLToolsNative/build.sh` | `TOTAL: 460 passed, 0 failed` |
| Chase adaptation (plugin learner) | `SEEDS="1 2 3" Tools/ScholaRLToolsNative/run-chase.sh` | `PASS criterion5`; CSVs match `Evidence/chase-adaptation/replay-10k` |
| Scaling | `Tools/ScholaRLToolsNative/run-scaling.sh` (idle machine) | Same shape as `SCALING.md` |
| Adaptive + RLtools in Unreal | `./Examples/NativeLearning/Test-NativeLearning.ps1 -EnginePath <UE_5.8>` | All selected tests pass; the script fails if any registered test is missing |
| Unreal chase adaptation | `... -Filter 'NativeLearning.ChaseAdaptation' -ChaseSeed <1..3>` | Passes on seeds 1–3 (several minutes each) |
| Configuration generator | `./Test/rltools_generation/Run.ps1 -EnginePath <UE_5.8>` | 43 checks pass |
| Chase simulator | `cd Examples/AdaptiveTag && sh Tools/ChaseSim/Build-ChaseSim.sh && sh Tools/ChaseSim/ci-smoke.sh Saved/ChaseSim/chase_sim` | 7 checks pass |
| Tag arena | `cd Examples/AdaptiveTag && ./Test-Learning.ps1 -Mode Native && ./Test-TagArena.ps1` | All checks pass |
| Background + Mass | From `Examples/BackgroundNPCs`: `"$UE_ENGINE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/BackgroundNPCs.uproject" -nullrhi -unattended -nosound "-ExecCmds=Automation RunTests Schola.Inference.Background+Schola.Mass;Quit"` | 43 tests pass |
| CampusCrowd | `cd Examples/CampusCrowd`, then the commands in its [README](Examples/CampusCrowd/README.md#validation-and-packaging) | As documented there |
| Shared Policy (Python) | `cd Prototypes/SharedPolicy && uv sync --locked --python 3.12 && uv run --locked pytest -q` | All pass. These are the two commands `shared-policy-ci.yml` runs |
| Shared Policy (Unreal automation) | [BackgroundNPCs macOS procedure](#shared-policy-unreal-automation-on-macos) | 56 tests pass locally, 11 with known observation tensor warnings |
| Shared Policy (Unreal C/D benchmark matrix) | `Examples/BackgroundNPCs/Scripts/run_cd_isolated_matrix.sh` | 48/48 reports passed correctness in the [benchmark baseline](Prototypes/SharedPolicy/benchmarks/README.md); not the automation test count |
| Upstream Schola | `pytest` (see `pytest.ini`; it builds Unreal, so set `engine_path`) | Upstream baseline |

Write Unreal tests as `IMPLEMENT_SIMPLE_AUTOMATION_TEST` in the module's `Private/Test` folder, named
`Schola.<Area>.<Feature>.<Case>`. `Test-NativeLearning.ps1` discovers expected tests by scanning those
registrations, so a new test is checked automatically. Prefer controlled fakes for policies and clocks
(for example `UAdaptiveDecisionTestPolicy`) over sleeps and real timing.

### Shared Policy Unreal automation on macOS

Use the [macOS prerequisites and gRPC build](Docs/macOS-Setup.md), with `UE_ENGINE_ROOT` pointing
to UE 5.8.4. Close the editor, then run from the repository root:

```bash
cd Examples/BackgroundNPCs
Scripts/prepare.sh &&
"$UE_ENGINE_ROOT/Engine/Build/BatchFiles/Mac/Build.sh" BackgroundNPCsEditor Mac Development \
  -Project="$PWD/BackgroundNPCs.uproject" -NoHotReloadFromIDE -NoUBA -MaxParallelActions=2
```

After `Result: Succeeded`, stay in `Examples/BackgroundNPCs`. Use a fresh report path so a stale
report cannot be mistaken for a new run:

```bash
mkdir -p Saved/Automation
run_dir="$(mktemp -d "$PWD/Saved/Automation/SharedPolicy.XXXXXX")"
"$UE_ENGINE_ROOT/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/BackgroundNPCs.uproject" \
  -nullrhi -unattended -nosound -NoSplash \
  "-ExecCmds=Automation RunTests Schola.Inference.SharedPolicy;Quit" \
  "-TestExit=Automation Test Queue Empty" "-ReportExportPath=$run_dir/report" \
  > "$run_dir/stdout.log" 2>&1
```

Wait for the process to exit; check its exit status and the fresh `$run_dir/report/index.json`.
The full baseline is `succeeded: 45`, `succeededWithWarnings: 11`, `failed: 0`, `notRun: 0`,
`inProcess: 0`, with 56 test entries. Missing reports or fewer entries are not a pass, even with
exit status 0. Check the `tests` entries for names, states and warning details. The known
`LogScholaNNE` warnings come from test fixtures whose input is not named `obs`. On failure,
also check `Saved/Logs/BackgroundNPCs.log` and the captured stdout.

For just the manager and adapter tests, replace the filter in `-ExecCmds` with
`Schola.Inference.SharedPolicy.NPC` and use a fresh report directory. This selects the three tests
`Adapter`, `FocusRelease` and `Manager`, not the 56-test suite. Neither run replaces
a [manual Lyra PIE check](Tools/Lyra/DemoContent/README.md#manual-pie-verification).

## Continuous integration

| Workflow | Runs on | Does |
| --- | --- | --- |
| `.github/workflows/native-learner-ci.yml` | PRs and pushes to `main` touching the learner, RLtools headers or `Tools/ScholaRLToolsNative` | Builds and runs the native learner and checkpoint checks with g++ |
| `.github/workflows/chase-sim-ci.yml` | PRs and pushes to `main` touching `Examples/AdaptiveTag` | Builds `chase_sim` and runs 7 smoke checks |
| `.github/workflows/deploy.yml` | Pushes to `main` touching the plugin (`Source`, `Config`, `Resources`, `Schola.uplugin`, top-level docs, `Tools/Release`); tags `D*` and `v*`; manual dispatch | Packages the plugin with `Tools/Release/package-plugin.sh` and deploys it: `main` replaces the `dev` pre-release (environment `dev`), a tag publishes its release (environment `release`). Caches Git LFS objects; 10-minute timeout |
| `.github/workflows/shared-policy-ci.yml` | PRs and pushes to `main` that change `Prototypes/SharedPolicy/**` or this workflow file | Installs uv with `pipx`, then runs `uv sync --locked --python 3.12` and `uv run --locked pytest -q` for the prototype and architecture benchmark tests. Contents permission is read-only. A newer run on the same ref cancels the older one, and the job stops after 5 minutes |

Course rules that every workflow must follow:

- Every job sets `timeout-minutes` (the test jobs use 5; deploy uses 10 for the first, uncached LFS download).
- Stay within the GitHub Actions minute budget. Trigger on narrow `paths`, and never build Unreal in
  Actions: hosted runners have no engine, and installing one takes longer than any allowed job.
- CI must stay green on `main`. A failing workflow is treated as a broken build, not ignored.

Unreal tests run locally with the scripts above. A C++-only change need not trigger the path-filtered
Shared Policy Python workflow, and a passing Python check does not verify Unreal runtime behavior.
AMD runs its own Unreal CI/CD internally; connecting it to this repository is pending with the partner.

## Extending each NPC type

**Adaptive: a new learner backend.** Subclass `UAdaptiveNPCPolicy`. After the backend is ready, call
`StartSession`. Implement `DispatchDecision` (complete with `CompleteDecision`, synchronously or later on
the game thread), `DispatchExperience`, `ReleaseLearnerBinding` and `OnEpisodeReset`. The base class owns
tickets, expiry, attribution checks and operation history; [adaptive_decision_lifecycle.rst](Docs/Sphinx/guides/adaptive_decision_lifecycle.rst)
specifies the contract. `UAdaptiveStepper` then drives the backend with no changes.

**Adaptive: a new observation/action shape or network.** In a game project, use an RLtools Configuration
Asset and **Generate Project Configuration**, or edit `Config/ScholaRLTools.json`, then rebuild.
`ScholaRLTools.Build.cs` validates the manifest and generates the C++ profile; the generator is covered by
`Test/rltools_generation`. Plugin-wide default profiles are in
`Source/ScholaRLTools/Private/Learning/Generated/RLToolsLearnerProfiles.inl`. For engine-free experiments,
inject profiles with `-DSCHOLA_RLTOOLS_PROJECT_PROFILES` (see `ChaseProfiles.inl`).

**Adaptive: changing the learner.** `RLToolsLearner.cpp` is engine-independent. Run `build.sh` and the
chase test on every change. A checkpoint format change must bump the format version and keep the refusal
tests passing. Upgrading RLtools means replacing `Source/ThirdParty/RLTools` and updating the pinned
revision in `FProfile::Revision`, which checkpoints record.

**Background: a new inference backend.** Subclass `UNPCBackgroundBackendProvider` so each worker gets its
own model context. Extend `NPCRowCodec` for new space types. Keep `MaxPendingRows` and byte limits bounded.

**New NPC type or scheduling style.** Implement `IStepper`. Keep game-thread work bounded, and put
expensive work behind a policy that runs on workers.

### Extending Shared Policy

1. Implement [`IAgent`](Source/Schola/Public/Agent/AgentInterface.h) to describe the observation and action
   spaces in `Define`, collect observations in `Observe`, and handle results in `Act`. Use `FBoxSpace`
   for the float rows consumed by these NNE policies. See the
   [pawn adapter](Source/ScholaNNE/Private/SharedPolicyNPC/SharedPolicyPawnAgent.cpp) for a native example.
2. Select an NNE policy and initialize it before binding agents. For C, populate
   [`UNNEPerHeadSharedPolicy::HeadModels`](Source/ScholaNNE/Public/Policies/NNEPerHeadSharedPolicy.h)
   with one `UNNEModelData` per non-empty `FName`, choose the runtime, and call `Init()`.
   For A, set [`UNNESharedPolicy::ModelData`](Source/ScholaNNE/Public/Policies/NNESharedPolicy.h)
   and call `Init()`; head names are discovered from output names ending in `HeadOutputSuffix`
   (`_actions` by default).
3. Use models with a float32 `[batch, width]` observation input and compatible float32 `[batch, width]`
   outputs (one per head). Every C model must accept the same observation width; an agent must emit a
   finite `FBoxPoint` of that width and accept the `FBoxPoint` width of any head it can use. Choose a
   batch dimension and limit that can accommodate the workload; oversize groups are rejected, not split.
4. Call [`USharedPolicyStepper::Init`](Source/ScholaInferenceUtils/Public/Steppers/SharedPolicyStepper.h)
   with an ordered `TArray<FSharedNPCBinding>` and a `TScriptInterface<ISharedPolicy>` backed by a
   native implementation. This is a dedicated stepper, not an `IStepper` implementation. Empty
   rosters, invalid agents, duplicate agents and missing or unknown heads
   are rejected. A failed initialization outside `Step()` clears the previous bindings.
5. On the game thread, call `UpdateAgentHead` with a bound `TScriptInterface<IAgent>` and the new
   `FName` between decisions. Unknown heads, unbound agents, off-thread calls and updates during
   `Step()` return `false` without changing bindings. Keep the stepper and its agents on the game thread;
   initialize the NNE policy there and use each policy instance from only one thread at a time.
6. Call `Step()` on the desired cadence. It gathers observations, calls
   [`ISharedPolicy::BatchedThinkWithHeads`](Source/ScholaInferenceUtils/Public/Policies/SharedPolicyInterface.h),
   then routes each successful action to the original agent's `Act`. A custom policy must implement
   `GetRegisteredHeads`, accept parallel observation/head arrays, and return one action per row in
   input order. On failure it must return `false` and leave `OutActions` unchanged; a failed batch or
   mismatched action count is not dispatched. Decide how your agents handle a missing action; the Lyra
   adapter clears its movement cache before each decision.
7. Test mixed head batches, a runtime head change, invalid inputs, and row-to-agent routing. Start with
   the [C routing fixture](Examples/BackgroundNPCs/Source/BackgroundNPCs/SharedPolicyPerHeadPolicyTest.cpp)
   and [stepper tests](Source/ScholaInferenceUtils/Private/Test/Steppers/SharedPolicyStepperTest.cpp).
   For a new policy architecture, add the benchmark correctness oracle before comparing performance.

#### Lyra model contract and regeneration

The demo expects a dynamic-batch float32 input `obs` shaped `[batch, 4]`:
`[PatrolX, PatrolY, ChaseX, ChaseY]` (scaled 2D world offsets toward each target). Its float32 output
`action` is `[batch, 2]`: `[MoveX, MoveY]` in world space. Keep the names, types, dynamic batch support,
widths and meaning compatible when replacing these models, or update the adapter and its tests
together. `InitializePolicy` registers the embedded model data as `expert_0` (Patrol) and `expert_1` (Chase)
with the default manager settings.

The [generator](Tools/Lyra/generate_shared_policy_npc_models.py) uses `onnx` and prints the header to
stdout. From the repository root, use [`uv`](https://docs.astral.sh/uv/) with the verified `onnx` version
and compare before overwriting anything (`cmp` exits 0 for byte-identical output):

```bash
generated="$(mktemp)"
uv run --no-project --with onnx==1.20.0 python Tools/Lyra/generate_shared_policy_npc_models.py \
  > "$generated" &&
  cmp "$generated" Source/ScholaNNE/Private/SharedPolicyNPC/SharedPolicyNPCModels.h
```

For an intentional model change, update the generator or supply compatible `UNNEModelData` as above.
If keeping the demo's embedded models, regenerate `SharedPolicyNPCModels.h` intentionally, then rebuild
and run the automation suite. The checked-in demo models are deterministic, not trained policies.

## Conventions

- **Branches:** `main` is the integration branch. Work on `feature/…`, `fix/…`, `docs/…`, `ci/…` or
  `test/…` branches and merge through pull requests.
- **Reviews:** every PR needs an approving review from another team member before merge, and its checks
  must pass. Untested Unreal code says so in the PR, with reviewer test steps.
- **Commits:** [Conventional Commits](https://www.conventionalcommits.org/) with a scope, e.g.
  `feat(adaptive): …`, `fix(background): …`, `docs: …`.
- **Code:** follow the surrounding Unreal style (`F`/`U`/`I` prefixes, PascalCase). Game-thread APIs
  `check(IsInGameThread())`. Workers never touch UObjects.
- **Evidence:** a claimed result links to a reproducible command and its raw output, committed under the
  feature's `Evidence/` folder, with no machine-specific paths. Pass criteria are fixed before a run and
  are never loosened afterwards.
- **Docs:** user-facing changes update the README workflow and the matching Sphinx guide in the same PR.

## Releases

For an approved course release, tag the selected, merged `main` commit with its deliverable tag
(`D` followed by the deliverable number). The same workflow handles version tags starting with `v`
followed by a digit. To make a release:

1. Merge all PRs for the deliverable and confirm CI is green on `main`. Check the package's
   `BUILD-INFO.txt` if using the `dev` pre-release to validate the selected commit.
2. Run the local Unreal test scripts for the features in the release, and record the results in the PR or
   the deliverable folder.
3. Run `git tag "$tag" "$commit" && git push origin "$tag"` with the approved tag and commit.
   The deploy workflow creates the release with generated notes and attaches `Schola-<tag>.zip`.
   Add a summary and links to the corresponding deliverable. The plugin ZIP excludes the example
   hosts and Lyra demo resources; link to the tagged source checkout for those.

To check a package locally before tagging, run `Tools/Release/package-plugin.sh test` after `git lfs pull`;
it prints the zip path and file count, or a `FAIL` line for each problem.
If a deploy fails, rerun it from the Actions tab (**deploy → Run workflow** on `main`, or re-run the tag's
run). Never move a submitted tag; tag a new commit instead.

Build CampusCrowd from the tagged checkout inside the [devcontainer](README.md#docker-devcontainer).
Run the [package smoke test](Examples/CampusCrowd/README.md#validation-and-packaging) and attach an
archive of the entire `Saved/Package/Linux/` directory to the GitHub release. For the other examples,
follow their packaging scripts. Generated packages go on the release rather than in the repository.

## Open work

In priority order for each feature.

**Adaptive**
1. Compile and run `UAdaptiveStepper` and `NativeLearning.ChaseAdaptation` on Windows UE 5.8.4
   (seeds 1–3), and fix whatever fails.
2. Define a post-recovery stability criterion for the chase test, then tune the replay size and learning
   rate against it with `run-chase.sh` (`--replay`, `--learning-rate`, `SEEDS=…`).
3. Collect observations, actions and rewards automatically through the Schola coordinator, so games do
   not hand-write `IAdaptiveAgent`.
4. Package the adaptive host as a separate project, and run `Schola.RLTools.Checkpoint.*` on Windows.
5. Move the tag arena from its example-owned learner to `URLToolsNPCPolicy` and UE 5.8.

**Background**
1. Validate BackgroundNPCs and CampusCrowd on Windows.
2. Run with a trained policy and measure scaling with more workers and larger crowds.
3. Resolve the Actor-adapter pool growth noted in D2.

**Shared Policy**

Architecture C is integrated and verified in Lyra Standalone PIE with deterministic demo models.
Handoff follow-up: repeat setup on an independent clean machine and verify a packaged Lyra build.
For applications that need them, future extensions include trained policies, model storage and
steady-state memory evaluation, perception-driven behavior selection, and navigation.

**Event**
1. Review and merge `feature/event`.
2. Add configurable gameplay event subscription and unsubscription.
