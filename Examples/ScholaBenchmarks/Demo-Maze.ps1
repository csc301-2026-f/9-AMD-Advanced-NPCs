# Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
# In-engine learning demo on Schola's Maze Solver (RLtools PPO, no Python).
#   .\Demo-Maze.ps1 -Stage Train     headless, ~2.5 min: learns the maze and saves Saved/Demo/maze-trained.rlt
#   .\Demo-Maze.ps1 -Stage Before    window: a fresh learner wanders (~700 steps per episode)
#   .\Demo-Maze.ps1 -Stage After     window: the saved learner heads for the exit (~60 steps per episode)
# Each stage writes a per-episode CSV under Saved/Benchmarks/Maze/RLtools (episode_length is the number to show).
param(
    [Parameter(Mandatory)][ValidateSet('Train', 'Before', 'After')][string]$Stage,
    [int]$Steps = 0
)
$ErrorActionPreference = 'Stop'
$checkpoint = Join-Path $PSScriptRoot 'Saved/Demo/maze-trained.rlt'
New-Item -ItemType Directory -Force (Split-Path $checkpoint) | Out-Null
$run = Join-Path $PSScriptRoot 'Run-Benchmark.ps1'
switch ($Stage) {
    'Train' {
        & $run -Game Maze -Backend RLtools -Seed 101 -Steps ($(if ($Steps) { $Steps } else { 100000 })) -ExtraArgs "-RLToolsSaveCheckpoint=$checkpoint"
    }
    'Before' {
        & $run -Game Maze -Backend RLtools -Seed 102 -Steps ($(if ($Steps) { $Steps } else { 5000 })) -Watch
    }
    'After' {
        if (!(Test-Path $checkpoint)) { throw "No trained checkpoint yet; run .\Demo-Maze.ps1 -Stage Train first." }
        & $run -Game Maze -Backend RLtools -Seed 103 -Steps ($(if ($Steps) { $Steps } else { 5000 })) -Watch -ExtraArgs "-RLToolsLoadCheckpoint=$checkpoint"
    }
}
