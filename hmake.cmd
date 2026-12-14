@echo off
rem Run the Hydrogen Makefile inside the MSYS2 UCRT64 environment.
rem Usage: hmake [make targets and variables], e.g. "hmake test".
rem Git Bash ships a different MSYS runtime; mixing the two hangs builds,
rem so this launches MSYS2 bash from a native process instead.
setlocal
if not defined HYDROGEN_MSYS2_ROOT set "HYDROGEN_MSYS2_ROOT=C:\msys64"
set "MSYSTEM=UCRT64"
set "CHERE_INVOKING=1"
set "HYDROGEN_MAKE_ARGS=%*"
"%HYDROGEN_MSYS2_ROOT%\usr\bin\bash.exe" -lc "make $HYDROGEN_MAKE_ARGS"
exit /b %ERRORLEVEL%
