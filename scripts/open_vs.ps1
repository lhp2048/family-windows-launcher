$ErrorActionPreference = "Stop"
$devenv = "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\devenv.exe"
$sln = Join-Path $PSScriptRoot "..\src\FamilyShell.sln"
if (-not (Test-Path $devenv)) {
  Write-Error "VS 2022 devenv not found: $devenv"
}
if (-not (Test-Path $sln)) {
  Write-Error "Solution not found: $sln"
}
Start-Process -FilePath $devenv -ArgumentList "`"$sln`""
