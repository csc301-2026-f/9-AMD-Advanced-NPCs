# Lyra + Schola integration (macOS, Unreal Engine 5.8.4)

Build Epic's Lyra Starter Game with Schola on Apple Silicon, then follow the
[Lyra demo guide](../Tools/Lyra/DemoContent/README.md) to run Shared Policy inference. For the general
macOS toolchain and gRPC dependencies, see [macOS setup](macOS-Setup.md).

## Status

- `LyraEditor` built successfully on macOS ARM64 with Unreal Engine 5.8.4. The build used the
  merged Schola pointer fixes and the local Lyra `CommonUser` compatibility changes below. The
  completed [Shared Policy integration (PR #92)](https://github.com/csc301-2026-f/9-AMD-Advanced-NPCs/pull/92)
  also built successfully using `Tools/Lyra/build_mac.sh` on that existing setup.
- The [gameplay demo](../Tools/Lyra/DemoContent/README.md#manual-pie-verification) was manually verified
  in Standalone PIE. The later controller focus cleanup passed automation but has not been re-verified in PIE.
- The setup script was exercised against stand-in engine and project directories, and the build
  script verified the existing local setup before building. **An independent end-to-end setup and
  build from a clean machine has not been verified.**

## Schola compatibility fixes

[PR #56](https://github.com/csc301-2026-f/9-AMD-Advanced-NPCs/pull/56) changes the `Connector` member in
two Schola headers from a raw `UObject` pointer to `TObjectPtr`:

- `Source/ScholaTraining/Public/TrainingUtils/GymConnectorManager.h`
- `Source/ScholaImitation/Public/ImitationUtils/ImitationConnectorManager.h`

The Lyra build needs this change. PR #56 is merged into `main` (merge commit `27cc0db`), so a checkout of `main` contains it. A branch created before that merge needs to be updated from `main`. `setup_mac.sh` checks that both headers contain the fix and refuses to continue otherwise.

`--allow-unfixed-schola` overrides the check. Use it only to inspect the rest of the setup; the Lyra build is expected to fail without the fix.

## What the CommonUser patch changes

[`Tools/Lyra/patches/commonuser-ue58-mac.patch`](../Tools/Lyra/patches/commonuser-ue58-mac.patch) is
a unified diff applied from the Lyra project root with `-p1`. It contains only these changes to
Lyra's `Plugins/CommonUser/Source/CommonUser/Private`:

| File | Change |
| --- | --- |
| `CommonUserBasicPresence.cpp` | Remove the four `break;` statements after a `return` in `SessionStateToBackendKey`. |
| `CommonSessionSubsystem.cpp` | In `HandleQuickPlaySearchFinished`, replace the loop that returns on its first iteration with `JoinSession(..., SearchSettings->SearchRequest->Results[0])`. The existing `ResultCount > 0` guard stays. |
| `CommonSessionSubsystem.cpp` | In `OnFindSessionsComplete`, remove the unreachable `if (0)` fake-session test block. |

Clang rejects this unreachable code when Lyra is built against UE 5.8 on macOS. The patch was generated
from the locally modified Lyra files. Epic's pristine 5.8.4 sources were not available when it was
written, so the unpatched side was reconstructed by reversing the three fixes. The reconstructed
lines are byte-identical to Epic's published Lyra 5.5.4 sources. If your copy does not match the patch,
setup stops before making changes; see [Troubleshooting](#troubleshooting).

## Requirements

- An Apple Silicon Mac and a native arm64 shell. A shell running under Rosetta is rejected.
- Unreal Engine 5.8.4 from Epic, the verified version. Setup rejects other major/minor versions and
  warns about other 5.8 patch versions. `--ue-root` (or `UE_ENGINE_ROOT`) is the directory containing `Engine/Build`.
- **Lyra Starter Game** for UE 5.8 from Epic. Use the Epic Games Launcher and Fab library to obtain the
  sample and create a project containing `LyraStarterGame.uproject`. Keep it outside this repository
  so `Plugins/Schola` cannot recurse into it. This checkout provides the integration code, compatibility
  patch and four project-created demo assets, not Epic's original Lyra source or content.
- Xcode with the command-line tools and the Metal toolchain (`xcodebuild -downloadComponent MetalToolchain`).
- Git, CMake, and Ninja or Make for the one-time gRPC build, as in [macOS-Setup.md](macOS-Setup.md#requirements).
- A Schola source checkout containing the merged pointer fixes and Shared Policy integration. Use
  the repository checkout, not the plugin ZIP, for these scripts and demo assets.

The scripts take paths from flags or environment variables. Nothing is hardcoded:

```bash
export LYRA_PROJECT_DIR=/path/to/LyraStarterGame
export UE_ENGINE_ROOT=/path/to/UE_5.8
```

A flag always wins over the matching variable.

## Install

From the root of this repository:

```bash
# 1. Preview the setup, including a gRPC build if needed. Nothing is changed.
Tools/Lyra/setup_mac.sh --check-only --build-deps

# 2. Prepare Lyra and build gRPC/protobuf if the archives are missing or unusable.
Tools/Lyra/setup_mac.sh --build-deps
```

Setup first runs every check and changes nothing if any of them fails. Then it:

1. Creates `<Lyra>/Plugins/Schola` as a symlink to this checkout, if that path does not exist.
2. Applies the `CommonUser` patch to the files that are not patched yet.

Setup does not rebuild gRPC when usable archives are present. The check requires headers and the core
gRPC and protobuf archives for ARM64 and macOS 14.0. With `--build-deps`, setup runs
[`Resources/Build/mac_dependencies.sh`](../Resources/Build/mac_dependencies.sh) if needed. Without
`--build-deps`, missing or unusable archives are an error.

### Safety behavior

| Situation | Behavior |
| --- | --- |
| `Plugins/Schola` is absent | Symlink to this checkout is created. |
| `Plugins/Schola` already links to this checkout | Nothing to do. |
| `Plugins/Schola` is a symlink elsewhere or dangling | Refused. `--replace-schola-link` removes only the symlink and creates the new one. |
| `Plugins/Schola` is a real directory or file | Refused. Setup never modifies it; move it aside yourself. |
| Patch not applied, sources match | Applied to the unpatched files, then verified. If anything fails, the files are restored. |
| Patch already applied | Detected and skipped, so repeated runs change nothing. |
| One file patched, the other not | Only the unpatched file is changed. |
| Sources modified or from another Lyra version | Reported as incompatible. Nothing is changed. Matching is strict, with no fuzz and no whitespace tolerance. |

`--no-patch` skips the patch. `--revert-patch` reverses it when both files are in the cleanly patched state.

The symlink target is an absolute path to your checkout, so it is specific to your machine. Do not commit it or copy it to another machine.

## Build

```bash
Tools/Lyra/build_mac.sh
```

The script first runs `setup_mac.sh --verify`, which fails if `Plugins/Schola` is not linked, the patch is not applied, or the gRPC archives are missing. Then it runs:

```bash
"$UE_ENGINE_ROOT/Engine/Build/BatchFiles/Mac/Build.sh" LyraEditor Mac Development \
    -Project="$LYRA_PROJECT_DIR/LyraStarterGame.uproject" \
    -NoHotReloadFromIDE -NoUBA -MaxParallelActions=2
```

`-NoUBA` matches [macOS-Setup.md](macOS-Setup.md#build). The parallel-action limit defaults to 2 so Macs with limited memory do not run out of RAM during the many large Lyra and Unreal translation units. Change it with `--max-parallel-actions N` or `LYRA_MAX_PARALLEL_ACTIONS=N`. Try 1 if the build is killed for memory, and raise it only if you have headroom. Extra arguments after `--` go to UnrealBuildTool unchanged.

To see the exact command without building:

```bash
Tools/Lyra/build_mac.sh --dry-run
```

Open the editor after the build:

```bash
open "$UE_ENGINE_ROOT/Engine/Binaries/Mac/UnrealEditor.app" --args "$LYRA_PROJECT_DIR/LyraStarterGame.uproject"
```

## Validate

Cheap checks, in order of cost:

1. `Tools/Lyra/setup_mac.sh --verify` exits 0 and prints `Verified`. This confirms the engine version, the PR #56 fixes, the gRPC archives, the `Plugins/Schola` link and the patch state.
2. `Tools/Lyra/build_mac.sh --dry-run` prints the build command with `-NoHotReloadFromIDE -NoUBA -MaxParallelActions=N`.
3. The full build finishes with `Result: Succeeded`.
4. The editor starts, Schola appears in Edit > Plugins, and the log shows the Schola modules loading without errors.

Steps 1–2 check preparation, and steps 3–4 check that the editor builds and loads Schola. To validate
gameplay and inference, follow the [Lyra demo guide](../Tools/Lyra/DemoContent/README.md).

To check a patch result by hand, compare the files with the expectations in the table above: no `break;` after the `return` statements in `SessionStateToBackendKey`, a single `JoinSession(... Results[0])` call in `HandleQuickPlaySearchFinished`, and no `if (0)` in `CommonSessionSubsystem.cpp`.

## Reproduce on your own machine

Start with [Requirements](#requirements) and set `LYRA_PROJECT_DIR` and `UE_ENGINE_ROOT`. Follow
[Install](#install), [Build](#build), and [Validate](#validate) in order, then run the
[demo](../Tools/Lyra/DemoContent/README.md). Repeat install and build after pulling Schola changes.
Setup is safe to re-run. Include the Lyra version and any local `CommonUser` edits when reporting a failed patch.

## Troubleshooting

| Symptom | Cause and fix |
| --- | --- |
| `PR #56 ... is not in this checkout` | The two connector headers still use raw pointers, so your branch predates PR #56. Update it from `main`. |
| `Mac gRPC archives are missing or unusable` | Run `Resources/Build/mac_dependencies.sh`, or setup with `--build-deps`. A `libz.a` built for a macOS newer than 14.0 is rejected because the engine links for 14.0. |
| `Plugins/Schola already exists and is not a symlink` | Setup will not touch real files. Move that directory aside, for example to `Schola.old`, and run setup again. |
| `Plugins/Schola is a symlink to ..., not to this checkout` | It points to another checkout. Use `--replace-schola-link` if you want to repoint it. |
| `... does not match the expected UE 5.8.4 Lyra source` | The file was edited, or your Lyra is not 5.8.4. Setup changed nothing. Compare your `CommonUser` files with the fixes in the patch and apply them by hand, or restore pristine files and rerun. Do not force the patch. |
| Clang: `'break' will never be executed`, or a warning that the loop runs at most once | The `CommonUser` patch is not applied. Run setup. |
| Build killed or machine freezing | Lower `--max-parallel-actions`, close other apps. |
| `Missing gRPC headers` from `gRPC.Build.cs` | The Mac archives are missing in the checkout that `Plugins/Schola` links to. Run the dependency script there. |
| Metal shader errors during the first build | Run `xcodebuild -downloadComponent MetalToolchain`. |
| `This shell reports x86_64` | Open a native arm64 terminal. |
| `The Lyra project ... is inside this Schola checkout` | Move Lyra outside the repository. |

## Files

- `Tools/Lyra/setup_mac.sh`: checks, links `Plugins/Schola`, applies the patch. Run with `--help` for all options.
- `Tools/Lyra/build_mac.sh`: verifies the setup and builds `LyraEditor Mac Development`.
- `Tools/Lyra/patches/commonuser-ue58-mac.patch`: the Lyra `CommonUser` compatibility fixes.
- `Tools/Lyra/DemoContent/`: the StateTree and Shared Policy NPC demo assets. Its [README](../Tools/Lyra/DemoContent/README.md) covers setup, the Shared Policy manager, verification, and limitations.
