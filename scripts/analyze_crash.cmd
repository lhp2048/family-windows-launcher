@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0analyze_crash.ps1" %*
exit /b %ERRORLEVEL%
