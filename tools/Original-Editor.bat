@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Original-Editor.ps1"
if errorlevel 1 (
  echo.
  echo The launcher ran into an error: see mp_tools\launcher_error.txt
  pause
)
