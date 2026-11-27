@echo off
setlocal
cd /d "%~dp0"

set PORT=8765
set PIDFILE=%~dp0.preview.pid

netstat -ano | findstr ":%PORT% " | findstr "LISTENING" >nul 2>&1
if not errorlevel 1 (
  echo Preview server already running on port %PORT%.
  echo Open http://127.0.0.1:%PORT%/  or run launch_preview.bat
  exit /b 0
)

where python >nul 2>&1
if errorlevel 1 (
  echo ERROR: python not found on PATH.
  exit /b 1
)

if not exist "direct_sense_preview.py" (
  echo ERROR: direct_sense_preview.py not found in %cd%
  exit /b 1
)
if not exist "direct_sense_esp32_v1_5.ino" (
  echo ERROR: direct_sense_esp32_v1_5.ino not found in %cd%
  exit /b 1
)

echo Starting Direct Sense mock preview on http://127.0.0.1:%PORT%/
start "Direct Sense Preview" cmd /k python direct_sense_preview.py

timeout /t 2 /nobreak >nul
for /f "tokens=5" %%P in ('netstat -ano ^| findstr ":%PORT% " ^| findstr "LISTENING"') do (
  echo %%P>"%PIDFILE%"
  echo Server PID %%P  (saved to .preview.pid)
  goto :done
)
echo WARNING: server did not bind to port %PORT% yet. Check the Preview window for errors.
:done
exit /b 0
