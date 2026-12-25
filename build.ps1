#requires -Version 5.1
<#
.SYNOPSIS
    Builds neverlose.dll (with the embedded Rust server) and the loader, then
    lays both out in ./build the way the loader expects to find them.

.DESCRIPTION
    Produces:

        build\injector.exe                    GUI loader / injector
        build\versions.json                   version catalog (bundled copy)
        build\versions\<id>\neverlose.dll     one folder per build
        build\versions\<id>\BUILD.txt         what it is, where it came from, sha256

        injector.exe resolves versions.json and versions\ relative to itself.

    With -PublishRoot the same run also refreshes the publishable layout in the
    repository root, which is what the CI commits:

        injector.exe                          GUI loader / injector
        neverlose.dll                         the cheat DLL, next to the loader
        versions.json                         catalog the loader and the cloud read
        SHA256SUMS                            hashes of both binaries

    Those four files are gitignored; CI stages them with git add -f.

.PARAMETER Configuration
    Release (default) or Debug. Debug builds of the DLL link the same
    i686-pc-windows-msvc staticlib; the CI only ships Release.

.PARAMETER VersionId
    Folder name under build\versions for the DLL produced by this run. Must match
    the "id" of the entry in versions.json when you want the loader to treat it as
    the published build of that version.

.EXAMPLE
    pwsh -File build.ps1
    pwsh -File build.ps1 -Configuration Debug -VersionId current
    pwsh -File build.ps1 -PublishRoot      # also refresh the repo-root layout
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [string]$VersionId = 'current',
    [switch]$SkipLoader,
    [switch]$SkipDll,
    [switch]$PublishRoot
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$buildDir = Join-Path $root 'build'
$versionsDir = Join-Path $buildDir 'versions'
$rustTarget = 'i686-pc-windows-msvc'

function Write-Step([string]$Text) {
    Write-Host ''
    Write-Host "== $Text" -ForegroundColor Cyan
}

function Require-Command([string]$Name, [string]$Hint) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "$Name was not found on PATH. $Hint"
    }
}

function Find-FirstExisting([string[]]$Candidates) {
    foreach ($candidate in $Candidates) {
        if ($candidate -and (Test-Path $candidate)) { return (Resolve-Path $candidate).Path }
    }
    return $null
}

# ---------------------------------------------------------------- prerequisites
Require-Command 'cargo' 'Install Rust (rustup) and re-open the shell.'
Require-Command 'rustup' 'Install Rust through rustup so the i686 target can be added.'

$installedTargets = (& rustup target list --installed) -join ' '
if ($installedTargets -notmatch [regex]::Escape($rustTarget)) {
    throw "The Rust target '$rustTarget' is missing. Run: rustup target add $rustTarget"
}

$msbuild = Find-FirstExisting @(
    (Get-Command msbuild -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -ErrorAction SilentlyContinue),
    "$env:ProgramFiles\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\MSBuild.exe",
    "$env:ProgramFiles\Microsoft Visual Studio\2022\Professional\MSBuild\Current\Bin\MSBuild.exe",
    "$env:ProgramFiles\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe",
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe"
)
if (-not $SkipDll -and -not $msbuild) {
    throw 'MSBuild.exe was not found. Install Visual Studio Build Tools with the C++ workload.'
}

New-Item -ItemType Directory -Force $buildDir | Out-Null
New-Item -ItemType Directory -Force $versionsDir | Out-Null

# ------------------------------------------------------------------- cheat DLL
$dllSource = $null
if ($SkipDll) {
    $dllSource = Find-FirstExisting @(
        "$root\Release\neverlose.dll",
        "$root\neverlose\Release\neverlose.dll"
    )
    if (-not $dllSource) { throw 'SkipDll was used but no previously built neverlose.dll was found.' }
    Write-Step "Reusing $dllSource"
} else {
    Write-Step "Building neverlose.dll ($Configuration|x86, embedded Rust server)"
    & $msbuild (Join-Path $root 'neverlose.sln') /m /nologo `
        "/p:Configuration=$Configuration" '/p:Platform=x86' `
        '/p:PlatformToolset=v145' '/p:WindowsTargetPlatformVersion=10.0'
    if ($LASTEXITCODE -ne 0) { throw "msbuild failed with exit code $LASTEXITCODE" }

    $dllSource = Find-FirstExisting @(
        "$root\$Configuration\neverlose.dll",
        "$root\neverlose\$Configuration\neverlose.dll"
    )
    if (-not $dllSource) { throw 'msbuild reported success but neverlose.dll was not produced.' }
}

