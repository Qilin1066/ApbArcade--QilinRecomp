@echo off
rem Update APB: double-click. Gets the latest code from GitHub, rebuilds what
rem changed, and starts the game.
setlocal
rem pushd, not cd: a project folder on a network share (\\server\share) gets
rem a drive letter for the build, where cd /d refuses it and the build ran elsewhere.
pushd "%~dp0" || exit /b 1
rem All in one block, read whole before it runs: the pull can rewrite this
rem file, and cmd would go on reading the new one from the old one's place.
(
    powershell -NoProfile -ExecutionPolicy Bypass -File "tools\build-apb.ps1" -Pull -Run
    if errorlevel 1 (
        echo.
        echo The update stopped. The message above says where; copy it.
        pause
    )
    exit /b
)
