@echo off
rem Updates Release\: builds, tests, then installs
rem   Release\Win   : Hub, RemoteHub, Launcher, Loopback, Server and steam_api64.dll
rem   Release\Linux : the same for Linux (.so, libsteam_api.so), built in WSL
rem A double-click is enough. Stops at the first error.
setlocal
cd /d "%~dp0"

echo === Windows ===
if not exist "build\host\CMakeCache.txt" (
    echo build\host is not configured. First run the configure command from the README
    echo with -DSTEAMWORKS_SDK=path\to\sdk, then run this file again.
    goto fail
)
rem The same cmake as the one that configured build\host.
for /f "tokens=2* delims==" %%C in ('findstr /b "CMAKE_COMMAND:INTERNAL=" "build\host\CMakeCache.txt"') do set "CMAKE=%%C"
set "CTEST=%CMAKE:cmake.exe=ctest.exe%"
"%CMAKE%" --build build\host --config Release || goto fail
"%CTEST%" --test-dir build\host -C Release --output-on-failure || goto fail
"%CMAKE%" --install build\host --config Release --prefix Release\Win || goto fail

echo.
echo === Linux (WSL) ===
wsl -e sh ./update-release.sh || goto fail

echo.
echo Release is up to date.
pause
exit /b 0

:fail
echo.
echo FAILED: Release is not up to date, see the message above.
pause
exit /b 1
