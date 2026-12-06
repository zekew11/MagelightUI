# Compiles scripts\*.psc with Fallout 4's own Papyrus compiler into data\Scripts\*.pex (D7 spike).
# The receiver calls F4SE's ScriptObject.RegisterForExternalEvent, so F4SE's ScriptObject.psc must be on the import
# path. F4SE's installed archive ships it whole (Data\Scripts\Source\User); an ianpatt/f4se clone holds it as
# scripts\vanilla + scripts\modified, which its build joins: -F4seClone names the clone and this script joins
# ScriptObject.psc the same way into the build directory. The base sources (Base.zip, from the Creation Kit) are
# extracted once to the build directory, never into the game folder.
param([Parameter(Mandatory = $true)][string]$F4seClone, [string]$GameDir, [string]$BuildDir = 'C:\b\fo4spike')
$ErrorActionPreference = 'Stop'
if (-not $GameDir) {
    $GameDir = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Bethesda Softworks\Fallout4').'installed path'
}
$compiler = Join-Path $GameDir 'Papyrus Compiler\PapyrusCompiler.exe'
$zip = Join-Path $GameDir 'Data\Scripts\Source\Base\Base.zip'
$vanilla = Join-Path $F4seClone 'scripts\vanilla\ScriptObject.psc'
$modified = Join-Path $F4seClone 'scripts\modified\ScriptObject.psc'
foreach ($f in $compiler, $zip, $vanilla, $modified) { if (-not (Test-Path $f)) { throw "missing: $f" } }
$base = Join-Path $BuildDir 'papyrus-base'
if (-not (Test-Path (Join-Path $base 'Institute_Papyrus_Flags.flg'))) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if (Test-Path $base) { Remove-Item $base -Recurse -Force }
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, $base)
}
$f4se = Join-Path $BuildDir 'papyrus-f4se'
New-Item -ItemType Directory -Force $f4se | Out-Null
[IO.File]::WriteAllText((Join-Path $f4se 'ScriptObject.psc'),
    [IO.File]::ReadAllText($vanilla) + "`r`n" + [IO.File]::ReadAllText($modified))
$src = Join-Path $PSScriptRoot 'scripts'
$out = Join-Path $PSScriptRoot 'data\Scripts'
New-Item -ItemType Directory -Force $out | Out-Null
# F4SE's folder comes before the base sources, so its ScriptObject.psc is the one the compiler reads.
& $compiler $src -all -f="Institute_Papyrus_Flags.flg" -i="$src;$f4se;$base" -o="$out"
if ($LASTEXITCODE -ne 0) { throw "PapyrusCompiler failed ($LASTEXITCODE)" }
Get-ChildItem $out -Filter *.pex | ForEach-Object { "compiled: $($_.Name) ($($_.Length) bytes)" }
