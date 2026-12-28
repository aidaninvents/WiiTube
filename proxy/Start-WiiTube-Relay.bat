@echo off
title Wii Tube Relay Worker
setlocal

if "%RELAY_URL%"=="" set "RELAY_URL=https://wiitube-proxy-production.up.railway.app"
if "%RELAY_TOKEN%"=="" (
    set /p RELAY_TOKEN="Enter RELAY_TOKEN (matches Railway env var): "
)
if "%RELAY_TOKEN%"=="" (
    echo ERROR: RELAY_TOKEN is required.
    pause
    exit /b 1
)

echo Checking Python dependencies...
py -m pip install --quiet flask requests "yt-dlp[default]"
if errorlevel 1 (
    python -m pip install --quiet flask requests "yt-dlp[default]"
)

echo Starting Wii Tube Relay Worker connected to %RELAY_URL% ...
set "PORT=8787"
py "%~dp0server.py"
if errorlevel 1 (
    python "%~dp0server.py"
)
pause
