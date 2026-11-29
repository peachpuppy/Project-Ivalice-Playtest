# Project Ivalice - local MSVC compatibility probe for ndsrecomp.
# Safe to run again. Operates only on the public source clone, never a game ROM.
# Requires the x64 Native Tools Command Prompt for VS 2026.
param([string]$Repo)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'IvalicePaths.ps1')
$repo = if ($Repo) { $Repo } else { $IvaliceNdsrecomp }
$source = Join-Path $repo 'external\arm-recomp-core\common\interpreter_impl.h'
$build = Join-Path $repo 'recompiler\build-ivalice'
$reportDir = $IvaliceReports
New-Item -ItemType Directory -Path $reportDir -Force | Out-Null
$report = Join-Path $reportDir ("ndsrecomp-msvc-retry-{0}.txt" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
$failed = $false
Start-Transcript -Path $report | Out-Null
try {
    Write-Host "[Ivalice] MSVC compatibility retry. No game ROM is used."
    Write-Host "[Ivalice] Upstream file: $source"
    Write-Host "[Ivalice] Report: $report"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw 'Upstream interpreter_impl.h not found. Run the original probe first.' }
    if (-not (Test-Path -LiteralPath $build -PathType Container)) { throw 'Configured build folder not found. Run the original probe first.' }
    $content = [System.IO.File]::ReadAllText($source)
    $marker = '// IVALICE_MSVC_POPCOUNT_COMPAT'
    if (-not $content.Contains($marker)) {
        if (-not $content.Contains('__builtin_popcount')) { throw 'Expected GCC/Clang popcount function was not found. Upstream may have changed; do not patch automatically.' }
        $backup = "$source.ivalice-original.bak"
        if (-not (Test-Path -LiteralPath $backup)) {
            [System.IO.File]::Copy($source, $backup)
        }
        $patch = @'
// IVALICE_MSVC_POPCOUNT_COMPAT (local build-only workaround)
#if defined(_MSC_VER) && !defined(__clang__)
#include <bit>
#define __builtin_popcount(value) std::popcount(static_cast<unsigned int>(value))
#endif

'@
        [System.IO.File]::WriteAllText($source, ($patch + $content), (New-Object System.Text.UTF8Encoding($false)))
        Write-Host '[Ivalice] Applied local MSVC popcount compatibility workaround; preserved original backup.'
    } else {
        Write-Host '[Ivalice] Compatibility workaround already present; skipped duplicate patch.'
    }
    Write-Host '[Ivalice] Rebuilding recompiler...'
    & cmake --build $build --parallel 4
    if ($LASTEXITCODE -ne 0) { throw "Build still blocked; cmake exit code $LASTEXITCODE. Share the error lines." }
    Write-Host '[Ivalice] Recompiler build PASS.'
    foreach ($testName in @('armv5te_decode_test.exe', 'interpreter_cycle_test.exe')) {
        $testPath = Join-Path $build $testName
        if (-not (Test-Path -LiteralPath $testPath -PathType Leaf)) { throw "Expected test executable not found: $testName" }
        Write-Host "[Ivalice] Running $testName ..."
        & $testPath
        if ($LASTEXITCODE -ne 0) { throw "$testName failed with exit code $LASTEXITCODE" }
        Write-Host "[Ivalice] PASS: $testName"
    }
    Write-Host '[Ivalice] FINAL: PASS - upstream recompiler built and both tests passed.'
    Write-Host '[Ivalice] This is NOT yet FFTA2 game-code recompilation.'
}
catch {
    Write-Host "[Ivalice] FINAL: BLOCKED - $($_.Exception.Message)" -ForegroundColor Yellow
    $failed = $true
}
finally {
    Write-Host "[Ivalice] Report saved to $report"
    Stop-Transcript | Out-Null
}
if ($failed) { exit 1 }
