# Compiles scripts\*.psc with Fallout 4's own Papyrus compiler into data\Scripts\*.pex (Phase 0.7).
# The game folder comes from the registry (or -GameDir); the base sources (Base.zip, which ships with
# the Creation Kit) are extracted once to the build directory, never into the game folder.
param([string]$GameDir, [string]$BuildDir = 'C:\b\fo4spike')
$ErrorActionPreference = 'Stop'
if (-not $GameDir) {
    $GameDir = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Bethesda Softworks\Fallout4').'installed path'
}
$compiler = Join-Path $GameDir 'Papyrus Compiler\PapyrusCompiler.exe'
$zip = Join-Path $GameDir 'Data\Scripts\Source\Base\Base.zip'
foreach ($f in $compiler, $zip) { if (-not (Test-Path $f)) { throw "missing: $f (install the Creation Kit)" } }
$base = Join-Path $BuildDir 'papyrus-base'
if (-not (Test-Path (Join-Path $base 'Institute_Papyrus_Flags.flg'))) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path $base) { Remove-Item $base -Recurse -Force }
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $base)
}
$src = Join-Path $PSScriptRoot 'scripts'
$out = Join-Path $PSScriptRoot 'data\Scripts'
New-Item -ItemType Directory -Force $out | Out-Null
& $compiler $src -all -f="Institute_Papyrus_Flags.flg" -i="$src;$base" -o="$out"
if ($LASTEXITCODE -ne 0) { throw "PapyrusCompiler failed ($LASTEXITCODE)" }
Get-ChildItem $out -Filter *.pex | ForEach-Object { "compiled: $($_.Name) ($($_.Length) bytes)" }
