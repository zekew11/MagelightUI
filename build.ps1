# build.ps1 - Magelight UI build script (adapted from SeverActionsNative's).
# Configure+build with Ninja/MSVC into C:\b\mgl (MG_BUILD_DIR overrides it, so two
# checkouts can build side by side), then stage a ready-to-install mod layout
# under <build dir>\stage.

param(
    [switch]$Clean,
    [switch]$Examples,  # stage examples\<modId>\ manifest mods under stage\Magelight\
    [switch]$Cyberpunk  # then build cyberpunk\ and run its view_test: src\ headers it shares (CONTRIBUTING.md)
)

$ErrorActionPreference = "Stop"
$script:BuildStartTime = Get-Date

Write-Host "=== Magelight UI build ===" -ForegroundColor Cyan

# ── Ultralight SDK build of record ───────────────────────────────────────────
# Ultralight's download page defaults to its newest build, so a fresh fetch can
# be a newer engine than the one the notices name and the DLL-rename permission
# covers. Moving to another build means editing this pin on purpose (and
# re-checking both); CI pins the same build (.github/workflows/ci.yml).
$ulBuildOfRecord = "2.0.0-beta.3"
$ulVersionFile = Join-Path $PSScriptRoot "extern\ultralight\VERSION.txt"
if (-not (Test-Path $ulVersionFile)) {
    Write-Host "extern\ultralight\VERSION.txt missing - fetch the SDK per extern\README.md" -ForegroundColor Red; exit 1
}
# "$(...)", not [string]: an empty file yields no output, which [string] leaves $null.
$ulVersion = "$(Get-Content $ulVersionFile -Raw)".Trim()
if ($ulVersion -ne $ulBuildOfRecord) {
    Write-Host "Ultralight SDK is '$ulVersion', but this tree is pinned to $ulBuildOfRecord - use the build of record (extern\README.md)" -ForegroundColor Red
    exit 1
}
Write-Host "  Ultralight SDK: $ulVersion"

# ── VS environment (vcvars64) ────────────────────────────────────────────────
# vswhere when it registers the install; manual search when it doesn't — a
# BuildTools 18 install can be invisible to vswhere on some machines while
# others resolve through vswhere. Mirrors SAN's build.ps1.
$vsPath = $null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (-not $vsPath) {
    Write-Host "vswhere found no VC install - searching known locations..." -ForegroundColor Yellow
    $possiblePaths = @(
        "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools",
        "C:\Program Files\Microsoft Visual Studio\18\Community",
        "C:\Program Files\Microsoft Visual Studio\2024\Community",
        "C:\Program Files\Microsoft Visual Studio\2022\Community",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise"
    )
    foreach ($p in $possiblePaths) {
        if (Test-Path (Join-Path $p "VC\Auxiliary\Build\vcvars64.bat")) { $vsPath = $p; break }
    }
}
if (-not $vsPath) { Write-Host "No Visual Studio with C++ tools found" -ForegroundColor Red; exit 1 }
Write-Host "  VS: $vsPath"
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) { Write-Host "vcvars64.bat not found" -ForegroundColor Red; exit 1 }
$callerVcpkgRoot = $env:VCPKG_ROOT
cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
    if ($_ -match "^([^=]+)=(.*)$") { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}

