@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup_toolchain.ps1" %*
exit /b %ERRORLEVEL%
