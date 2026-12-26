@echo off
rem Double-click: builds the Telemetry libraries of this folder and puts them where they can stay.
rem
rem It needs Python 3.10 or newer and Qt 6.12, and says what is missing. It asks before it installs
rem anything, and changes no variable, no PATH and no registry. With arguments it asks nothing and
rem closes at its end: Install.bat --to C:\Telemetry, and Install.bat --help for the others.
setlocal DisableDelayedExpansion
title Telemetry libraries

rem Windows' own `py` and `python` can install a Python when they are only asked for one.
set "PYTHON_MANAGER_AUTOMATIC_INSTALL=false"
set "PYLAUNCHER_ALLOW_INSTALL="
set "PYLAUNCHER_ALWAYS_INSTALL="

rem By its variable the path reaches Python whole, whatever letters are in it.
set "TELEMETRY_INSTALL=%~dp0telemetry-ux\packaging\archive\install.py"
set "SETUP=%~dp0telemetry-sdk\CreateClientCode.bat"
set "ENDED=1"
rem A line with `call` is read twice, which would change a %% or a ^ in it: what comes from outside stands in variables, and
rem their names are written so that the second reading puts them in.
set GIVEN=%*
echo.
if not exist "%TELEMETRY_INSTALL%" goto not_unpacked

call :look
if defined FOUND goto start
if defined TOO_OLD (
  echo   Python: only %TOO_OLD% is here; it takes 3.10 or newer. %TOO_OLD% stays.
) else (
  echo   Python: not found. 3.10 or newer is enough.
)
if not "%~1"=="" goto over
echo   You are asked before anything is installed. Press a key for the question.
pause >nul
rem The SDK's own window for it, which downloads nothing before Y.
call "%%SETUP%%" --python-only
call :look
if not defined FOUND goto over
cls
echo.

:start
call %%FOUND%% -I -B -c "import os, runpy; runpy.run_path(os.environ['TELEMETRY_INSTALL'], run_name='__main__')" %%GIVEN%%
set "ENDED=%errorlevel%"

:over
if "%~1"=="" (
  echo.
  echo   Press a key to close this window.
  pause >nul
)
exit /b %ENDED%

:not_unpacked
echo   The rest is not beside this file. Unpack the whole zip file into a folder first,
echo   then start Install.bat there.
goto over

:look
rem Each Python is run and asked: Windows has a python.exe that only opens the Store.
set "FOUND="
set "TOO_OLD="
set TRY=py -3
call :try
set TRY=python
call :try
set TRY=python3
call :try
for /d %%P in ("%LocalAppData%\Programs\Python\Python3*" "%ProgramFiles%\Python3*") do set TRY="%%~P\python.exe"& call :try
exit /b

:try
rem 0: good. 31xx: Python 3.xx is too old. Anything else: there is none.
if defined FOUND exit /b
call %%TRY%% -I -c "import sys; m = sys.version_info[1]; sys.exit(3100 + m if m < 10 else 0)" >nul 2>&1 <nul
set "SAID=%errorlevel%"
if "%SAID%"=="0" set FOUND=%TRY%
if %SAID% geq 3100 if %SAID% leq 3109 if not defined TOO_OLD set "TOO_OLD=3.%SAID:~-1%"
exit /b
