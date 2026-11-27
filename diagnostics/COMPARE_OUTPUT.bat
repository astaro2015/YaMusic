@echo off
setlocal
if "%~6"=="" (
 echo Usage: COMPARE_OUTPUT.bat OFF.wav ON.wav expected_dB start_off_s start_on_s duration_s [log_path]
 exit /b 2
)
set "LOG=%~7"
if not defined LOG set "LOG=%~dp1YaMusic-output-measurement.log"
if exist "%LOG%" (
 echo Log already exists. Choose a new log path.
 exit /b 1
)
where py >nul 2>nul
if errorlevel 1 (set "PY=python") else (set "PY=py -3")
%PY% "%~dp0..\scripts\measure_output.py" --off "%~1" --on "%~2" --expected-db "%~3" --start-off "%~4" --start-on "%~5" --seconds "%~6" --log "%LOG%"
exit /b %errorlevel%
