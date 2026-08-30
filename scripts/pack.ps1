#Requires -Version 5.1
param(
  [string]$Version,
  [switch]$SkipInstaller,
  [switch]$SkipPortable
)

$ErrorActionPreference = "Stop"

function Get-PackVersion {
  $now = Get-Date
  $yy = $now.Year % 100
  $mdd = "{0}{1:d2}" -f $now.Month, $now.Day
  $hhmm = "{0:d2}{1:d2}" -f $now.Hour, $now.Minute
  return "{0}.{1}.{2}" -f $yy, $mdd, $hhmm
}

function Stop-FamilyShellProcesses {
  $names = @("FamilyShell.App", "FamilyShell.Watchdog")
  foreach ($name in $names) {
    $procs = Get-Process -Name $name -ErrorAction SilentlyContinue
    if (-not $procs) { continue }
    Write-Host "Stopping running $name.exe ..."
    $procs | Stop-Process -Force -ErrorAction SilentlyContinue
  }
  Start-Sleep -Milliseconds 400
}

function Find-MSBuild {
  $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
  if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found; install Visual Studio 2022 with MSBuild."
  }
  $msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" |
    Select-Object -First 1
  if (-not $msbuild) {
    throw "MSBuild not found"
  }
  return $msbuild
}

function Find-ISCC {
  $candidates = @(
    (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"),
    (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe"),
    (Join-Path $env:LocalAppData "Programs\Inno Setup 6\ISCC.exe")
  )
  foreach ($p in $candidates) {
    if (Test-Path $p) { return $p }
  }
  $fromPath = Get-Command ISCC.exe -ErrorAction SilentlyContinue
  if ($fromPath) { return $fromPath.Source }
  throw @"
ISCC.exe (Inno Setup 6) not found.
Install from https://jrsoftware.org/isinfo.php
Chinese UI language is bundled in installer\languages\; you do not need the Chinese language pack.
Or pass -SkipInstaller to only build the portable zip.
"@
}

$root = Resolve-Path (Join-Path $PSScriptRoot "..")
$sln = Join-Path $root "src\FamilyShell.sln"
$releaseExe = Join-Path $root "src\build\x64\Release\FamilyShell.App.exe"
$releaseWatchdog = Join-Path $root "src\build\x64\Release\FamilyShell.Watchdog.exe"
$stageDir = Join-Path $root "dist\stage"
$distDir = Join-Path $root "dist"
$iss = Join-Path $root "installer\FamilyShell.iss"

if ([string]::IsNullOrWhiteSpace($Version)) {
  $Version = Get-PackVersion
}
Write-Host "Pack version: $Version"

if ($Version -notmatch '^\d+(\.\d+){1,3}$') {
  throw "Invalid -Version '$Version' (expected like 26.829.0931)"
}
if ($SkipInstaller -and $SkipPortable) {
  throw "Nothing to pack: both -SkipInstaller and -SkipPortable were set."
}

$outSetup = Join-Path $distDir ("FamilyShell-Setup-{0}.exe" -f $Version)
$outZip = Join-Path $distDir ("FamilyShell-Portable-{0}.zip" -f $Version)

Stop-FamilyShellProcesses

$msbuild = Find-MSBuild

# Family Shell links Mx.UI / Mx.Base / mx_d2d / yaml-cpp from MxUI lib\x64\Release.
$mxUiProj = Join-Path $root "3rd-party\MxUI\build\mx_ui.vcxproj"
$mxBaseProj = Join-Path $root "3rd-party\MxUI\build\Mx.Base.vcxproj"
$mxD2dProj = Join-Path $root "3rd-party\MxUI\build\mx_d2d.vcxproj"
foreach ($proj in @($mxBaseProj, $mxD2dProj, $mxUiProj)) {
  if (-not (Test-Path $proj)) {
    throw "MxUI project missing: $proj (configure MxUI CMake build/ first)"
  }
}
Write-Host "Building MxUI Release|x64 ..."
foreach ($proj in @($mxBaseProj, $mxD2dProj, $mxUiProj)) {
  & $msbuild $proj /p:Configuration=Release /p:Platform=x64 /m /v:minimal
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Building Family Shell Release|x64 ..."
& $msbuild $sln /p:Configuration=Release /p:Platform=x64 /m /v:minimal
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (-not (Test-Path $releaseExe)) {
  throw "Release exe missing: $releaseExe"
}
if (-not (Test-Path $releaseWatchdog)) {
  throw "Release watchdog missing: $releaseWatchdog"
}

New-Item -ItemType Directory -Force -Path $distDir | Out-Null
if (Test-Path $stageDir) {
  Remove-Item $stageDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
Copy-Item $releaseExe (Join-Path $stageDir "FamilyShell.App.exe") -Force
Copy-Item $releaseWatchdog (Join-Path $stageDir "FamilyShell.Watchdog.exe") -Force

$portableReadmeSrc = Join-Path $root "installer\portable-readme.txt"
if (-not (Test-Path $portableReadmeSrc)) {
  throw "Missing portable readme: $portableReadmeSrc"
}
Copy-Item $portableReadmeSrc (Join-Path $stageDir "README.txt") -Force

if (-not $SkipPortable) {
  Write-Host "Creating portable zip ..."
  $portableRoot = Join-Path $distDir "portable_stage"
  $portableApp = Join-Path $portableRoot "FamilyShell"
  if (Test-Path $portableRoot) {
    Remove-Item $portableRoot -Recurse -Force
  }
  New-Item -ItemType Directory -Force -Path $portableApp | Out-Null
  Copy-Item (Join-Path $stageDir "*") $portableApp -Force
  if (Test-Path $outZip) {
    Remove-Item $outZip -Force
  }
  Compress-Archive -Path $portableApp -DestinationPath $outZip -CompressionLevel Optimal
  Remove-Item $portableRoot -Recurse -Force
  if (-not (Test-Path $outZip)) {
    throw "Portable zip was not produced: $outZip"
  }
  Write-Host "Portable OK: $outZip"
}

if (-not $SkipInstaller) {
  $iscc = Find-ISCC
  Write-Host "Compiling installer with $iscc ..."
  & $iscc `
    "/DMyAppVersion=$Version" `
    "/DMyAppSource=$stageDir" `
    "/DMyAppOutputDir=$distDir" `
    $iss
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

  if (-not (Test-Path $outSetup)) {
    throw "Setup exe was not produced: $outSetup"
  }
  Write-Host "Setup OK: $outSetup"
}

Write-Host "Pack done."
