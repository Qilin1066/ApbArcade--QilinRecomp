@echo off
rem Play APB: double-click. Starts the game; the first time (or if it isn't
rem built yet) it builds it first, which takes a while.
setlocal
rem pushd, not cd: a project folder on a network share (\\server\share) gets
rem a drive letter for the build, where cd /d refuses it and the build ran elsewhere.
pushd "%~dp0" || exit /b 1
if exist "build-apb\Release\apb.exe" (
    start "" "build-apb\Release\apb.exe"
    exit /b 0
)
echo APB isn't built yet: building it now. The first build takes 15 to 40 minutes.
echo.
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\build-apb.ps1" -Run
if not "%errorlevel%"=="0" (
    echo.
    echo The build stopped. The message above says where; copy it.
    pause
)
