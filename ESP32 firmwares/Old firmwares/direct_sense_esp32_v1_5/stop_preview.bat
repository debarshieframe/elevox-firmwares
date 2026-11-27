@echo off
setlocal
cd /d "%~dp0"

set PORT=8765
set PIDFILE=%~dp0.preview.pid
set KILLED=0

echo Stopping Direct Sense mock preview on port %PORT%...

REM Prefer PID saved by start_preview.bat
if exist "%PIDFILE%" (
  set /p PID=<"%PIDFILE%"
  if defined PID (
    taskkill /F /PID %PID% >nul 2>&1
    if not errorlevel 1 (
      echo Stopped PID %PID% from .preview.pid
      set KILLED=1
    )
  )
  del "%PIDFILE%" >nul 2>&1
)

REM Also clear anything still listening on the preview port
for /f "tokens=5" %%P in ('netstat -ano ^| findstr ":%PORT% " ^| findstr "LISTENING"') do (
  taskkill /F /PID %%P >nul 2>&1
  if not errorlevel 1 (
    echo Stopped PID %%P on port %PORT%
    set KILLED=1
  )
)

if "%KILLED%"=="0" (
  echo No preview server was listening on port %PORT%.
) else (
  echo Preview server ended.
)
exit /b 0
