@echo off
setlocal
set "PATH=D:\mingw64\bin;%PATH%"
set "PYTHONIOENCODING=utf-8"
cd /d "%~dp0..\..\.."
python -u docs\alg1-p2-ablation-data\scripts\run_all_stages.py --jobs 3 --fresh %*
set "RC=%ERRORLEVEL%"
echo.
echo [run_all_stages.bat] exit code = %RC%
exit /b %RC%