# Standalone vcpkg: the caller's VCPKG_ROOT, else C:\vcpkg. A root inside the VS
# install is the copy VS 18 bundles (what vcvars sets), which cannot find its own
# VS instance, so it is never used. VCPKG_VISUAL_STUDIO_PATH is the companion
# workaround: vcpkg cannot auto-detect VS 18.x either.
$vcpkgRoot = $callerVcpkgRoot
if ($vcpkgRoot -and ($vcpkgRoot.TrimEnd('\') + '\').StartsWith($vsPath.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    Write-Host "  VCPKG_ROOT $vcpkgRoot is the VS-bundled vcpkg - ignored" -ForegroundColor Yellow
    $vcpkgRoot = $null
}
if (-not $vcpkgRoot) { $vcpkgRoot = "C:\vcpkg" }
$env:VCPKG_ROOT = $vcpkgRoot
$env:VCPKG_VISUAL_STUDIO_PATH = $vsPath
$vcpkgToolchain = Join-Path $vcpkgRoot "scripts\buildsystems\vcpkg.cmake"
if (-not (Test-Path $vcpkgToolchain)) {
    Write-Host "vcpkg toolchain not found at $vcpkgToolchain - install standalone vcpkg (CONTRIBUTING.md step 2) and set VCPKG_ROOT to it, or clone it to C:\vcpkg" -ForegroundColor Red
    exit 1
}
Write-Host "  vcpkg: $vcpkgRoot"

# Ninja: VS-bundled first (what SAN's cache uses), then
# PATH, then the winget install, then anything vcpkg has downloaded.
$ninja = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
if (-not (Test-Path $ninja)) {
    $ninja = $null
    $cand = @()
    $cmd = Get-Command ninja -ErrorAction SilentlyContinue
    if ($cmd) { $cand += $cmd.Source }
    $cand += "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe\ninja.exe"
    $vcpkgTools = Join-Path $vcpkgRoot "downloads\tools"
    if (Test-Path $vcpkgTools) {
        Get-ChildItem $vcpkgTools -Filter "ninja.exe" -Recurse -ErrorAction SilentlyContinue |
            Select-Object -First 1 | ForEach-Object { $cand += $_.FullName }
    }
    foreach ($p in $cand) { if ($p -and (Test-Path $p)) { $ninja = $p; break } }
}
if (-not $ninja) { Write-Host "ninja.exe not found (winget install Ninja-build.Ninja)" -ForegroundColor Red; exit 1 }
Write-Host "  Ninja: $ninja"

# CMake: PATH (vcvars provides it when the VS CMake component exists), else
# the standalone install.
$cmake = $null
$cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmakeCmd) { $cmake = $cmakeCmd.Source }
if (-not $cmake) {
    foreach ($p in @("C:\Program Files\CMake\bin\cmake.exe", "C:\Program Files (x86)\CMake\bin\cmake.exe")) {
        if (Test-Path $p) { $cmake = $p; break }
    }
}
if (-not $cmake) { Write-Host "cmake.exe not found" -ForegroundColor Red; exit 1 }
Write-Host "  CMake: $cmake"

# One vcpkg tree per set of library inputs, shared by every build directory: a copy is 3 GB and they are identical. The
# name hashes what picks the libraries, so other inputs get another tree. A compiler or vcpkg update rebuilds a tree in
# place, so let that finish before starting another build. MG_VCPKG_INSTALLED_DIR overrides. A build
# directory that already holds its own tree keeps it: moving it would recompile everything.
function Get-SharedVcpkgDir([string]$root, [string]$prefix) {
    $o = [Environment]::GetEnvironmentVariable('MG_VCPKG_INSTALLED_DIR')
    if ($o) { return $o }
    $files = @(@(Join-Path $root 'vcpkg.json'; Join-Path $root 'vcpkg-configuration.json') | Where-Object { Test-Path $_ })
    $ports = Join-Path $root 'ports'
    if (Test-Path $ports) { $files += @(Get-ChildItem $ports -Recurse -File | Sort-Object FullName | ForEach-Object { $_.FullName }) }
    $sum = ($files | ForEach-Object { (Get-FileHash $_ -Algorithm SHA256).Hash }) -join ''
    $stream = [IO.MemoryStream]::new([Text.Encoding]::ASCII.GetBytes($sum))
    $hash = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash.Substring(0, 12).ToLower()
    return "C:\b\vcpkg\$prefix-$hash"
}

$buildDir = if ($env:MG_BUILD_DIR) { $env:MG_BUILD_DIR } else { "C:\b\mgl" }
if ($Clean -and (Test-Path $buildDir)) { Remove-Item -Recurse -Force $buildDir }
if (-not (Test-Path $buildDir)) { New-Item -ItemType Directory -Path $buildDir -Force | Out-Null }

# ── Configure ────────────────────────────────────────────────────────────────
$cmakeArgs = @(
    "-G", "Ninja",
    "-B", $buildDir,
    "-S", $PSScriptRoot,
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkgToolchain",
    "-DVCPKG_TARGET_TRIPLET=x64-windows-static",
    "-DCMAKE_MAKE_PROGRAM=$ninja",
    "-DCMAKE_C_COMPILER=cl.exe",
    "-DCMAKE_CXX_COMPILER=cl.exe"
)

$cacheFile = Join-Path $buildDir "CMakeCache.txt"
$cachedTree = ''
if (Test-Path $cacheFile) {
    $treeLine = Select-String -Path $cacheFile -Pattern '^VCPKG_INSTALLED_DIR:[A-Z]*=(.*)$' | Select-Object -First 1
    if ($treeLine) { $cachedTree = $treeLine.Matches[0].Groups[1].Value.Trim() }
}
if (-not $env:CI -and $cachedTree -notmatch '/vcpkg_installed$') {   # CI caches the tree in the build directory
    $tree = (Get-SharedVcpkgDir $PSScriptRoot 'mgl') -replace '\\', '/'
    # Every cached <pkg>_DIR names the old tree, so CMake would go on building against it. The objects survive.
    if ($cachedTree -and $cachedTree -ne $tree) {
        Write-Host "Library tree changed, dropping the CMake cache: $cachedTree -> $tree"
        Remove-Item -Force $cacheFile
    }
    $cmakeArgs += "-DVCPKG_INSTALLED_DIR=$tree"
}
& $cmake $cmakeArgs
if ($LASTEXITCODE -ne 0) { Write-Host "CMake configure FAILED" -ForegroundColor Red; exit 1 }

# ── Build (with the SAN-style stale-DLL defenses) ────────────────────────────
$mainCpp = Join-Path $PSScriptRoot "src\MainFO4.cpp"
if (Test-Path $mainCpp) { (Get-Item $mainCpp).LastWriteTime = Get-Date }

$buildLog = Join-Path $buildDir "build_output.log"
& $cmake --build $buildDir --config Release 2>&1 | Tee-Object -FilePath $buildLog
if ($LASTEXITCODE -ne 0) {
    Write-Host "Build FAILED" -ForegroundColor Red
    Select-String -Path $buildLog -Pattern '\berror C\d+|\berror LNK\d+|\bfatal error\b' |
        Select-Object -First 10 | ForEach-Object { Write-Host "  $($_.Line)" -ForegroundColor Red }
    exit 1
}
$hiddenErrors = Select-String -Path $buildLog -Pattern '\berror C\d+|\berror LNK\d+' | Select-Object -First 5
if ($hiddenErrors) {
    Write-Host "Build log contains errors despite exit 0:" -ForegroundColor Red
    $hiddenErrors | ForEach-Object { Write-Host "  $($_.Line)" -ForegroundColor Red }
    exit 1
}

$dll = Join-Path $buildDir "Magelight.dll"
if (-not (Test-Path $dll)) { Write-Host "Magelight.dll missing after build" -ForegroundColor Red; exit 1 }
if ((Get-Item $dll).LastWriteTime -lt $script:BuildStartTime) {
    Write-Host "Magelight.dll is STALE (predates this build) - failing" -ForegroundColor Red
    exit 1
}

# ── Stage a ready-to-install mod layout ──────────────────────────────────────
# stage\F4SE\Plugins\Magelight.dll
# stage\F4SE\Plugins\Magelight\{NAMESPACED Ultralight DLLs, resources\}
#
# COEXISTENCE (field-found 2026-08-31): another Ultralight-based UI host ships
# the same Ultralight module names, and the Windows loader binds imports
# by BASE NAME - whichever host loads "Ultralight.dll" first poisons the other
# with the wrong build (Magelight loaded first alphabetically, and broke it). So our
# copies are RENAMED and every occurrence of the old names inside each binary -
# import descriptors, delay-load descriptors, any literal LoadLibrary strings,
# ASCII and UTF-16 - is patched to the new name. All replacements are
# SAME-LENGTH, so the PE layout is untouched and no code is changed. Longest name first so
# "UltralightCore.dll" is never half-eaten by the "Ultralight.dll" pass.
# Renaming Ultralight's DLLs and rewriting their module-name strings is done
# with the written permission of Ultralight, Inc. That permission is the author's:
# other mods bundle Magelight's files as shipped and never rename or patch Ultralight's DLLs.
# A stage reused from a Skyrim build must not carry its SKSE folder or its AS2 movie into a Fallout 4 install.
Remove-Item (Join-Path $buildDir "stage\SKSE") -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item (Join-Path $buildDir "stage\Interface") -Recurse -Force -ErrorAction SilentlyContinue
$stage = Join-Path $buildDir "stage\F4SE\Plugins"
$rtDir = Join-Path $stage "Magelight"
New-Item -ItemType Directory -Path $rtDir -Force | Out-Null
# AppCore is compiled out (its font loader is built into Magelight.dll): a stage reused from an older build must
# not ship the old copy, which tools\check_stage.ps1 also refuses.
Remove-Item (Join-Path $rtDir "MgACore.dll") -Force -ErrorAction SilentlyContinue

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
public static class MgPatch {
    public static int ReplaceAll(byte[] hay, byte[] from, byte[] to) {
        if (from.Length != to.Length) throw new ArgumentException("length mismatch");
        int count = 0;
        for (int i = 0; i + from.Length <= hay.Length; i++) {
            bool hit = true;
            for (int j = 0; j < from.Length; j++) { if (hay[i + j] != from[j]) { hit = false; break; } }
            if (hit) { Array.Copy(to, 0, hay, i, to.Length); count++; i += from.Length - 1; }
        }
        return count;
    }
}
"@

$renames = [ordered]@{
    "UltralightCore.dll" = "Magelight1Core.dll"
    "Ultralight.dll"     = "Magelight1.dll"
    "WebCore.dll"        = "MgWCore.dll"
}
function Patch-ModuleNames([string]$path) {
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $total = 0
    foreach ($k in $renames.Keys) {
        $v = $renames[$k]
        $total += [MgPatch]::ReplaceAll($bytes, [System.Text.Encoding]::ASCII.GetBytes($k),   [System.Text.Encoding]::ASCII.GetBytes($v))
        $total += [MgPatch]::ReplaceAll($bytes, [System.Text.Encoding]::Unicode.GetBytes($k), [System.Text.Encoding]::Unicode.GetBytes($v))
    }
    [System.IO.File]::WriteAllBytes($path, $bytes)
    Write-Host ("  patched " + (Split-Path $path -Leaf) + " (" + $total + " name refs)")
}

Copy-Item $dll -Destination $stage -Force
Patch-ModuleNames (Join-Path $stage "Magelight.dll")

# The GPU backend rides in the runtime dir (NOT the F4SE plugins root, so F4SE
# never tries to load it as a plugin); its Ultralight import names get the
# same namespacing patch.
$gpuDll = Join-Path $buildDir "MagelightGPU.dll"
if (Test-Path $gpuDll) {
    Copy-Item $gpuDll -Destination $rtDir -Force
    Patch-ModuleNames (Join-Path $rtDir "MagelightGPU.dll")
} else {
    Write-Host "  (MagelightGPU.dll not built - CPU fallback only)" -ForegroundColor Yellow
}

$sdkBin = Join-Path $PSScriptRoot "extern\ultralight\bin"
foreach ($k in $renames.Keys) {
    $dst = Join-Path $rtDir $renames[$k]
    Copy-Item (Join-Path $sdkBin $k) -Destination $dst -Force
    Patch-ModuleNames $dst
}
# Resources: recreate the dir each run — Copy-Item -Recurse onto an EXISTING
# destination nests the source dir inside it (the resources\resources bug).
$resSrc = Join-Path $PSScriptRoot "extern\ultralight\resources"
$resDst = Join-Path $rtDir "resources"
Remove-Item $resDst -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $resDst -Force | Out-Null
Copy-Item (Join-Path $resSrc "*") -Destination $resDst -Recurse -Force
if (-not (Test-Path (Join-Path $resDst "icudt67l.dat"))) {
    Write-Host "resources staging failed (icudt67l.dat missing)" -ForegroundColor Red
    exit 1
}
# Views (milestone 4): the on-disk HTML frontend, loaded via file:/// against
# the runtime dir. Same recreate-first rule as resources.
$viewSrc = Join-Path $PSScriptRoot "views"
$viewDst = Join-Path $rtDir "views"
Remove-Item $viewDst -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $viewDst -Force | Out-Null
# Players get the host's own pages only: gate (the too-old notice),
# keyboard (the VR laser keyboard) and launcher (the mod list). The dev pages - probe (imageProbe:true),
# app + badge (demoViews:true), playground (unreferenced) - stage with -Examples.
foreach ($v in @("gate", "keyboard", "launcher")) { Copy-Item (Join-Path $viewSrc $v) -Destination (Join-Path $viewDst $v) -Recurse -Force }
if ($Examples) {
    foreach ($v in @("probe", "app")) { Copy-Item (Join-Path $viewSrc $v) -Destination (Join-Path $viewDst $v) -Recurse -Force }
    Copy-Item (Join-Path $viewSrc "*.html") -Destination $viewDst -Force
}
# Loose assets land in the runtime dir root.
$assetSrc = Join-Path $PSScriptRoot "assets"
if (Test-Path $assetSrc) {
    Copy-Item (Join-Path $assetSrc "*") -Destination $rtDir -Recurse -Force
}
# The engine menus' blank Scaleform movie -> Data\Interface. interface\magelightfocus.swf is Skyrim's ActionScript 2
# movie, which Fallout 4 cannot load; Fallout 4's is the ActionScript 3 one in interface\fo4 (generated by
# interface\fo4\make_magelightfocus.py, docs/FO4_RESEARCH.md 0.4).
$ifaceDir = Join-Path $buildDir "stage\Interface"
New-Item -ItemType Directory -Path $ifaceDir -Force | Out-Null
Copy-Item (Join-Path $PSScriptRoot "interface\fo4\magelightfocus.swf") -Destination $ifaceDir -Force

Write-Host ""
Write-Host "BUILD OK" -ForegroundColor Green
Write-Host ("  DLL:   " + $dll + "  (" + (Get-Item $dll).LastWriteTime + ")")
# The Papyrus compiler writes the source's full path, the Windows user name and the PC's name into a script's header,
# which the game does not use: the path becomes the file's name and the other two "Magelight", so no download carries them.
# Fallout 4's .pex is little-endian: magic, version (2 bytes), game id (2), time (8), then the three as length + bytes.
function Clear-PexHeader([string]$Path) {
    $b = [IO.File]::ReadAllBytes($Path)
    if ($b.Length -lt 22 -or [BitConverter]::ToUInt32($b, 0) -ne 4200055006) { throw "Not a Fallout 4 .pex: $Path" }
    $at = 16
    foreach ($i in 1..3) {
        $at += 2 + [BitConverter]::ToUInt16($b, $at)
        if ($at + 2 -gt $b.Length) { throw "Unexpected .pex header: $Path" }
    }
    $out = New-Object IO.MemoryStream
    $out.Write($b, 0, 16)
    foreach ($t in @(([IO.Path]::GetFileNameWithoutExtension($Path) + ".psc"), "Magelight", "Magelight")) {
        $tb = [Text.Encoding]::ASCII.GetBytes($t)
        $out.Write([BitConverter]::GetBytes([uint16]$tb.Length), 0, 2)
        $out.Write($tb, 0, $tb.Length)
    }
    $out.Write($b, $at, $b.Length - $at)
    [IO.File]::WriteAllBytes($Path, $out.ToArray())
}

# Papyrus tier: compile papyrus\Magelight.psc -> stage\Scripts\Magelight.pex (+ source) with Fallout 4's own compiler
# (the Creation Kit's). The game folder comes from MAGELIGHT_FO4_DIR, else the game's registry key, else Steam's list
# of library folders - first hit wins. The base sources (Data\Scripts\Source\Base\Base.zip) are extracted once into the
# build directory, never into the game folder. A failed compile fails the build, as upstream's does.
$pcExe = $null
$gameDirs = @()
if ($env:MAGELIGHT_FO4_DIR) { $gameDirs += $env:MAGELIGHT_FO4_DIR }
try {
    $regDir = (Get-ItemProperty 'HKLM:\SOFTWARE\WOW6432Node\Bethesda Softworks\Fallout4' -ErrorAction Stop).'installed path'
    if ($regDir) { $gameDirs += $regDir }
} catch { }
$steamRoots = @("C:\Program Files (x86)\Steam")
try {
    $steamPath = (Get-ItemProperty -Path "HKCU:\Software\Valve\Steam" -Name SteamPath -ErrorAction Stop).SteamPath
    if ($steamPath) { $steamRoots = @($steamPath.Replace('/', '\')) + $steamRoots }
} catch { }
foreach ($steamRoot in $steamRoots) {
    # Join-Path THROWS (under $ErrorActionPreference = Stop) when the drive itself
    # does not exist, so skip absent roots outright.
    if (-not (Test-Path -LiteralPath $steamRoot)) { continue }
    $libs = @($steamRoot)
    $vdf = Join-Path $steamRoot "steamapps\libraryfolders.vdf"
    if (Test-Path -LiteralPath $vdf) {
        foreach ($m in (Select-String -LiteralPath $vdf -Pattern '"path"\s+"([^"]+)"' -AllMatches).Matches) {
            $libs += $m.Groups[1].Value.Replace('\\', '\')
        }
    }
    foreach ($lib in $libs) {
        if (Test-Path -LiteralPath $lib) { $gameDirs += (Join-Path $lib "steamapps\common\Fallout 4") }
    }
}
$pcZip = $null
foreach ($cand in $gameDirs) {
    if (-not (Test-Path -LiteralPath $cand)) { continue }
    $exe = Join-Path $cand "Papyrus Compiler\PapyrusCompiler.exe"
    $zip = Join-Path $cand "Data\Scripts\Source\Base\Base.zip"
    if ((Test-Path -LiteralPath $exe) -and (Test-Path -LiteralPath $zip)) { $pcExe = $exe; $pcZip = $zip; $pcGame = $cand; break }
}
# F4SE's script sources, for the examples' scripts (RegisterForExternalEvent, docs/PAPYRUS.md): MAGELIGHT_F4SE_SCRIPTS,
# else F4SE's install in the game folder (Data\Scripts\Source: its full ScriptObject.psc, beside Base\). Magelight.psc
# does not need them.
$pcF4se = $null
foreach ($cand in @($env:MAGELIGHT_F4SE_SCRIPTS, $(if ($pcExe) { Join-Path $pcGame "Data\Scripts\Source" }))) {
    if (-not $cand) { continue }
    $so = Join-Path $cand "ScriptObject.psc"
    if ((Test-Path -LiteralPath $so) -and (Select-String -LiteralPath $so -Pattern "RegisterForExternalEvent" -Quiet)) { $pcF4se = $cand; break }
}
if ($pcExe) {
    $pcBase = Join-Path $buildDir "papyrus-base"
    if (-not (Test-Path (Join-Path $pcBase "Institute_Papyrus_Flags.flg"))) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        Remove-Item $pcBase -Recurse -Force -ErrorAction SilentlyContinue
        [IO.Compression.ZipFile]::ExtractToDirectory($pcZip, $pcBase)
    }
    $pexDir = Join-Path $buildDir "stage\Scripts"
    $pscDir = Join-Path $buildDir "stage\Scripts\Source\User"
    Remove-Item (Join-Path $buildDir "stage\Source") -Recurse -Force -ErrorAction SilentlyContinue   # Skyrim's layout
    New-Item -ItemType Directory -Path $pexDir, $pscDir -Force | Out-Null
    # Scripts an earlier build staged (an example's, from a -Examples run) go; this build stages its own again.
    Get-ChildItem $pexDir -File -Filter "*.pex" | Remove-Item -Force
    Get-ChildItem $pscDir -File -Filter "*.psc" | Remove-Item -Force
    $psc = Join-Path $PSScriptRoot "papyrus\Magelight.psc"
    $pcLog = Join-Path $buildDir "papyrus_output.log"
    # Fallout 4's compiler takes the script's object name and finds it on the import path (a file path names the
    # object by its folders). Its stderr goes through cmd: under ErrorActionPreference Stop a native command's stderr
    # is a terminating error in PowerShell 5.1.
    cmd /c "`"$pcExe`" Magelight -f=Institute_Papyrus_Flags.flg `"-i=$PSScriptRoot\papyrus;$pcBase`" `"-o=$pexDir`" > `"$pcLog`" 2>&1"
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $pexDir "Magelight.pex"))) {
        Remove-Item (Join-Path $pexDir "Magelight.pex") -Force -ErrorAction SilentlyContinue
        throw "Papyrus compile failed: $psc (see $pcLog)"
    } else {
        Copy-Item $psc -Destination $pscDir -Force
        Clear-PexHeader (Join-Path $pexDir "Magelight.pex")
        Write-Host "  Papyrus: Magelight.pex compiled"
    }
} else {
    Write-Warning "Fallout 4 Papyrus compiler (Creation Kit) not found - Magelight.pex NOT staged"
}
# License texts -> runtime dir\license (NOTICES.txt names each file; the Ultralight EULA
# requires its own text to travel with the runtime). Recreated each run: a reused stage must
# not keep a text this build no longer ships. The zlib text of the SDK platform code
# (MagelightGPU.dll, the font loader) is in THIRD_PARTY_LICENSES.txt.
$licDst = Join-Path $buildDir "stage\F4SE\Plugins\Magelight\license"
Remove-Item $licDst -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $licDst -Force | Out-Null
Copy-Item (Join-Path $PSScriptRoot "LICENSE") -Destination (Join-Path $licDst "LICENSE.txt") -Force
Copy-Item (Join-Path $PSScriptRoot "NOTICES.txt") -Destination $licDst -Force
Copy-Item (Join-Path $PSScriptRoot "THIRD_PARTY_LICENSES.txt") -Destination $licDst -Force
$ulLic = Join-Path $PSScriptRoot "extern\ultralight\license"
if (Test-Path $ulLic) {
    Copy-Item (Join-Path $ulLic "EULA.txt") -Destination $licDst -Force
    Copy-Item (Join-Path $ulLic "LICENSE.txt") -Destination (Join-Path $licDst "Ultralight-LICENSE.txt") -Force
    Copy-Item (Join-Path $ulLic "NOTICES.md") -Destination (Join-Path $licDst "Ultralight-NOTICES.md") -Force
} else { Write-Warning "extern\ultralight\license missing - Ultralight EULA NOT staged" }
# Web Inspector assets (SDK inspector\) -> runtime dir; used only with Magelight.json devMode.
$inspSrc = Join-Path $PSScriptRoot "extern\ultralight\inspector"
if (Test-Path $inspSrc) {
    $inspDst = Join-Path $buildDir "stage\F4SE\Plugins\Magelight\inspector"
    if (Test-Path $inspDst) { Remove-Item $inspDst -Recurse -Force }
    Copy-Item $inspSrc -Destination $inspDst -Recurse -Force
    Write-Host "  Inspector assets staged"
}
# Example manifest mods (examples\<modId>\) -> stage\Magelight\<modId>\ - opt-in:
# A build without -Examples must not carry what an earlier -Examples run staged.
if (-not $Examples) {
    Remove-Item (Join-Path $buildDir "stage\Magelight") -Recurse -Force -ErrorAction SilentlyContinue
}
# The examples' plugins are the only plugins a stage holds: a build stages them again or not at all.
Get-ChildItem (Join-Path $buildDir "stage") -File -Filter "*.esp" -ErrorAction SilentlyContinue | Remove-Item -Force
# they are dev/demo surfaces, not something every user should see.
if ($Examples) {
    $exSrc = Join-Path $PSScriptRoot "examples"
    # The examples whose companion is an SKSE plugin (CommonLibSSE-NG, Data\SKSE\Plugins): their pages do nothing on
    # Fallout 4, so this branch does not stage them. They stay in the tree for upstream merges.
    $exSkip = @("Magelight.CppPanel", "Magelight.InspectTarget")
    $exDirs = @(Get-ChildItem $exSrc -Directory | Where-Object { $exSkip -notcontains $_.Name })
    # Examples with a package.json are Vite projects: build them first (their
    # dist lands inside the example folder, under views/).
    if (Get-Command npm -ErrorAction SilentlyContinue) {
        $exDirs | Where-Object { Test-Path (Join-Path $_.FullName "package.json") } | ForEach-Object {
            Push-Location $_.FullName
            try {
                # Native stderr under ErrorActionPreference=Stop is a TERMINATING
                # error: one failing vite build used to abort the whole stage
                # (examples silently missing, 2026-09-03). Catch it, warn, go on.
                $prevEap = $ErrorActionPreference; $ErrorActionPreference = "Continue"
                if (-not (Test-Path "node_modules")) { & npm install --silent 2>&1 | Out-Null }
                & npm run build --silent 2>&1 | Out-Null
                $rc = $LASTEXITCODE
                $ErrorActionPreference = $prevEap
                if ($rc -ne 0) { Write-Warning ("example {0}: vite build failed (workspace packages built? run npm run build at the repo root)" -f $_.Name) }
                else { Write-Host ("  example {0}: built" -f $_.Name) }
            } catch { Write-Warning ("example {0}: build error - {1}" -f $_.Name, $_.Exception.Message) }
            finally { Pop-Location }
        }
    }
    if (Test-Path $exSrc) {
        $exDst = Join-Path $buildDir "stage\Magelight"
        New-Item -ItemType Directory -Path $exDst -Force | Out-Null
        foreach ($exDir in $exDirs) {
            $exTo = Join-Path $exDst $exDir.Name
            New-Item -ItemType Directory -Path $exTo -Force | Out-Null
            Copy-Item (Join-Path $exDir.FullName "*") -Destination $exTo -Recurse -Force
        }
        # A stage an earlier build filled keeps no skipped example.
        foreach ($skip in $exSkip) { Remove-Item (Join-Path $exDst $skip) -Recurse -Force -ErrorAction SilentlyContinue }
        # An example's Papyrus scripts (examples\<ModId>\papyrus\*.psc, against Magelight.psc) -> stage\Scripts, beside
        # Magelight.pex; package.ps1 moves every script but Magelight's into the examples zip.
        $exDirs | ForEach-Object {
            $exPap = Join-Path $_.FullName "papyrus"
            if (-not (Test-Path $exPap)) { return }
            if (-not $pcExe) { Write-Warning ("example {0}: no Papyrus compiler - its scripts are NOT staged" -f $_.Name); return }
            foreach ($exPsc in (Get-ChildItem $exPap -Filter "*.psc")) {
                $exLog = Join-Path $buildDir ("papyrus_" + $exPsc.BaseName + ".log")
                # F4SE's sources come before the base ones, so its ScriptObject.psc is the one the compiler reads.
                $exImports = @($exPap, (Join-Path $PSScriptRoot "papyrus")) + @($pcF4se | Where-Object { $_ }) + @($pcBase)
                cmd /c "`"$pcExe`" $($exPsc.BaseName) -f=Institute_Papyrus_Flags.flg `"-i=$($exImports -join ';')`" `"-o=$pexDir`" > `"$exLog`" 2>&1"
                if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $pexDir ($exPsc.BaseName + ".pex")))) {
                    $why = if ($pcF4se) { "" } else { " - F4SE's script sources were not found (install F4SE's scripts or set MAGELIGHT_F4SE_SCRIPTS)" }
                    throw ("Papyrus compile failed: {0} (see {1}){2}" -f $exPsc.FullName, $exLog, $why)
                }
                Copy-Item $exPsc.FullName -Destination $pscDir -Force
                Clear-PexHeader (Join-Path $pexDir ($exPsc.BaseName + ".pex"))
                Write-Host ("  example {0}: {1}.pex compiled" -f $_.Name, $exPsc.BaseName)
            }
        }
        # An example's plugin (examples\<ModId>\*.esp) -> the Data root (the stage's root); package.ps1 moves it to the
        # examples zip.
        $exDirs | ForEach-Object {
            Get-ChildItem $_.FullName -File -Filter "*.esp" | ForEach-Object {
                Copy-Item $_.FullName -Destination (Join-Path $buildDir "stage") -Force
                Remove-Item (Join-Path (Join-Path $exDst $_.Directory.Name) $_.Name) -Force -ErrorAction SilentlyContinue
                Write-Host ("  example {0}: {1} staged" -f $_.Directory.Name, $_.Name)
            }
        }
        Get-ChildItem $exDst -Recurse -Directory -Force | Where-Object { $_.Name -in @("node_modules", "src", "scripts", "papyrus", "esp", ".vite") } |
            Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
        Get-ChildItem $exDst -Recurse -File -Force | Where-Object { $_.Name -in @("package.json", "package-lock.json", "vite.config.ts", "tsconfig.json", "index.html") -and $_.Directory.Parent.FullName -eq $exDst } |
            Remove-Item -Force -ErrorAction SilentlyContinue
        Write-Host "  Examples staged -> $exDst"
    }
}
# Folder READMEs are for the repo, not the player's Data folder.
Get-ChildItem (Join-Path $buildDir "stage") -Recurse -File -Filter "README.md" |
    Where-Object { $_.Directory.Name -ne "license" } | Remove-Item -Force
Write-Host ("  Stage: " + (Join-Path $buildDir "stage") + "  (install as a mod / copy into Data)")

# The Cyberpunk host compiles some of src\'s headers (CONTRIBUTING.md): its build and offline test, on request.
if ($Cyberpunk) {
    Write-Host "=== MagelightCP (cyberpunk\) build and view_test ===" -ForegroundColor Cyan
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "cyberpunk\build.ps1") -Test
    if ($LASTEXITCODE -ne 0) { Write-Host "MagelightCP build or view_test FAILED" -ForegroundColor Red; exit 1 }
}
