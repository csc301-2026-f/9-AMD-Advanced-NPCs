# Copyright (c) 2026 Advanced Micro Devices, Inc. All Rights Reserved.
# Called by Run-Benchmark.ps1 -Backend SB3. Starts the map with the stock gRPC connector, then trains it from
# Python with Stable-Baselines3 (sb3_benchmark.py). Setup once: py -3.12 -m venv .venv-sb3; .venv-sb3\Scripts\pip install -e ..\..\Resources\python[sb3]
param(
    [Parameter(Mandatory)][string]$Game, [int]$Seed, [int]$Steps, [string]$Algorithm,
    [string]$Csv, [string[]]$EditorArgs, [string]$Editor, [int]$Port = 8000
)
$ErrorActionPreference = 'Stop'
if ($Game -eq 'Tag') { throw 'Upstream marks Tag incompatible with SB3 (two observation sizes); see Docs/benchmark-plan.md.' }
$python = Join-Path $PSScriptRoot '.venv-sb3/Scripts/python.exe'
if (!(Test-Path $python)) { throw "Missing $python; create the SB3 venv first (see header)." }

# -ScholaDisableScript: the connector must not launch its own training script; we connect from here.
$unreal = Start-Process -FilePath $Editor -ArgumentList ($EditorArgs + @("-ScholaPort=$Port", '-ScholaDisableScript')) -PassThru -WindowStyle Hidden
try {
    $pyLog = [IO.Path]::ChangeExtension($Csv, '.python.log')
    $py = Start-Process -FilePath $python -NoNewWindow -Wait -PassThru -RedirectStandardOutput $pyLog -RedirectStandardError "$pyLog.err" `
        -ArgumentList @((Join-Path $PSScriptRoot 'sb3_benchmark.py'), '--algorithm', $Algorithm, '--steps', $Steps, '--seed', $Seed, '--port', $Port, '--csv', "`"$Csv`"")
    Get-Content $pyLog
    if ($py.ExitCode -ne 0) { throw "sb3_benchmark.py failed ($($py.ExitCode)); see $pyLog.err" }
} finally {
    if (!$unreal.HasExited) { Stop-Process -Id $unreal.Id -Force }
}
