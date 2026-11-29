# Translates a bounded raw code slice, never a .nds ROM. No extraction/build/run.
[CmdletBinding(DefaultParameterSetName = 'Synthetic')]
param(
    [Parameter(ParameterSetName = 'Synthetic')][switch]$Synthetic,
    [Parameter(Mandatory, ParameterSetName = 'Prepared')][string]$InputBinary,
    [Parameter(Mandatory, ParameterSetName = 'Prepared')][string]$ExpectedSha256,
    [Parameter(Mandatory, ParameterSetName = 'Prepared')][string]$OutputRoot,
    [Parameter(Mandatory, ParameterSetName = 'Prepared')][uint32]$LoadAddress,
    [ValidateSet('arm', 'thumb')][string]$InstructionMode = 'arm',
    [string]$Recompiler = ""
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'IvalicePaths.ps1')
if (-not $Recompiler) { $Recompiler = Join-Path $IvaliceNdsrecomp 'recompiler\build-ivalice\nds_recompile.exe' }
Set-StrictMode -Version Latest
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\')
function Assert-OutsideRepository([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path)
    if ($full.Equals($repo, [StringComparison]::OrdinalIgnoreCase) -or
        $full.StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Prepared game input and output must be outside the repository.'
    }
    # Refuse junctions/symlinks rather than allowing an apparent private path
    # to resolve back into Git. Parents must already exist.
    $item = Get-Item -LiteralPath $full
    while ($null -ne $item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw 'Use a direct path without junctions or symbolic links.'
        }
        $parent = Split-Path -Parent $item.FullName
        if (-not $parent -or $parent -eq $item.FullName) { break }
        $item = Get-Item -LiteralPath $parent
    }
    return $full
}
$exe = (Resolve-Path -LiteralPath $Recompiler).Path
if ($PSCmdlet.ParameterSetName -eq 'Prepared') {
    $InputBinary = Assert-OutsideRepository $InputBinary
    $OutputRoot = Assert-OutsideRepository $OutputRoot
    if (-not (Test-Path -LiteralPath $OutputRoot -PathType Container)) { throw 'OutputRoot must be an existing private directory.' }
    if ([IO.Path]::GetExtension($InputBinary) -ne '.bin') { throw 'Only a prepared raw .bin slice is accepted; never pass a ROM.' }
    $length = (Get-Item -LiteralPath $InputBinary).Length
    if ($length -lt 2 -or $length -gt 256) { throw 'Slice must contain 2 to 256 bytes.' }
    if ($ExpectedSha256 -notmatch '^[0-9a-fA-F]{64}$' -or
        (Get-FileHash -LiteralPath $InputBinary -Algorithm SHA256).Hash -ne $ExpectedSha256) { throw 'Prepared slice SHA-256 mismatch.' }
    $bytes = [IO.File]::ReadAllBytes($InputBinary)
    if ($LoadAddress -lt 0x02000000 -or ([uint64]$LoadAddress + $length) -gt 0x02121678) {
        throw 'This pilot accepts only the documented main ARM9 image range.'
    }
} else {
    $OutputRoot = Join-Path $repo 'build\translation-tests'
    $LoadAddress = 0x02000800
    # Hand-authored MOV r0,#42; BX lr. Thumb uses MOVS r0,#42; BX lr.
    $bytes = if ($InstructionMode -eq 'arm') { [byte[]](0x2A,0,0xA0,0xE3,0x1E,0xFF,0x2F,0xE1) } else { [byte[]](0x2A,0x20,0x70,0x47) }
}
$width = if ($InstructionMode -eq 'arm') { 4 } else { 2 }
if ($LoadAddress % $width -ne 0 -or $bytes.Length % $width -ne 0) { throw 'Address and size must align to the instruction width.' }
$work = Join-Path $OutputRoot ('slice-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$binary = Join-Path $work 'slice.bin'
[IO.File]::WriteAllBytes($binary, $bytes)
$sha1 = (Get-FileHash -LiteralPath $binary -Algorithm SHA1).Hash.ToLowerInvariant()
$template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'templates\arm9_slice.toml.in'))
$config = $template.Replace('@ADDRESS@', ('0x{0:X8}' -f $LoadAddress)).Replace('@SIZE@', [string]$bytes.Length).Replace('@SHA1@', $sha1).Replace('@MODE@', $InstructionMode)
$configPath = Join-Path $work 'slice.toml'
[IO.File]::WriteAllText($configPath, $config)
$bank = 'ivalice_slice'
$priorScan = [Environment]::GetEnvironmentVariable('NDSRECOMP_NO_RELOC_SCAN', 'Process')
try {
    # The default relocation scanner interprets startup instructions. Disable
    # it for this source-generation-only experiment.
    $env:NDSRECOMP_NO_RELOC_SCAN = '1'
    $audit = & $exe --config $configPath --bin $binary --audit 2>&1
    $auditExit = $LASTEXITCODE
    $audit | Set-Content -LiteralPath (Join-Path $work 'audit.txt')
    if ($auditExit -ne 0) { throw "Audit failed ($auditExit). See $work" }
    $emit = & $exe --config $configPath --bin $binary --out $work --bank $bank --validate-live-bytes --inline-leaf-max-insns 0 2>&1
    $emitExit = $LASTEXITCODE
    $emit | Set-Content -LiteralPath (Join-Path $work 'emission.txt')
    if ($emitExit -ne 0) { throw "Emission failed ($emitExit). See $work" }
    foreach ($name in @("$bank.c", "$bank.h", "${bank}_dispatch.c")) {
        $path = Join-Path $work $name
        if (-not (Test-Path -LiteralPath $path) -or (Get-Item -LiteralPath $path).Length -eq 0) { throw "Missing/empty generated file: $name" }
    }
    if (($emit -join "`n") -notmatch "bank 'ivalice_slice': 1 functions") { throw 'Expected exactly one bounded emitted entry.' }
    $identity = & $exe --codegen-identity
    if ($LASTEXITCODE -ne 0) { throw 'Cannot read codegen identity.' }
    [ordered]@{
        experiment = $PSCmdlet.ParameterSetName
        mode = $InstructionMode
        load_address = ('0x{0:X8}' -f $LoadAddress)
        bytes = $bytes.Length
        input_sha256 = (Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash
        recompiler_sha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
        codegen_identity = [string]$identity
        audit_exit = $auditExit
        emission_exit = $emitExit
        result = 'Source files generated; not compiled or executed; audit requires review.'
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $work 'result.json')
    Write-Output "SOURCE GENERATION ONLY ($($PSCmdlet.ParameterSetName), $InstructionMode): $work"
} finally {
    [Environment]::SetEnvironmentVariable('NDSRECOMP_NO_RELOC_SCAN', $priorScan, 'Process')
}
