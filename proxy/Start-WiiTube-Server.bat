@echo off
title Wii Tube Local Proxy Server
cd /d "%~dp0"
if not exist ".venv\Scripts\python.exe" (
    echo Creating Python venv and installing dependencies...
    python -m venv .venv
    .venv\Scripts\pip.exe install flask yt-dlp requests imageio-ffmpeg
)
echo.
echo === Wii Tube Local Proxy Server ===
echo Full-length H.264/AAC MP4 streaming with 206 byte ranges!
echo Set Proxy Server in Wii Tube Settings to http://YOUR-PC-IP:8080
echo.
set CACHE_DIR=%~dp0cache
set MAX_CACHE_MB=1024
set CACHE_TTL_SEC=1800
set MAX_VIDEO_DURATION_SEC=7200
.venv\Scripts\python.exe server.py
pause
