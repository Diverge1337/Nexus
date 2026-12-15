@echo off
setlocal EnableExtensions EnableDelayedExpansion
if not defined MINGW_DIR set "MINGW_DIR=C:\mingw32"
cd /d "%~dp0"
echo compiler.bat - building in %CD%
echo.
set "RC=0"
set "OBJ="
set "DO_GUI=1"
set "DLL_ONLY="
if /i "%~1"=="dll"    set "DO_GUI="
if /i "%~1"=="dll"    set "DLL_ONLY=1"
if /i "%~1"=="clean" (
    if exist "build" rmdir /s /q "build"
    if exist "NexusLauncher.exe" del /q "NexusLauncher.exe"
    if exist "Nexus.dll" del /q "Nexus.dll"
    echo Cleaned.
    goto :end
)

if not defined TEMP (
    echo [ERROR] TEMP is not set.
    goto :fail
)
:picktemp
set "OBJ=%TEMP%\NexusWC3-build-%RANDOM%-%RANDOM%"
if exist "%OBJ%" goto :picktemp
mkdir "%OBJ%"
if errorlevel 1 goto :fail
set "OUT=%OBJ%\Nexus.dll"

rem ---- find the compiler -----------------------------------------------------
if exist "%MINGW_DIR%\bin\g++.exe" set "PATH=%MINGW_DIR%\bin;%PATH%"
where g++ >nul 2>&1
if errorlevel 1 (
    echo [ERROR] g++ not found. Set MINGW_DIR at the top of compiler.bat to your WinLibs folder
    echo         ^(the one that contains bin\g++.exe^), or add it to PATH.
    call :install_help
    goto :fail
)

for /f "delims=" %%m in ('g++ -dumpmachine') do set "TARGET=%%m"
if /i not "!TARGET:~0,4!"=="i686" (
    echo [ERROR] g++ targets "!TARGET!" - this needs the i686 ^(32-bit^) WinLibs build.
    echo         Warcraft III / Game.dll is 32-bit, a 64-bit DLL cannot be loaded into it.
    call :install_help
    goto :fail
)
for /f "delims=" %%v in ('g++ -dumpfullversion') do set "GCCVER=%%v"
echo Compiler: g++ !GCCVER! ^(!TARGET!^)

rem ---------- sources --------------
set "MH_SRC=minhook\src\buffer.c minhook\src\hook.c minhook\src\trampoline.c minhook\src\hde\hde32.c"
set "IG_SRC=imgui\imgui.cpp imgui\imgui_draw.cpp imgui\imgui_tables.cpp imgui\imgui_widgets.cpp"
set "IG_SRC=%IG_SRC% imgui\backends\imgui_impl_win32.cpp imgui\backends\imgui_impl_opengl2.cpp"

set "NEED="
set "NEED=NexusMain.cpp wc3_mem.h wc3_mem.cpp camera.h game_patches.h patch.h minhook\include\MinHook.h %MH_SRC% %IG_SRC%"
set "MISSING="
for %%f in (!NEED!) do (
    if not exist "%%f" (
        echo [ERROR] missing %%f
        set "MISSING=1"
    )
)
if defined MISSING goto :fail

rem ------ flags -------
set "CFLAGS=-O2 -DNDEBUG"
set "CXXFLAGS=-std=c++17 -O2 -DNDEBUG -Iimgui -I."
rem Fully static: no libstdc++-6.dll / libgcc_s_dw2-1.dll / libmcfgthread DLL needed next to the game
set "LDFLAGS=-shared -static -static-libgcc -static-libstdc++ -s"
set "LIBS=-lopengl32 -lgdi32 -ldwmapi -limm32 -luser32 -lkernel32 -lpsapi -lshell32 -ladvapi32"

rem ------ MinHook (C) -------
echo.
echo [1/5] Compiling MinHook...
set "OBJS="
for %%f in (%MH_SRC%) do (
    gcc %CFLAGS% -Iminhook\include -c "%%f" -o "%OBJ%\mh_%%~nf.o"
    if errorlevel 1 goto :fail
    set OBJS=!OBJS! "%OBJ%\mh_%%~nf.o"
)

