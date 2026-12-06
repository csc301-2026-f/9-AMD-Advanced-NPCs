# Lyra StateTree NPC Demo

This demo adds a StateTree to Lyra's bots. Optionally, a Schola shared policy then moves the bots with Architecture C inference. While the shared policy controls a bot, the bot's original Behavior Tree is stopped. It is restarted when the policy releases the bot.

## What's Included

The four demo assets are in this repository under `Tools/Lyra/DemoContent/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/`:

- `BP_AMD_LyraBot`: A child of Lyra's `B_Hero_ShooterMannequin` with a StateTree Component that runs `ST_AMD_LyraBot`. It has two variables: `bShouldChase`, which a looping timer toggles about every 3 seconds, and `DesiredPolicyHead`, the Name of the policy head the bot requests.
- `ST_AMD_LyraBot`: Patrol and Chase states, with On Tick transitions that follow `bShouldChase` in both directions.
- `STT_AMD_LogPatrol` and `STT_AMD_LogChase`: Blueprint tasks that run when their state is entered. Each sets `DesiredPolicyHead`, to `expert_0` for Patrol and `expert_1` for Chase, and logs the entry.

The shared policy code is not in these assets. It is in Schola's `ScholaNNE` module, in the `SharedPolicyNPC` folders, and `Tools/Lyra/generate_shared_policy_npc_models.py` generates its models.

## Setup

1. Build Lyra with Schola as described in [Lyra Integration](../../../Docs/Lyra-Integration.md).
2. Copy the four .uasset files (BP_AMD_LyraBot, ST_AMD_LyraBot, STT_AMD_LogPatrol, and STT_AMD_LogChase) from `Tools/Lyra/DemoContent/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/` in this repository to `LyraStarterGame/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/` in your Lyra project. Create the AMD folder if needed.
3. Open `HeroData_ShooterGame` in ShooterCore.
4. Temporarily change its Pawn Class to `BP_AMD_LyraBot`.
5. Open `L_ShooterGym` and press Play.
6. Check the Output Log for `BP_AMD_LyraBot`.

Restore the original Pawn Class after testing, since this change affects both players and bots.

## StateTree Verification

Tested in `L_ShooterGym` on macOS ARM64 with Unreal Engine 5.8.4:

- Multiple `BP_AMD_LyraBot` instances started their StateTrees, for example `[BP_AMD_LyraBot_C_0] Running`.
- `bShouldChase` toggled about every 3 seconds, and the tasks logged alternating `AMD ENTER PATROL` and `AMD ENTER CHASE` events.
- Each event names its bot, for example `BP_AMD_LyraBot_C_1| AMD ENTER PATROL | Head=expert_0`. Different bots were in different states at the same time.

## Shared Policy Inference

`ASharedPolicyNPCManager` moves the bots with one Architecture C shared policy. It uses the heads that the StateTree tasks write to `DesiredPolicyHead` and needs no Blueprint or StateTree changes.

- Every pawn that is possessed by an `AAIController` and has a Name variable called `DesiredPolicyHead` gets its own `USharedPolicyPawnAgent`. Player-controlled pawns are skipped, including the player's `BP_AMD_LyraBot`.
- One `UNNEPerHeadSharedPolicy` holds two separate ONNX models: `expert_0` runs `SelectPatrol` and `expert_1` runs `SelectChase`. One `USharedPolicyStepper` steps all bots every 0.2 seconds, with one model call per head in use.
- Before each step, the manager calls `UpdateAgentHead` for bots whose `DesiredPolicyHead` changed. When bots die and respawn, it releases the dead bots, registers the respawned ones, and reinitializes the stepper's bindings. The policy and its models are kept.
- Observation `obs`, float[batch, 4]: `[PatrolX, PatrolY, ChaseX, ChaseY]`. Each pair is the 2D world offset from the bot to a target, divided by 100 cm and clamped to length 1. The patrol target alternates between the bot's location when the manager registered it and a point 600 cm ahead along its facing at that moment. The chase target is player 0's pawn.
- Action `action`, float[batch, 2]: `[MoveX, MoveY]` in world space, clamped to [-1, 1]. It is applied every frame with `AddMovementInput`, and the bot turns to face its movement direction.
- `SelectPatrol` returns the patrol pair and `SelectChase` returns the chase pair.
- While the manager controls a bot, the bot's original Behavior Tree is stopped so that only the policy moves the bot. StateTree keeps running. The manager releases a bot on Stop or when the bot leaves the roster: it clears the focus it set on the controller and restarts the Behavior Tree if the same controller still possesses the bot. Lyra's bot controller restarts its own Behavior Tree when it possesses a respawned pawn, and the manager stops it again when it registers that pawn.

