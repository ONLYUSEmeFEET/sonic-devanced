@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0test_p1_determinism.ps1" %*
exit /b %ERRORLEVEL%
