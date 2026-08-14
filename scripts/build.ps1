$ErrorActionPreference = "Stop"
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" `
  -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" |
  Select-Object -First 1
if (-not $msbuild) {
  Write-Error "MSBuild not found"
}
$sln = Join-Path $PSScriptRoot "..\src\FamilyShell.sln"
& $msbuild $sln /p:Configuration=Debug /p:Platform=x64 /m
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Build OK. Run: $(Join-Path $PSScriptRoot '..\src\build\Debug\FamilyShell.App.exe')"
