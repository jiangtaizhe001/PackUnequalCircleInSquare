@echo off
setlocal EnableExtensions EnableDelayedExpansion

rem Main P0 ablation experiment: V0 -> V1 -> V2 -> V3, with three workers.
rem Usage: tools\run_lab1.bat [--dry-run]
rem Raw npbench logs are archived as Results\lab1\lab1-V0\run.log ... lab1-V3\run.log.

for %%I in ("%~dp0..") do set "ROOT=%%~fI"
pushd "%ROOT%" >nul 2>&1
if errorlevel 1 (
	echo [error] cannot enter repository root: %ROOT%
	exit /b 1
)

set "PYTHON=python"
if defined LAB1_PYTHON set "PYTHON=%LAB1_PYTHON%"
set "NPBENCH=tools\npbench.py"
set "PROBLEM=PackUnequalCircleInSquare"
set "OUTROOT=Results\lab1"
set "SEED=20261217"
set "JOBS=3"
set "RC=0"
set "DRY_RUN="

if /i "%~1"=="--dry-run" set "DRY_RUN=1"
if "%~1"=="" goto :args_ok
if defined DRY_RUN goto :args_ok
echo Usage: tools\run_lab1.bat [--dry-run]
popd
exit /b 2

:args_ok
set "ORIG_BRANCH="
for /f "delims=" %%B in ('git branch --show-current 2^>nul') do set "ORIG_BRANCH=%%B"
if not defined ORIG_BRANCH (
	echo [error] repository must be on a named branch before starting
	set "RC=1"
	goto :cleanup
)
if not exist "%NPBENCH%" (
	echo [error] missing %NPBENCH%
	set "RC=1"
	goto :cleanup
)

git diff --quiet
if errorlevel 1 (
	echo [error] working tree has unstaged tracked changes; commit or stow them first
	set "RC=1"
	goto :cleanup
)
git diff --cached --quiet
if errorlevel 1 (
	echo [error] index has staged changes; commit or stow them first
	set "RC=1"
	goto :cleanup
)

for %%V in (V0 V1 V2 V3) do (
	git rev-parse --verify --quiet "refs/heads/lab1-%%V" >nul
	if errorlevel 1 (
		echo [error] missing branch lab1-%%V
		set "RC=1"
		goto :cleanup
	)
)

if not exist "%OUTROOT%\" (
	mkdir "%OUTROOT%"
	if errorlevel 1 (
		echo [error] cannot create %OUTROOT%
		set "RC=1"
		goto :cleanup
	)
)

echo [lab1] original branch: !ORIG_BRANCH!
echo [lab1] seed=!SEED! jobs=!JOBS! output=!OUTROOT!
echo [lab1] layers: L0 repeat 5, L1 repeat 10, B repeat 5, T repeat 3
if defined DRY_RUN echo [lab1] DRY RUN: no build, no solve, no log archiving

call :run_version lab1-V0 V0
set "RC=!errorlevel!"
if not "!RC!"=="0" goto :cleanup
call :run_version lab1-V1 V1
set "RC=!errorlevel!"
if not "!RC!"=="0" goto :cleanup
call :run_version lab1-V2 V2
set "RC=!errorlevel!"
if not "!RC!"=="0" goto :cleanup
call :run_version lab1-V3 V3
set "RC=!errorlevel!"
if not "!RC!"=="0" goto :cleanup

echo.
echo [lab1] all four versions finished successfully

:cleanup
if defined ORIG_BRANCH (
	git checkout --quiet "!ORIG_BRANCH!"
	if errorlevel 1 (
		echo [error] failed to restore original branch !ORIG_BRANCH!
		if "!RC!"=="0" set "RC=1"
	) else (
		echo [lab1] restored branch !ORIG_BRANCH!
	)
)
popd
echo [lab1] exit code !RC!
endlocal & exit /b %RC%


:run_version
set "V_BRANCH=%~1"
set "V_TAG=%~2"
set "V_EXE=pucs_lab1_%V_TAG%"
echo.
echo =============================================================
echo [lab1] version %V_TAG%: branch %V_BRANCH%
echo =============================================================
git checkout --quiet "%V_BRANCH%"
if errorlevel 1 (
	echo [error] cannot check out %V_BRANCH%
	exit /b 10
)
for /f "delims=" %%H in ('git rev-parse --short HEAD') do set "V_COMMIT=%%H"
echo [lab1] commit=!V_COMMIT! exe=!V_EXE! seed=!SEED! jobs=!JOBS!

