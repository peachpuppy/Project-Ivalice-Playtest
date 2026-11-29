# Project Ivalice - ndsrecomp toolchain feasibility probe
# This script clones public upstream code OUTSIDE Project-Ivalice, then attempts
# to configure/build/test its recompiler. It does NOT access private ROM files.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$upstream = 'https://github.com/RetroPortingToolKit/ndsrecomp.git'
. (Join-Path $PSScriptRoot 'IvalicePaths.ps1')
$repo = $IvaliceNdsrecomp
$toolsRoot = Split-Path -Parent $repo
$reportRoot = $IvaliceReports
New-Item -ItemType Directory -Path $toolsRoot,$reportRoot -Force | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$report = Join-Path $reportRoot "ndsrecomp-probe-$stamp.txt"
$script:transcribing = $false
$script:result = 'INCOMPLETE'
function Note([string]$message) { Write-Host "[Ivalice] $message" }
function Run([string]$name, [string]$exe, [string[]]$arguments) {
    Note "Running: $name"
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$name failed with exit code $LASTEXITCODE" }
}
try {
    Start-Transcript -Path $report -ErrorAction Stop | Out-Null
    $script:transcribing = $true
    Note 'Probe: upstream ARM recompiler build and self-tests (no ROM needed)'
    Note "Report: $report"
    Note "Tool directory: $repo"

    foreach ($cmd in @('git','cmake','ninja','cl')) {
        if (-not (Get-Command $cmd -ErrorAction SilentlyContinue)) {
            throw "Missing '$cmd'. Launch this script from the x64 Native Tools Command Prompt for VS 2026, and install CMake/Ninja if needed."
        }
    }
    Run 'Git version' 'git' @('--version')
    Run 'CMake version' 'cmake' @('--version')
    Run 'Ninja version' 'ninja' @('--version')

    # Re-run without losing local changes. Never delete existing directories.
    if (-not (Test-Path $repo)) {
        Run 'Clone official public source' 'git' @('clone','--recurse-submodules',$upstream,$repo)
    } elseif (-not (Test-Path (Join-Path $repo '.git'))) {
        throw "Directory exists but is not a Git checkout: $repo (move/rename it manually; nothing was overwritten)."
    }
    Push-Location $repo
    try {
        $remote = (& git remote get-url origin).Trim()
        if ($LASTEXITCODE -ne 0 -or $remote -notin @($upstream,'https://github.com/RetroPortingToolKit/ndsrecomp')) {
            throw "Unexpected source repository: $remote. Please inspect it before building."
        }
        Run 'Source commit' 'git' @('rev-parse','HEAD')
        # Do not pull automatically: pin the initial source for reproducibility.
        Run 'Configure recompiler' 'cmake' @('-S','recompiler','-B','recompiler/build-ivalice','-G','Ninja','-DCMAKE_BUILD_TYPE=Release')
        Run 'Compile ARM recompiler' 'cmake' @('--build','recompiler/build-ivalice','--parallel','2')
        $buildDir = Join-Path $repo 'recompiler\build-ivalice'
        foreach ($test in @('armv5te_decode_test.exe','interpreter_cycle_test.exe')) {
            $testPath = Join-Path $buildDir $test
            if (-not (Test-Path $testPath)) {
                throw "Expected test executable missing: $testPath (check changed upstream target names)."
            }
            Run "Self-test $test" $testPath @()
        }
        $script:result = 'PASS: recompiler compiled and upstream tests executed'
        Note $script:result
        Note 'No FFTA2 code was recompiled or executed in this probe.'
    } finally { Pop-Location }
} catch {
    $script:result = 'BLOCKED: ' + $_.Exception.Message
    Write-Warning $script:result
    Note 'Please share the text report (not any game files) so we can diagnose the first failure.'
} finally {
    Note "Final status: $script:result"
    Note "Local report: $report"
    if ($script:transcribing) { Stop-Transcript | Out-Null }
}
if ($script:result -notlike 'PASS:*') { exit 1 }
