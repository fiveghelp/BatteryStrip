@echo off
setlocal
if not defined VCToolsInstallDir (
    echo Run this script in the x64 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Select the x64 target in the Visual Studio developer prompt.
    exit /b 1
)
if not exist "%~dp0build" mkdir "%~dp0build"
pushd "%~dp0build" || exit /b 1
call :build "%~1"
set "buildResult=%errorlevel%"
popd
exit /b %buildResult%

:build
set "compile=cl /nologo /EHsc /utf-8 /std:c++17 /O2 /MT /DUNICODE /D_UNICODE /I..\src"
rc /nologo /i ..\src /fo tray.res ..\src\tray.rc || exit /b 1
%compile% ..\src\readings.cpp ..\src\peripherals.cpp ..\src\widget.cpp ..\src\qk_info.cpp ^
    ..\src\notifications.cpp ..\src\settings.cpp tray.res /Fe:BatteryStrip.exe ^
    /link /Brepro /MANIFEST:EMBED /MANIFESTINPUT:..\src\taskbar.manifest /SUBSYSTEM:WINDOWS ^
    hid.lib BluetoothApis.lib setupapi.lib ole32.lib uuid.lib user32.lib gdi32.lib shell32.lib ^
    gdiplus.lib windowsapp.lib propsys.lib comctl32.lib advapi32.lib || exit /b 1
if /i not "%~1"=="test" exit /b 0

%compile% ..\tests\test-charge-state.cpp || exit /b 1
%compile% ..\tests\check-report.cpp || exit /b 1
%compile% ..\tests\test-peripherals.cpp /link hid.lib || exit /b 1
%compile% ..\tests\test-settings.cpp settings.obj /link advapi32.lib || exit /b 1
%compile% ..\tests\test-menu.cpp settings.obj tray.res /link /SUBSYSTEM:CONSOLE ^
    /ENTRY:mainCRTStartup user32.lib gdi32.lib shell32.lib gdiplus.lib windowsapp.lib advapi32.lib || exit /b 1
for %%t in (test-charge-state check-report test-peripherals test-settings test-menu) do (
    %%t.exe || exit /b 1
)
exit /b 0