rem ------- Dear ImGui -------
echo [2/5] Compiling Dear ImGui...
for %%f in (%IG_SRC%) do (
    g++ %CXXFLAGS% -c "%%f" -o "%OBJ%\ig_%%~nf.o"
    if errorlevel 1 goto :fail
    set OBJS=!OBJS! "%OBJ%\ig_%%~nf.o"
)

rem ------- the ESP DLL -------
echo [3/5] Compiling NexusMain.cpp, wc3_mem.cpp and linking %OUT%...
if exist "%OUT%" del /q "%OUT%" >nul 2>&1
if exist "%OUT%" (
    echo [ERROR] Can't replace %OUT% - Warcraft III still has it loaded,
    echo         or antivirus is locking it. Close the game and try again.
    goto :fail
)
g++ %CXXFLAGS% -Wall -c NexusMain.cpp -o "%OBJ%\NexusMain.o"
if errorlevel 1 goto :fail
g++ %CXXFLAGS% -Wall -c wc3_mem.cpp -o "%OBJ%\wc3_mem.o"
if errorlevel 1 goto :fail
g++ %LDFLAGS% -o "%OUT%" "%OBJ%\NexusMain.o" "%OBJ%\wc3_mem.o" !OBJS! %LIBS%
if errorlevel 1 goto :fail
call :checkdeps "%OUT%"
echo       OK: %OUT%
if defined DLL_ONLY (
    copy /y "%OUT%" "Nexus.dll" >nul
    if errorlevel 1 goto :fail
    echo       OK: %CD%\Nexus.dll
)

:gui
if not defined DO_GUI goto :done
if not exist "%OUT%" (
    echo [ERROR] %OUT% was not built, so NexusLauncher.exe cannot bundle it.
    goto :fail
)
set "FRAMEWORK=%SystemRoot%\Microsoft.NET\Framework\v4.0.30319"
if not exist "%FRAMEWORK%\csc.exe" set "FRAMEWORK=%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319"
echo Building self-contained NexusLauncher.exe...
"%FRAMEWORK%\csc.exe" /nologo /target:winexe /platform:x86 /out:NexusLauncher.exe ^
    /win32manifest:Launcher\NexusLauncher.manifest /resource:Launcher\Launcher.xaml,Launcher.xaml /resource:"%OUT%",Nexus.dll ^
    /reference:"%FRAMEWORK%\WPF\PresentationFramework.dll" ^
    /reference:"%FRAMEWORK%\WPF\PresentationCore.dll" ^
    /reference:"%FRAMEWORK%\WPF\WindowsBase.dll" /reference:System.Xaml.dll Launcher\Launcher.cs
if errorlevel 1 goto :fail
echo       OK: %CD%\NexusLauncher.exe ^(contains Nexus.dll^)

:done
echo.
echo Build finished.
goto :end

rem ------- warn if a file needs MinGW runtime DLLs -------
:checkdeps
for /f "tokens=3" %%d in ('objdump -p "%~1" ^| findstr /c:"DLL Name"') do (
    echo %%d | findstr /i "libstdc++ libgcc libwinpthread mcfgthread" >nul
    if not errorlevel 1 echo [WARN] %~1 depends on %%d - copy it from "%MINGW_DIR%\bin" next to it
)
exit /b 0

:install_help
echo.
echo Install the required 32-bit WinLibs GCC 16.2.0 toolchain:
echo 1. Open PowerShell as Administrator.
echo 2. Paste this single command:
echo $ErrorActionPreference='Stop'; $zip=Join-Path $env:TEMP 'winlibs-i686.zip'; Invoke-WebRequest 'https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0mcf-14.0.0-ucrt-r3/winlibs-i686-mcf-dwarf-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip' -OutFile $zip; Expand-Archive -LiteralPath $zip -DestinationPath 'C:\' -Force; Remove-Item -LiteralPath $zip
echo 3. Run compiler.bat again.
exit /b 0

:fail
set "RC=1"
echo.
echo [ERROR] Build failed.

:end
if defined OBJ if exist "%OBJ%" rmdir /s /q "%OBJ%"
rem Keep the window open when the script was started by double-click.
set "CMDL=!cmdcmdline!"
if /i not "!CMDL:%~nx0=!"=="!CMDL!" (
    echo.
    pause
)
exit /b %RC%
