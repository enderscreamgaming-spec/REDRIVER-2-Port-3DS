param(
    [string]$DevkitPro = $env:DEVKITPRO,
    [switch]$Cia,
    [switch]$Diagnostics
)
$ErrorActionPreference = 'Stop'
if (-not $DevkitPro) {
    $localKit = Join-Path $PSScriptRoot '../../../../devkitPro-local'
    $DevkitPro = if (Test-Path -LiteralPath $localKit) { $localKit } else { 'C:\devkitPro' }
}
$kit = (Resolve-Path -LiteralPath $DevkitPro).Path
$make = Join-Path $kit 'msys2/usr/bin/make.exe'
foreach ($required in @($make, (Join-Path $kit 'devkitARM/3ds_rules'), (Join-Path $kit 'libctru/lib/libcitro3d.a'))) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Outil ou bibliothèque absent : $required" }
}
$env:DEVKITPRO = $kit.Replace('\', '/')
$env:DEVKITARM = "$env:DEVKITPRO/devkitARM"
$env:CTRULIB = "$env:DEVKITPRO/libctru"
$env:PATH = "$kit\devkitARM\bin;$kit\tools\bin;$kit\msys2\usr\bin;$env:PATH"
$makeArgs = @('-j4', 'all')
if ($Cia) { $makeArgs += 'cia' }
if ($Diagnostics) { $makeArgs += 'DIAGNOSTICS=1' } else { $makeArgs += 'DIAGNOSTICS=0' }
Push-Location (Join-Path $PSScriptRoot '..')
try {
    & $make @makeArgs
    if ($LASTEXITCODE -ne 0) { throw "Compilation échouée (code $LASTEXITCODE)." }
} finally {
    Pop-Location
}
