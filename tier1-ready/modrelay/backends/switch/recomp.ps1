# Builds the recompiled-game variant of a Switch module into <dist>\Recomp\<Name>
# (exefs\subsdk9 and modrelay-patch.json), then runs every hook in Unicorn
# against the game's main. -Dist, -BuildDir and -Defines as for make.ps1.
param(
    [Parameter(Mandatory)][string]$ModDir,
    [Parameter(Mandatory)][string]$Name,
    [Parameter(Mandatory)][string]$GameMain,
    [string]$DevkitPro = 'C:\devkitPro',
    [ValidateRange(1,64)][int]$Jobs = 4,
    [string]$Dist = (Join-Path $ModDir 'dist'),
    [string]$BuildDir = 'build',
    [string]$Defines = ''
)
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'make.ps1') -ModDir $ModDir -DevkitPro $DevkitPro -Jobs $Jobs -Recomp -GameMain $GameMain `
    -Dist $Dist -BuildDir $BuildDir -Defines $Defines
$toolkit = Join-Path $PSScriptRoot '..\recomp\modrelay-recomp.py'
& python $toolkit verify --patch (Join-Path $Dist "Recomp\$Name") --game (Split-Path -Parent $GameMain)
if ($LASTEXITCODE -ne 0) { throw 'Recomp hook verification failed.' }
