@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Extract-Objects.ps1"
if errorlevel 1 pause
