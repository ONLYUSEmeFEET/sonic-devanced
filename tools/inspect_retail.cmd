@echo off
setlocal
set "ROOT=%~dp0.."
python "%~dp0e32_inspect_lift.py" "%ROOT%\reference\sonicn\retail_v1.0.14\system\apps\sonicn\sonicn.app" ^
  -o "%ROOT%\build\sonicn_retail_v1.0.14.elf" ^
  --compare "%ROOT%\reference\sonicn\prototype_v1.0.1\SYSTEM\APPS\SONICN\SONICN.APP" %*
exit /b %ERRORLEVEL%