# ---------------------------------------------------------------------- loader
$loaderExe = $null
if ($SkipLoader) {
    $loaderExe = Find-FirstExisting @("$root\loader\build\$Configuration\injector.exe")
    if (-not $loaderExe) { throw 'SkipLoader was used but no previously built injector.exe was found.' }
} else {
    Require-Command 'cmake' 'Install CMake 3.23+ or use the Visual Studio CMake integration.'
    Write-Step 'Configuring the loader (CMake)'
    & cmake --preset default -S (Join-Path $root 'loader')
    if ($LASTEXITCODE -ne 0) { throw "cmake configure failed with exit code $LASTEXITCODE" }

    Write-Step "Building injector.exe ($Configuration)"
    & cmake --build (Join-Path $root 'loader\build') --config $Configuration
    if ($LASTEXITCODE -ne 0) { throw "cmake build failed with exit code $LASTEXITCODE" }

    $loaderExe = Find-FirstExisting @("$root\loader\build\$Configuration\injector.exe")
    if (-not $loaderExe) { throw 'The loader build did not produce injector.exe.' }
}

# --------------------------------------------------------------------- assemble
Write-Step "Assembling $buildDir"
Copy-Item $loaderExe (Join-Path $buildDir 'injector.exe') -Force

$manifestSource = Find-FirstExisting @(
    (Join-Path $root 'loader\data\versions.json'),
    (Join-Path $root 'versions.json')
)
if (-not $manifestSource) { throw 'versions.json was not found in loader\data or the repository root.' }
Copy-Item $manifestSource (Join-Path $buildDir 'versions.json') -Force

if ($VersionId -notmatch '^[A-Za-z0-9._-]+$') {
    throw "VersionId '$VersionId' contains characters the loader sanitizes away. Use [A-Za-z0-9._-]."
}
$versionDir = Join-Path $versionsDir $VersionId
New-Item -ItemType Directory -Force $versionDir | Out-Null
Copy-Item $dllSource (Join-Path $versionDir 'neverlose.dll') -Force

$commit = (& git -C $root rev-parse --short HEAD 2>$null)
if (-not $commit) { $commit = 'unknown' }
$sha = (Get-FileHash (Join-Path $versionDir 'neverlose.dll') -Algorithm SHA256).Hash.ToLowerInvariant()

$buildInfo = @"
version id : $VersionId
label      : $Configuration build from $commit
built at   : $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')
source dll : $dllSource
sha256     : $sha
cloud dir  : <CS:GO install>\nl   (override with NL_CLOUD_PATH)
published  : repository root (injector.exe + neverlose.dll) when -PublishRoot is used
"@
Set-Content -Path (Join-Path $versionDir 'BUILD.txt') -Value $buildInfo -Encoding utf8

# ------------------------------------------------------------ publish layout
# The repository root is the download layout: injector.exe and neverlose.dll sit
# side by side, versions.json describes them and SHA256SUMS pins both.
if ($PublishRoot) {
    Write-Step 'Refreshing the repository-root release layout'
    Copy-Item $loaderExe (Join-Path $root 'injector.exe') -Force
    Copy-Item $dllSource (Join-Path $root 'neverlose.dll') -Force
    Copy-Item $manifestSource (Join-Path $root 'versions.json') -Force

    $rootDllSha = (Get-FileHash (Join-Path $root 'neverlose.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    $rootExeSha = (Get-FileHash (Join-Path $root 'injector.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
    @(
        "$rootDllSha  neverlose.dll"
        "$rootExeSha  injector.exe"
    ) | Set-Content (Join-Path $root 'SHA256SUMS') -Encoding ascii

    Write-Host "  $root\injector.exe   $rootExeSha"
    Write-Host "  $root\neverlose.dll  $rootDllSha"
}

Write-Host ''
Write-Host 'Done:' -ForegroundColor Green
Write-Host "  $buildDir\injector.exe"
Write-Host "  $buildDir\versions.json"
Write-Host "  $versionDir\neverlose.dll  ($sha)"
if ($PublishRoot) {
    Write-Host "  $root\injector.exe + neverlose.dll + versions.json + SHA256SUMS"
}
Write-Host ''
Write-Host 'Run build\injector.exe (or injector.exe in the repository root); pick a version in the product card and press Load.' -ForegroundColor Gray
