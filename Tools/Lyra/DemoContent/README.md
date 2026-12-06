# Lyra StateTree NPC Demo

This demo adds a StateTree to Lyra's bots. Start the Shared Policy manager to move the bots with
Architecture C inference. While the manager controls a bot, its original Behavior Tree is temporarily
stopped; StateTree continues to select its requested head.

## What's Included

The four demo assets are in this repository under `Tools/Lyra/DemoContent/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/`:

- `BP_AMD_LyraBot`: A child of Lyra's `B_Hero_ShooterMannequin` with a StateTree Component that runs `ST_AMD_LyraBot`. It has two variables: `bShouldChase`, which a looping timer toggles about every 3 seconds, and `DesiredPolicyHead`, the Name of the policy head the bot requests.
- `ST_AMD_LyraBot`: Patrol and Chase states, with On Tick transitions that follow `bShouldChase` in both directions.
- `STT_AMD_LogPatrol` and `STT_AMD_LogChase`: Blueprint tasks that run when their state is entered. Each sets `DesiredPolicyHead`, to `expert_0` for Patrol and `expert_1` for Chase, and logs the entry.

The [manager](../../../Source/ScholaNNE/Private/SharedPolicyNPC/SharedPolicyNPCManager.cpp) and
[pawn adapter](../../../Source/ScholaNNE/Private/SharedPolicyNPC/SharedPolicyPawnAgent.cpp) live in
`ScholaNNE`, outside these assets. See the [developer guide](../../../DEVELOPMENT.md#extending-shared-policy)
for extension and [model regeneration](../../../DEVELOPMENT.md#lyra-model-contract-and-regeneration).

## Setup

1. Build Lyra with Schola as described in [Lyra Integration](../../../Docs/Lyra-Integration.md).
2. With Lyra Editor closed, copy `BP_AMD_LyraBot.uasset`, `ST_AMD_LyraBot.uasset`,
   `STT_AMD_LogPatrol.uasset`, and `STT_AMD_LogChase.uasset` from
   [`Tools/Lyra/DemoContent/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/`](Plugins/GameFeatures/ShooterCore/Content/Game/AMD/)
   into `<Lyra project>/Plugins/GameFeatures/ShooterCore/Content/Game/AMD/`. Create `AMD` if needed.
3. Open Lyra. In the Content Browser, enable **Show Plugin Content** in **Settings** and search
   ShooterCore content for `HeroData_ShooterGame`. Open the asset and note the current **Pawn Class**.
   Temporarily set it to `BP_AMD_LyraBot` and save.
4. In **Edit > Plugins**, confirm that `NNERuntimeORT` is enabled. Restart the editor if prompted.
5. Open `L_ShooterGym`. In the Play menu select **Net Mode > Play Standalone**, then start PIE.
   Check the Output Log for `BP_AMD_LyraBot` and the StateTree entries below.

After testing, stop the manager and exit PIE. Restore the recorded Pawn Class in `HeroData_ShooterGame`
and save it again; the temporary change affects both players and bots.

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
- On Stop or roster removal, the adapter releases movement and clears the controller's Gameplay focus
  only if it still matches the focal point the adapter set. It restarts the tree it stopped only if
  that tree still belongs to the pawn's current controller. A respawned pawn gets its tree through
  Lyra's normal possession flow; the manager stops that tree again when it takes control.

To run it:

1. In the running Standalone PIE session, press the backtick key (`` ` ``) to open the console.
   Run `Schola.SharedPolicyNPC.Start`.
2. Filter the Output Log by `LogScholaSharedPolicyNPC`. Look for `Runtime=NNERuntimeORTCpu` and
   `PolicyInit=Success`, followed by `Stepper Init` with `Result=Success` and a nonzero agent count.
   The step lines report head counts, `ModelCalls`, and `ActionsApplied`.
3. Run `Schola.SharedPolicyNPC.Stop` and look for `Stopped | Released … NPCs.`

### Troubleshooting

| Symptom | What to check |
| --- | --- |
| Start command unavailable | Confirm the rebuilt Schola plugin is enabled and `ScholaNNE` loaded. Run the command from a live PIE game console; a call without a game world is rejected. |
| No eligible NPCs registered | `Stepper \| No eligible AI NPCs yet; waiting.` means no valid non-player pawn with an AI controller and a `DesiredPolicyHead` **Name** property was found. Wait for bots to spawn, then check the Pawn Class and possession. |
| Policy initialization failed | Check `LogScholaSharedPolicyNPC` and `LogScholaNNE` for configuration, model, or runtime errors. The manager disables ticking on initialization failure; fix the cause, then use Stop before retrying Start. |
| NPCs do not switch heads | Check for `AMD ENTER PATROL`/`AMD ENTER CHASE` per bot. The tasks must set `DesiredPolicyHead` to `expert_0` or `expert_1`; an unrecognized name falls back to Patrol. |
| NPCs do not move | Check the roster, `Stepper Init`, and `ActionsApplied`. A bot that receives no action has no cached movement for that decision; a zero offset can also mean it is at its target or has no chase target. |
| Bots use the wrong Pawn Class | In ShooterCore, check the saved `HeroData_ShooterGame` asset is set to `BP_AMD_LyraBot`, then restart the PIE session. The manager skips the player even though it uses the same class. |
| Required NNE runtime unavailable | Enable `NNERuntimeORT` in **Edit > Plugins**, restart if prompted, and check that initialization reports `NNERuntimeORTCpu`. |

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

The latest controller focus cleanup passed the local `Schola.Inference.SharedPolicy.NPC` automation
tests in [BackgroundNPCs](../../../DEVELOPMENT.md#shared-policy-unreal-automation-on-macos) but has
not been re-verified in PIE. For that regression check, repeat a bot death/respawn while the manager
owns movement, then Stop with live bots. Confirm replacement bots move and released bots resume
their normal Behavior Trees without retaining the shared policy's steering focus.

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
