# Builds a Switch module with devkitPro's make, from Windows PowerShell.
# -Recomp builds the recompiled-game variant into <dist>\Recomp; it reads the
# game's main (-GameMain) for the instructions the hooks replace.
# -Dist (default <mod>\dist), -BuildDir (default build, relative to the mod) and
# -Defines (compiler definitions) let a mod build several variants side by side.
param(
    [Parameter(Mandatory)][string]$ModDir,
    [string]$DevkitPro = 'C:\devkitPro',
    [ValidateRange(1,64)][int]$Jobs = 4,
    [switch]$Recomp,
    [string]$GameMain,
    [string]$Dist,
    [string]$BuildDir = 'build',
    [string]$Defines = ''
)
$ErrorActionPreference = 'Stop'
$bash = Join-Path $DevkitPro 'msys2\usr\bin\bash.exe'
if (!(Test-Path -LiteralPath $bash)) { throw "MSYS2 bash missing: $bash" }
if ($Recomp -and !(Test-Path -LiteralPath $GameMain -PathType Leaf)) { throw "Game main missing: $GameMain" }
function Convert-MsysPath([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path).Replace('\','/')
    if ($full -notmatch '^([a-zA-Z]):/(.*)$') { throw "Unsupported path: $full" }
    return '/' + $Matches[1].ToLowerInvariant() + '/' + $Matches[2]
}
$names = @('DEVKITPRO','MODRELAY_MOD_DIR','MODRELAY_JOBS','CHERE_INVOKING','MSYS2_ARG_CONV_EXCL',
           'MODRELAY_RECOMP','MODRELAY_GAME_MAIN','MODRELAY_DIST','MODRELAY_BUILD_DIR','MODRELAY_DEFINES')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    $env:DEVKITPRO = Convert-MsysPath $DevkitPro
    $env:MODRELAY_MOD_DIR = Convert-MsysPath $ModDir
    $env:MODRELAY_JOBS = "$Jobs"
    $env:CHERE_INVOKING = '1'
    $env:MSYS2_ARG_CONV_EXCL = ''
    $env:MODRELAY_RECOMP = if ($Recomp) { '1' } else { $null }
    $env:MODRELAY_GAME_MAIN = if ($Recomp) { Convert-MsysPath $GameMain } else { $null }
    $env:MODRELAY_DIST = if ($Dist) { Convert-MsysPath $Dist } else { $null }
    $env:MODRELAY_BUILD_DIR = $BuildDir.Replace('\','/')
    $env:MODRELAY_DEFINES = if ($Defines) { $Defines } else { $null }
    & $bash --noprofile --norc -c 'export PATH="$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:/usr/bin:$PATH"; cd "$MODRELAY_MOD_DIR" && make -j"$MODRELAY_JOBS"'
    if ($LASTEXITCODE -ne 0) { throw "ModRelay Switch build failed ($LASTEXITCODE)." }
} finally {
    foreach ($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
}
