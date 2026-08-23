$ErrorActionPreference = "Stop"

function Stop-FamilyShellProcesses {
  $names = @("FamilyShell.App", "FamilyShell.Watchdog")
  foreach ($name in $names) {
    $procs = Get-Process -Name $name -ErrorAction SilentlyContinue
    if (-not $procs) {
      continue
    }
    Write-Host "Stopping running $name.exe ..."
    $procs | Stop-Process -Force -ErrorAction SilentlyContinue
  }
  # Wait briefly so the exe unlocks for the linker.
  Start-Sleep -Milliseconds 400
}

$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" `
  -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" |
  Select-Object -First 1
if (-not $msbuild) {
  Write-Error "MSBuild not found"
}

Stop-FamilyShellProcesses

$sln = Join-Path $PSScriptRoot "..\src\FamilyShell.sln"
& $msbuild $sln /p:Configuration=Debug /p:Platform=x64 /m
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $PSScriptRoot "..\src\build\x64\Debug\FamilyShell.App.exe"
$watchdog = Join-Path $PSScriptRoot "..\src\build\x64\Debug\FamilyShell.Watchdog.exe"
Write-Host "Build OK."
Write-Host "  Watchdog: $watchdog"
Write-Host "  App+WD:   $exe --watchdog"
