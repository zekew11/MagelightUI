# Build (and optionally deploy) one Phase 0 Fallout 4 spike plugin.
#
#   powershell -ExecutionPolicy Bypass -File spikes\fo4\build-spike.ps1 -Spike 0.1-hello [-Deploy]
#
# Builds spikes\fo4\<Spike> with Ninja/MSVC into C:\b\fo4spike\<Spike> (MG_SPIKE_BUILD_DIR
# overrides the root). The toolchain discovery is build.ps1's (VS 18 BuildTools are invisible
# to vswhere on some machines; standalone vcpkg only).
#
# -Deploy copies the DLL (and PDB) into the MO2 mod "Magelight FO4 Spikes" of the Fallout 4
# instance (MG_MO2_MODS overrides the mods folder), as F4SE\Plugins\<dll>, and the spike's data\
# folder, if any, to the mod's root. Refused while
# Fallout4.exe runs. Enable the mod in MO2 once; launch F4SE through MO2.

param(
    [Parameter(Mandatory = $true)][string]$Spike,
    [switch]$Deploy
)
$ErrorActionPreference = 'Stop'

$src = Join-Path $PSScriptRoot $Spike
if (-not (Test-Path (Join-Path $src 'CMakeLists.txt'))) { Write-Host "no spike at $src" -ForegroundColor Red; exit 1 }
$buildRoot = if ($env:MG_SPIKE_BUILD_DIR) { $env:MG_SPIKE_BUILD_DIR } else { 'C:\b\fo4spike' }
$buildDir = Join-Path $buildRoot $Spike

# -- toolchain (as build.ps1) -------------------------------------------------
$vsPath = $null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (-not $vsPath) {
    foreach ($p in @(
            "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools",
            "C:\Program Files\Microsoft Visual Studio\18\Community",
            "C:\Program Files\Microsoft Visual Studio\2022\Community")) {
        if (Test-Path (Join-Path $p "VC\Auxiliary\Build\vcvars64.bat")) { $vsPath = $p; break }
    }
}
if (-not $vsPath) { Write-Host "No Visual Studio with C++ tools found" -ForegroundColor Red; exit 1 }
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
$callerVcpkgRoot = $env:VCPKG_ROOT
cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
    if ($_ -match "^([^=]+)=(.*)$") { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}
$vcpkgRoot = $callerVcpkgRoot
if ($vcpkgRoot -and ($vcpkgRoot.TrimEnd('\') + '\').StartsWith($vsPath.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { $vcpkgRoot = $null }
if (-not $vcpkgRoot) { $vcpkgRoot = "C:\vcpkg" }
$env:VCPKG_ROOT = $vcpkgRoot
$env:VCPKG_VISUAL_STUDIO_PATH = $vsPath
$vcpkgToolchain = Join-Path $vcpkgRoot "scripts\buildsystems\vcpkg.cmake"
if (-not (Test-Path $vcpkgToolchain)) { Write-Host "vcpkg toolchain not found at $vcpkgToolchain" -ForegroundColor Red; exit 1 }
$ninja = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if (-not (Test-Path $ninja)) { $ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source }
if (-not $ninja) { Write-Host "ninja.exe not found" -ForegroundColor Red; exit 1 }
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake -and (Test-Path "C:\Program Files\CMake\bin\cmake.exe")) { $cmake = "C:\Program Files\CMake\bin\cmake.exe" }
if (-not $cmake) { Write-Host "cmake.exe not found" -ForegroundColor Red; exit 1 }
Write-Host "  VS: $vsPath`n  vcpkg: $vcpkgRoot`n  build: $buildDir"

# -- configure + build ---------------------------------------------------------
& $cmake -S $src -B $buildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" -DCMAKE_BUILD_TYPE=RelWithDebInfo `
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkgToolchain" -DVCPKG_TARGET_TRIPLET=x64-windows-static
if ($LASTEXITCODE -ne 0) { Write-Host "configure failed" -ForegroundColor Red; exit 1 }
& $cmake --build $buildDir
if ($LASTEXITCODE -ne 0) { Write-Host "build failed" -ForegroundColor Red; exit 1 }

$dll = Get-ChildItem $buildDir -Filter *.dll | Select-Object -First 1
if (-not $dll) { Write-Host "no DLL produced" -ForegroundColor Red; exit 1 }
Write-Host "built: $($dll.FullName)" -ForegroundColor Green

# -- deploy into the MO2 mod -----------------------------------------------------
if ($Deploy) {
    if (Get-Process Fallout4 -ErrorAction SilentlyContinue) { Write-Host "Fallout4.exe is running - close it first" -ForegroundColor Red; exit 1 }
    $mods = if ($env:MG_MO2_MODS) { $env:MG_MO2_MODS } else { Join-Path $env:LOCALAPPDATA 'ModOrganizer\Fallout 4\mods' }
    $dest = Join-Path $mods 'Magelight FO4 Spikes\F4SE\Plugins'
    New-Item -ItemType Directory -Force $dest | Out-Null
    Copy-Item $dll.FullName $dest -Force
    $pdb = [IO.Path]::ChangeExtension($dll.FullName, '.pdb')
    if (Test-Path $pdb) { Copy-Item $pdb $dest -Force }
    # A spike's data\ folder (e.g. Interface\*.swf) goes to the mod's root, as Data\ sees it.
    $data = Join-Path $src 'data'
    if (Test-Path $data) {
        Copy-Item (Join-Path $data '*') (Join-Path $mods 'Magelight FO4 Spikes') -Recurse -Force
        Write-Host "deployed data\ to $(Join-Path $mods 'Magelight FO4 Spikes')" -ForegroundColor Green
    }
    Write-Host "deployed to $dest" -ForegroundColor Green
}