To run it:

1. Complete the setup above, so that `HeroData_ShooterGame` uses `BP_AMD_LyraBot`.
2. Open `L_ShooterGym` and press Play in the default Standalone net mode.
3. Press the backtick key (`` ` ``) to open the console, then run `Schola.SharedPolicyNPC.Start`.
4. Filter the Output Log by `LogScholaSharedPolicyNPC`.
5. Run `Schola.SharedPolicyNPC.Stop` to give the bots back to their Behavior Trees.

### Manual PIE Verification

Verified manually in Standalone PIE sessions of `L_ShooterGym` on macOS ARM64 with Unreal Engine 5.8.4:

- The policy initialized on `NNERuntimeORTCpu` and controlled three bots, whose Behavior Trees were stopped.
- Each bot switched heads independently as its StateTree changed state, moved visibly, and received its own action.
- With three bots, a step made one model call when all bots used the same head and two calls when both heads were in use.
- Bots died and respawned four times in one session. Each time, the dead bot was removed, the respawned pawn was registered, and the stepper was reinitialized successfully.
- `Schola.SharedPolicyNPC.Stop` released all three bots, and their original Behavior Trees resumed.
- The runtime log had no Schola or NNE errors or warnings and no assertion failures.

Excerpt from the log of the session with the respawns and the Stop:

    Init | Heads: expert_0=SelectPatrol (action = patrol offset), expert_1=SelectChase (action = chase offset) | Runtime=NNERuntimeORTCpu | ObservationWidth=4 | PolicyInit=Success
    Roster | Agents=3 | Added=[BP_AMD_LyraBot_C_1, BP_AMD_LyraBot_C_3, BP_AMD_LyraBot_C_6] | Removed=[]
    Stepper Init | Agents=3 | expert_0=3 | expert_1=0 | Result=Success
    NPC=BP_AMD_LyraBot_C_1 | Controller=B_AI_Controller_LyraShooter_C_0 | BehaviorTree=Stopped | Movement=SharedPolicy
    ...
    Step=1 | Agents=3 | expert_0=3 | expert_1=0 | ModelCalls=1 | ActionsApplied=3
    ...
    NPC=BP_AMD_LyraBot_C_1 | Head expert_0 -> expert_1 | Update=Success
    NPC=BP_AMD_LyraBot_C_3 | Head expert_0 -> expert_1 | Update=Success
    Step=2 | Agents=3 | expert_0=1 | expert_1=2 | ModelCalls=2 | ActionsApplied=3
    ...
    Roster | Agents=3 | Added=[BP_AMD_LyraBot_C_8] | Removed=[BP_AMD_LyraBot_C_3]
    Stepper Init | Agents=3 | expert_0=3 | expert_1=0 | Result=Success
    NPC=BP_AMD_LyraBot_C_8 | Controller=B_AI_Controller_LyraShooter_C_2 | BehaviorTree=Stopped | Movement=SharedPolicy
    ...
    Stopped | Released 3 NPCs.

The release-time focus cleanup was added after this session. It is covered by the `Schola.Inference.SharedPolicy.NPC` automation tests, which run in the `BackgroundNPCs` example project.

### Limitations

- This is a local, single-player demonstration in a Standalone PIE session. Networked gameplay is not supported or verified.
- The StateTree changes state on a timer that toggles `bShouldChase`, not on perception, so the head a bot requests does not depend on what it sees.
- Architecture C here runs two separate ONNX models, one per head. There is no physically shared neural network backbone.
- The models are deterministic and untrained, not trained reinforcement learning policies.
- Each step makes one inference call per active head.
- Bots steer in straight lines, without navigation or obstacle avoidance.
- Managed bots do not shoot, because their Behavior Trees are stopped.
- Packaged builds have not been verified. The manager has only run in editor sessions: automation tests, a headless `-game` session, and PIE.
- No latency or memory measurements were taken, and this demo makes no claim of a latency or memory improvement.
- Inference needs the `NNERuntimeORT` plugin. Lyra gets it because the engine's `NNEDenoiser` plugin, enabled by default, depends on it. If the log shows `PolicyInit=Failed`, enable `NNERuntimeORT` under Edit > Plugins.

## Next Steps

- Replace the deterministic models with trained policies.
- Test the manager in a packaged build.
