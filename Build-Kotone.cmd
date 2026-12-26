@echo off
setlocal
python -B "%~dp0tools\release.py" %*
if errorlevel 1 (
  echo Kotone build failed.
  if "%~1"=="" pause
  exit /b 1
)
