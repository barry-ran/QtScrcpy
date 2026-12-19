@echo off
setlocal EnableExtensions DisableDelayedExpansion

set "SNDCPY_PORT=28200"
set "SNDCPY_APK=%~dp0sndcpy.apk"
set "SNDCPY_ADB=%~dp0adb.exe"
set "SNDCPY_TARGET="
if defined QTSCRCPY_SNDCPY_ADB set "SNDCPY_ADB=%QTSCRCPY_SNDCPY_ADB%"
if not "%~1"=="" set "SNDCPY_TARGET=-s "%~1""
if not "%~2"=="" set "SNDCPY_PORT=%~2"

if not exist "%SNDCPY_ADB%" (
    >&2 echo ADB executable was not found.
    exit /b 1
)

"%SNDCPY_ADB%" %SNDCPY_TARGET% get-state | "%SystemRoot%\System32\findstr.exe" /x /c:"device" >nul
if errorlevel 1 (
    >&2 echo The selected ADB device is not ready. Check USB debugging authorization and retry.
    exit /b 1
)

"%SNDCPY_ADB%" %SNDCPY_TARGET% shell pm path com.rom1v.sndcpy | "%SystemRoot%\System32\findstr.exe" /b /c:"package:" >nul
if not errorlevel 1 goto :installed
if not exist "%SNDCPY_APK%" (
    >&2 echo The bundled sndcpy APK was not found.
    exit /b 1
)

echo Installing sndcpy...
"%SNDCPY_ADB%" %SNDCPY_TARGET% install -t -r -g "%SNDCPY_APK%"
if errorlevel 1 goto :error

:installed
if /i "%~3"=="--install-only" (
    echo sndcpy is installed.
    exit /b 0
)

"%SNDCPY_ADB%" %SNDCPY_TARGET% shell appops set com.rom1v.sndcpy PROJECT_MEDIA allow
if errorlevel 1 echo Approve the Android audio capture prompt if it appears.

echo Forwarding audio port %SNDCPY_PORT%...
"%SNDCPY_ADB%" %SNDCPY_TARGET% forward tcp:%SNDCPY_PORT% localabstract:sndcpy
if errorlevel 1 goto :error

REM Android can report an activity launch error while am still exits with code zero.
set "SNDCPY_START_LOG=%TEMP%\qtscrcpy-sndcpy-%RANDOM%-%RANDOM%.log"
"%SNDCPY_ADB%" %SNDCPY_TARGET% shell am start -S -W -n com.rom1v.sndcpy/.MainActivity >"%SNDCPY_START_LOG%" 2>&1
set "SNDCPY_EXIT=%errorlevel%"
type "%SNDCPY_START_LOG%"
if "%SNDCPY_EXIT%"=="0" (
    "%SystemRoot%\System32\findstr.exe" /x /c:"Status: ok" "%SNDCPY_START_LOG%" >nul
    if errorlevel 1 set "SNDCPY_EXIT=1"
)
del "%SNDCPY_START_LOG%" >nul 2>&1
if not "%SNDCPY_EXIT%"=="0" (
    "%SNDCPY_ADB%" %SNDCPY_TARGET% forward --remove tcp:%SNDCPY_PORT% >nul 2>&1
    >&2 echo Android did not confirm that the sndcpy activity started.
    exit /b %SNDCPY_EXIT%
)

echo sndcpy activity launched. Waiting for audio is handled by QtScrcpy.
exit /b 0

:error
set "SNDCPY_EXIT=%errorlevel%"
>&2 echo sndcpy setup failed with exit code %SNDCPY_EXIT%.
exit /b %SNDCPY_EXIT%
