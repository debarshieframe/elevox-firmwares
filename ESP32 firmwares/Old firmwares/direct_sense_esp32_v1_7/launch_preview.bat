@echo off
setlocal
cd /d "%~dp0"

set PORT=8765

REM Start the mock server if it is not already listening
netstat -ano | findstr ":%PORT% " | findstr "LISTENING" >nul 2>&1
if errorlevel 1 (
  call "%~dp0start_preview.bat"
  if errorlevel 1 exit /b 1
) else (
  echo Preview server already running on port %PORT%.
)

echo Opening http://127.0.0.1:%PORT%/
start "" "http://127.0.0.1:%PORT%/"
exit /b 0
