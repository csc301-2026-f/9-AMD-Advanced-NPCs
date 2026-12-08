# Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
# Trains one upstream Schola example on one backend with one seed, headless, at a fixed 60 Hz timestep.
#   RLtools: in-engine learner through URLToolsGymConnector.
#   Random:  no learning, uniform random actions (the no-learning baseline and speed ceiling).
#   SB3:     the stock gRPC connector + Schola's Python SB3 trainer (matched hyperparameters).
# Output: Saved/Benchmarks/<Game>/<Backend>/seed<Seed>.csv (+ .log)
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Basic', 'Ball3D', 'Maze', 'Tag')][string]$Game,
    [Parameter(Mandatory)][ValidateSet('RLtools', 'Random', 'SB3')][string]$Backend,
    [int]$Seed = 1,
    [int]$Steps = 0,
    [string]$EnginePath,
    [string[]]$ExtraArgs = @(),
    # Demo mode: render in a 1280x720 window instead of headless. Still uses the fixed 60 fps timestep, so the
    # game runs as fast as it can render (time-lapse), which makes learning visible within a few minutes.
    [switch]$Watch,
    # Override the game's default map, e.g. /Game/Examples/MazeSolver/Maps/MazeSolverVecTrain (16 mazes, one learner).
    [string]$Map
)
$ErrorActionPreference = 'Stop'

if (!$EnginePath) {
    $install = Get-ItemProperty 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.8' -ErrorAction SilentlyContinue
    if ($install) { $EnginePath = $install.InstalledDirectory }
}
if (!$EnginePath) {
    $launcher = Join-Path $env:ProgramData 'Epic/UnrealEngineLauncher/LauncherInstalled.dat'
    if (Test-Path $launcher) {
        $EnginePath = ((Get-Content $launcher -Raw | ConvertFrom-Json).InstallationList |
            Where-Object { $_.AppName -eq 'UE_5.8' } | Select-Object -First 1).InstallLocation
    }
}
if (!$EnginePath) { throw 'Pass -EnginePath with the Unreal Engine 5.8 installation directory.' }

# Per-game map, RLtools profile(s), default step budget and SB3 algorithm (see Docs/benchmark-plan.md section 4).
$games = @{
    Basic  = @{ Map = '/Game/Examples/Basic/Maps/BasicTrain';           Profile = 'ppo/project/basic-ppo';  LearningStarts = 0; Steps = 50000;   Algo = 'PPO' }
    Ball3D = @{ Map = '/Game/Examples/3DBall/Maps/3DBallTrain';         Profile = 'sac/project/ball3d-sac'; LearningStarts = 256; Steps = 300000;  Algo = 'SAC' }
    Maze   = @{ Map = '/Game/Examples/MazeSolver/Maps/MazeSolverTrain'; Profile = 'ppo/project/maze-ppo';   LearningStarts = 0; Steps = 500000;  Algo = 'PPO' }
    Tag    = @{ Map = '/Game/Examples/Tag/Maps/TagTrain';               Profile = 'Runner=ppo/project/tag-runner-ppo,Tagger=ppo/project/tag-tagger-ppo'; LearningStarts = 0; Steps = 1000000; Algo = 'PPO' }
}
$g = $games[$Game]
if ($Steps -le 0) { $Steps = $g.Steps }

$project = Join-Path $PSScriptRoot 'ScholaBenchmarks.uproject'
$outDir = Join-Path $PSScriptRoot "Saved/Benchmarks/$Game/$Backend"
New-Item -ItemType Directory -Force $outDir | Out-Null
$csv = Join-Path $outDir "seed$Seed.csv"
$log = Join-Path $outDir "seed$Seed.log"

# Fixed 60 Hz game clock, uncapped wall clock, no rendering (the partner's "lock fps" setup).
$common = @($project, $(if ($Map) { $Map } else { $g.Map }), '-game', '-nullrhi', '-nosound', '-unattended', '-benchmark', '-fixedtimestep', '-fps=60', "-abslog=$log")
if ($Watch) { $common = @($common | Where-Object { $_ -ne '-nullrhi' }) + @('-windowed', '-ResX=1280', '-ResY=720') }
$editor = Join-Path $EnginePath 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
if ($Watch) { $editor = Join-Path $EnginePath 'Engine/Binaries/Win64/UnrealEditor.exe' } # -Cmd has no window

switch ($Backend) {
    'RLtools' {
        $args = $common + @('-ScholaGymConnector=RLToolsGymConnector', "-RLToolsProfile=$($g.Profile)", "-RLToolsSeed=$Seed",
            '-RLToolsPPOEpochs=10', "-RLToolsLearningStarts=$($g.LearningStarts)", "-BenchmarkMaxSteps=$Steps", "-BenchmarkCsv=$csv") + $ExtraArgs
        & $editor @args | Out-Null
    }
    'Random' {
        $args = $common + @('-ScholaGymConnector=RLToolsGymConnector', '-RLToolsRandom', "-RLToolsSeed=$Seed",
            "-BenchmarkMaxSteps=$Steps", "-BenchmarkCsv=$csv") + $ExtraArgs
        & $editor @args | Out-Null
    }
    'SB3' {
        & (Join-Path $PSScriptRoot 'Run-SB3.ps1') -Game $Game -Seed $Seed -Steps $Steps -Algorithm $g.Algo -Csv $csv -EditorArgs ($common + $ExtraArgs) -Editor $editor
    }
}
if (!(Test-Path $csv)) { throw "No results written; see $log" }
$rows = Import-Csv $csv
Write-Output ("{0} {1} seed {2}: {3} episodes -> {4}" -f $Game, $Backend, $Seed, $rows.Count, $csv)