set "RUNLOG=%ROOT%\%PROBLEM%\Submission\%V_EXE%\run.log"
if not defined DRY_RUN (
	rem The four layer invocations append to one per-version log via --keep-log.
	if exist "%RUNLOG%" del /f /q "%RUNLOG%"
	if exist "%RUNLOG%.prev" del /f /q "%RUNLOG%.prev"
	"%PYTHON%" "%NPBENCH%" build "%PROBLEM%" --exe "%V_EXE%" --force --quiet
	if errorlevel 1 (
		echo [error] npbench build failed for %V_BRANCH%
		exit /b 11
	)
)

rem Repeats follow docs/alg1-p0-ablation-plan.md section 5.1; timeouts stay at baseline defaults.
call :run_layer L0 5 "^n(5|6)[is]\.txt$" 20
if errorlevel 1 exit /b 12
call :run_layer L1 10 "^n(7|8|9|10|11|12|13|14|15)[is]\.txt$" 200
if errorlevel 1 exit /b 13
call :run_layer B 5 "^n(16|31|32|40|41)[is]\.txt$" 250
if errorlevel 1 exit /b 14
call :run_layer T 3 "^n(50|60|80|100)[is]\.txt$" 274
if errorlevel 1 exit /b 15

if defined DRY_RUN exit /b 0
if not exist "%RUNLOG%" (
	echo [error] missing raw log: %RUNLOG%
	exit /b 20
)
set "DEST=%ROOT%\%OUTROOT%\lab1-%V_TAG%"
if not exist "%DEST%\" (
	mkdir "%DEST%"
	if errorlevel 1 (
		echo [error] cannot create %DEST%
		exit /b 21
	)
)
copy /Y "%RUNLOG%" "%DEST%\run.log" >nul
if errorlevel 1 (
	echo [error] cannot archive %RUNLOG% to %DEST%\run.log
	exit /b 22
)
> "%DEST%\version.txt" echo branch=%V_BRANCH%
>> "%DEST%\version.txt" echo commit=%V_COMMIT%
>> "%DEST%\version.txt" echo seed=%SEED%
>> "%DEST%\version.txt" echo jobs=%JOBS%
echo [lab1] archived %DEST%\run.log
exit /b 0


:run_layer
set "L_NAME=%~1"
set "L_REPEAT=%~2"
set "L_FILTER=%~3"
set "L_EXPECT=%~4"
echo.
echo [lab1] layer !L_NAME!: repeat=!L_REPEAT! expected cumulative log rows=!L_EXPECT!

if defined DRY_RUN (
	rem --job is the unambiguous argparse abbreviation of npbench's --jobs option.
	"%PYTHON%" "%NPBENCH%" run "%PROBLEM%" --exe "%V_EXE%" --seed %SEED% --repeat !L_REPEAT! --filter "!L_FILTER!" --no-gate --keep-log --job %JOBS% --quiet --dry-run
	exit /b !errorlevel!
)

rem --job is the unambiguous argparse abbreviation of npbench's --jobs option.
"%PYTHON%" "%NPBENCH%" run "%PROBLEM%" --exe "%V_EXE%" --seed %SEED% --repeat !L_REPEAT! --filter "!L_FILTER!" --no-gate --keep-log --job %JOBS% --quiet
set "L_RC=!errorlevel!"
if "!L_RC!"=="1" (
	rem npbench exits 1 when at least one instance has no feasible result; keep those failures in the experiment.
	echo [warn] npbench reported infeasible or missing records for layer !L_NAME!; continuing with raw log
) else if not "!L_RC!"=="0" (
	echo [error] npbench run failed for layer !L_NAME! with exit code !L_RC!
	exit /b !L_RC!
)

if not exist "%RUNLOG%" (
	echo [error] missing raw log: %RUNLOG%
	exit /b 1
)
set "L_LINES=0"
for /f "delims=" %%L in ('type "%RUNLOG%" ^| find /c /v ""') do set "L_LINES=%%L"
if not "!L_LINES!"=="!L_EXPECT!" (
	echo [warn] raw log has !L_LINES! rows; expected !L_EXPECT! cumulative rows
) else (
	echo [lab1] raw log rows: !L_LINES!
)
exit /b 0
