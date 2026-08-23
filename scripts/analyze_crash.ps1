param(
  [string]$DumpPath,
  [ValidateSet("Debug", "Release")]
  [string]$Configuration = "Debug",
  [string]$CdbPath,
  [switch]$SaveLog
)

$ErrorActionPreference = "Stop"

function Resolve-CdbPath {
  param([string]$Explicit)
  if ($Explicit) {
    if (-not (Test-Path -LiteralPath $Explicit)) {
      throw "cdb not found: $Explicit"
    }
    return (Resolve-Path -LiteralPath $Explicit).Path
  }

  $candidates = @(
    "${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe",
    "${env:ProgramFiles}\Windows Kits\10\Debuggers\x64\cdb.exe"
  )
  foreach ($path in $candidates) {
    if (Test-Path -LiteralPath $path) {
      return $path
    }
  }

  $found = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers" -Recurse `
    -Filter cdb.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
  if ($found) {
    return $found
  }

  throw @"
cdb.exe not found. Install Debugging Tools for Windows (Windows SDK component), e.g.:
  ${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe
"@
}

function Resolve-LatestDump {
  param([string]$Explicit, [string]$CrashesDir)
  if ($Explicit) {
    if (-not (Test-Path -LiteralPath $Explicit)) {
      throw "Dump not found: $Explicit"
    }
    return (Resolve-Path -LiteralPath $Explicit).Path
  }

  if (-not (Test-Path -LiteralPath $CrashesDir)) {
    throw "No crash dumps yet. Directory missing: $CrashesDir"
  }

  $latest = Get-ChildItem -LiteralPath $CrashesDir -Filter "*.dmp" -File -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1
  if (-not $latest) {
    throw "No .dmp files in $CrashesDir"
  }
  return $latest.FullName
}

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$crashesDir = Join-Path $env:APPDATA "FamilyShell\crashes"
$appSym = Join-Path $repoRoot "src\build\x64\$Configuration"
$mxuiSym = Join-Path $repoRoot "3rd-party\MxUI\lib\x64\$Configuration"
$symbolPath = "$appSym;$mxuiSym;srv*C:\Symbols*https://msdl.microsoft.com/download/symbols"

$cdb = Resolve-CdbPath -Explicit $CdbPath
$dump = Resolve-LatestDump -Explicit $DumpPath -CrashesDir $crashesDir
$dumpItem = Get-Item -LiteralPath $dump

Write-Host "Analyzing: $($dumpItem.FullName)"
Write-Host "  Time: $($dumpItem.LastWriteTime)"
Write-Host "  Size: $($dumpItem.Length) bytes"
Write-Host "  Symbols: $Configuration ($appSym)"
Write-Host "  cdb: $cdb"
Write-Host ""

$cdbArgs = @(
  "-z", $dump,
  "-y", $symbolPath,
  "-lines",
  "-c", "!analyze -v; .ecxr; kP; q"
)

if ($SaveLog) {
  $logName = [IO.Path]::GetFileNameWithoutExtension($dumpItem.Name) + ".txt"
  $logPath = Join-Path $crashesDir $logName
  Write-Host "Saving log: $logPath"
  & $cdb @cdbArgs 2>&1 | Tee-Object -FilePath $logPath
  exit $LASTEXITCODE
}

& $cdb @cdbArgs
exit $LASTEXITCODE
