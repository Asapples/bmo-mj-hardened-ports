# Checks that the game's main is the NSO the module was written for.
param(
    [Parameter(Mandatory)][string]$Path,
    [Parameter(Mandatory)][string]$BuildId
)
$ErrorActionPreference = 'Stop'
$bytes = [IO.File]::ReadAllBytes($Path)
if ($bytes.Length -lt 256 -or [Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'NSO0') { throw "Not an NSO0 main: $Path" }
$actual = -join ($bytes[64..95] | ForEach-Object { $_.ToString('x2') })
if ($actual -ne $BuildId.ToLowerInvariant()) { throw "Unexpected main Build ID: $actual" }
