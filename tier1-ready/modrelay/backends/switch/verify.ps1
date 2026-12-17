# Checks a built Switch module and records it in <dist>\Emulator\build-manifest.json:
# an AArch64 shared ELF with its constructor and exlaunch entry points, no
# external library and no unresolved strong symbol, shipped as exefs/subsdk9 only.
param(
    [Parameter(Mandatory)][string]$ModDir,
    [Parameter(Mandatory)][string]$Name,
    [Parameter(Mandatory)][string]$ProgramId,
    [Parameter(Mandatory)][string]$InputBuildId,
    [string]$DevkitPro = 'C:\devkitPro',
    [string]$Status = 'compiled-and-statically-verified; runtime-not-tested',
    [hashtable]$Details = @{},
    [string]$Dist = (Join-Path $ModDir 'dist'),
    [string]$BuildDir = 'build'
)
$ErrorActionPreference = 'Stop'
$elf = Join-Path (Join-Path $ModDir $BuildDir) "$Name.elf"
$out = Join-Path $Dist "Emulator\$Name\exefs"
$nso = Join-Path $out 'subsdk9'
$readelf = Join-Path $DevkitPro 'devkitA64\bin\aarch64-none-elf-readelf.exe'
$header = (& $readelf -h $elf | Out-String)
if ($LASTEXITCODE -ne 0 -or $header -notmatch 'AArch64' -or $header -notmatch 'DYN') { throw 'Expected an AArch64 shared ELF.' }
$dynamic = (& $readelf -d $elf | Out-String)
if ($LASTEXITCODE -ne 0 -or $dynamic -notmatch '\(INIT\)') { throw 'ELF is missing the module constructor.' }
if ($dynamic -match '\(NEEDED\)') { throw 'Unexpected external shared-library dependency.' }
$symbols = (& $readelf -sW $elf | Out-String)
if ($LASTEXITCODE -ne 0 -or $symbols -notmatch '\bexl_module_init\b' -or $symbols -notmatch '\bexl_main\b') {
    throw 'Missing exlaunch bootstrap entry points.'
}
if ($symbols -match 'GLOBAL\s+DEFAULT\s+UND\s+\S+') { throw 'Unresolved strong ELF symbol.' }
$shipped = @(Get-ChildItem -LiteralPath $out -File -Recurse)
if ($shipped.Count -ne 1 -or $shipped[0].Name -ne 'subsdk9') { throw 'The distribution must contain only exefs/subsdk9.' }
$bytes = [IO.File]::ReadAllBytes($nso)
if ($bytes.Length -lt 256 -or [Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'NSO0') { throw 'The built module is not NSO0.' }
$files = @($elf,$nso) | ForEach-Object {
    [pscustomobject]@{
        path=$_.Substring($ModDir.TrimEnd('\').Length+1).Replace('\','/')
        size=(Get-Item -LiteralPath $_).Length
        sha256=(Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant()
    }
}
$manifest = [ordered]@{
    status=$Status; program_id=$ProgramId; input_build_id=$InputBuildId.ToLowerInvariant()
    module_build_id=(-join ($bytes[64..95] | ForEach-Object { $_.ToString('x2') }))
}
foreach ($key in $Details.Keys) { $manifest[$key] = $Details[$key] }
$manifest.files = $files
[pscustomobject]$manifest | ConvertTo-Json -Depth 5 |
    Set-Content -LiteralPath (Join-Path $Dist 'Emulator\build-manifest.json') -Encoding utf8
Write-Output 'Verified: AArch64 module, INIT, exlaunch entry points, no imports, NSO0 shipped as exefs/subsdk9.'
