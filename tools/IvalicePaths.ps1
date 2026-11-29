# Project Ivalice - local folder locations for PowerShell tools (dot-source this file).
# Same rules as tools/ivalice_paths.py: environment variable, else the per-user
# %APPDATA%\ProjectIvalice\paths.json, else generic folders under your home directory.
$ivaliceConfig = @{}
$ivaliceConfigFile = Join-Path $env:APPDATA 'ProjectIvalice\paths.json'
if (Test-Path -LiteralPath $ivaliceConfigFile) {
    try { (Get-Content -LiteralPath $ivaliceConfigFile -Raw | ConvertFrom-Json).PSObject.Properties |
          ForEach-Object { $ivaliceConfig[$_.Name] = $_.Value } } catch { }
}
function Get-IvalicePath([string]$Key, [string]$EnvName, [string]$Default) {
    $value = [Environment]::GetEnvironmentVariable($EnvName)
    if (-not $value) { $value = $ivaliceConfig[$Key] }
    if (-not $value) { $value = $Default }
    return $value
}
$IvalicePrivateHome = Get-IvalicePath 'private_home' 'IVALICE_PRIVATE_HOME' (Join-Path $HOME 'ivalice-private')
$IvaliceNdsrecomp = Get-IvalicePath 'ndsrecomp' 'IVALICE_NDSRECOMP' (Join-Path $HOME 'ndsrecomp')
$IvaliceReports = Join-Path $IvalicePrivateHome 'Reports'
