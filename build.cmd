@echo off
rem 4D CASE HYBRID X - builds the four apps from the source in this folder. Double-click, or: build.cmd [4DCASE] [4DCASE_CFD] [4DCASE_RENDERING] [4DCASE_HUB]
setlocal
set BUILD_RESULT=1
cd /d "%~dp0"
title 4D CASE HYBRID X - build
rem with UCRT64_BIN (the ucrt64\bin folder of a compiler without the rest of MSYS2) the bash of Git for Windows does the work
if defined UCRT64_BIN if exist "%ProgramFiles%\Git\bin\bash.exe" goto git
if not defined MSYS2_ROOT set "MSYS2_ROOT=C:\msys64"
if exist "%MSYS2_ROOT%\usr\bin\bash.exe" goto build
echo.
echo  The build needs MSYS2, a free compiler package for Windows (https://www.msys2.org).
echo  It is not in %MSYS2_ROOT%. With MSYS2 in another folder: set MSYS2_ROOT=that folder, and start again.
echo.
choice /m "Install MSYS2 now with winget"
if errorlevel 2 goto end
winget install --id MSYS2.MSYS2 -e
if not exist "%MSYS2_ROOT%\usr\bin\bash.exe" (echo  MSYS2 was not installed. & goto end)
:build
set MSYSTEM=UCRT64
set CHERE_INVOKING=1
"%MSYS2_ROOT%\usr\bin\bash.exe" -lc "bash build/build.sh %*"
set BUILD_RESULT=%ERRORLEVEL%
goto result
:git
set NO_PACMAN=1
"%ProgramFiles%\Git\bin\bash.exe" -c "bash build/build.sh %*"
set BUILD_RESULT=%ERRORLEVEL%
:result
if not "%BUILD_RESULT%"=="0" echo.& echo  The build stopped with an error. The lines above say where.
:end
echo.
if not defined C4D_NO_PAUSE pause
exit /b %BUILD_RESULT%
