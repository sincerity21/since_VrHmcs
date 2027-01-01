@echo off
setlocal EnableExtensions

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

set "AC7_IMAGE=%~1"
set "BUILD_DIR=%ROOT%\build"
set "DIST_MOD=%ROOT%\dist\VrHmcs"
set "DIST_SCRIPTS=%DIST_MOD%\Scripts"
set "DIST_UEVR=%ROOT%\dist\UEVR\plugins"

if not defined VSCMD_VER call "C:\Program Files (x86)\Microsoft Visual Studio 14.0\VC\vcvarsall.bat" amd64 10.0.22621.0
if errorlevel 1 goto :fail_env

set "RC_EXE=C:\Program Files (x86)\Windows Kits\10\bin\10.0.22621.0\x64\rc.exe"
if not exist "%RC_EXE%" set "RC_EXE=rc"

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%DIST_MOD%" mkdir "%DIST_MOD%"
if not exist "%DIST_SCRIPTS%" mkdir "%DIST_SCRIPTS%"
if not exist "%DIST_UEVR%" mkdir "%DIST_UEVR%"

set "CXXFLAGS=/nologo /c /O2 /MT /W4 /WX /EHsc /GR- /GS /GF /Gy /DAC7_ENABLE_PORTABLE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS"
set "LINKFLAGS=/nologo /DLL /MACHINE:X64 /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /INCREMENTAL:NO"

echo [1/5] Compiling VrHmcs.dll [Post-Top Gun Version-Safe] ...
cl %CXXFLAGS% /I"%ROOT%\src" /Fo"%BUILD_DIR%\vr_hmcs.obj" "%ROOT%\src\vr_hmcs.cpp"
if errorlevel 1 goto :fail_build
cl %CXXFLAGS% /I"%ROOT%\src" /Fo"%BUILD_DIR%\dllmain.obj" "%ROOT%\src\dllmain.cpp"
if errorlevel 1 goto :fail_build
"%RC_EXE%" /nologo /fo"%BUILD_DIR%\version.res" "%ROOT%\src\version.rc"
if errorlevel 1 goto :fail_build
link %LINKFLAGS% /DEF:"%ROOT%\src\VrHmcs.def" /OUT:"%DIST_MOD%\VrHmcs.dll" /IMPLIB:"%BUILD_DIR%\VrHmcs.lib" "%BUILD_DIR%\vr_hmcs.obj" "%BUILD_DIR%\dllmain.obj" "%BUILD_DIR%\version.res" kernel32.lib
if errorlevel 1 goto :fail_build

echo [2/5] Compiling VrHmcs_uevr.dll ...
cl %CXXFLAGS% /I"%ROOT%\include" /I"%ROOT%\src" /Fo"%BUILD_DIR%\vr_hmcs_uevr.obj" "%ROOT%\uevr_plugin\vr_hmcs_uevr.cpp"
if errorlevel 1 goto :fail_build
"%RC_EXE%" /nologo /fo"%BUILD_DIR%\version_uevr.res" "%ROOT%\uevr_plugin\version_uevr.rc"
if errorlevel 1 goto :fail_build
link %LINKFLAGS% /OUT:"%DIST_UEVR%\VrHmcs_uevr.dll" /IMPLIB:"%BUILD_DIR%\VrHmcs_uevr.lib" "%BUILD_DIR%\vr_hmcs_uevr.obj" "%BUILD_DIR%\version_uevr.res" kernel32.lib
if errorlevel 1 goto :fail_build

echo [3/5] Staging UE4SS mod files and release README.txt into dist\ ...
copy /Y "%ROOT%\ue4ss\Mods\VrHmcs\enabled.txt" "%DIST_MOD%\enabled.txt" >nul
if errorlevel 1 goto :fail_stage
copy /Y "%ROOT%\ue4ss\Mods\VrHmcs\VrHmcs.ini" "%DIST_MOD%\VrHmcs.ini" >nul
if errorlevel 1 goto :fail_stage
copy /Y "%ROOT%\ue4ss\Mods\VrHmcs\Scripts\main.lua" "%DIST_SCRIPTS%\main.lua" >nul
if errorlevel 1 goto :fail_stage
if exist "%DIST_MOD%\README.md" del /Q "%DIST_MOD%\README.md" >nul
copy /Y "%ROOT%\README.txt" "%ROOT%\dist\README.txt" >nul
if errorlevel 1 goto :fail_stage

echo [4/5] Compiling offline unit and portable parity tests (test_core.exe) ...
cl %CXXFLAGS% /I"%ROOT%\src" /Fo"%BUILD_DIR%\test_core.obj" "%ROOT%\tests\test_core.cpp"
if errorlevel 1 goto :fail_build
link /nologo /MACHINE:X64 /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /INCREMENTAL:NO /OUT:"%BUILD_DIR%\test_core.exe" "%BUILD_DIR%\test_core.obj" kernel32.lib
if errorlevel 1 goto :fail_build

echo [5/5] Running offline unit and portable parity tests ...
if "%AC7_IMAGE%"=="" goto :run_tests_no_img
"%BUILD_DIR%\test_core.exe" "%AC7_IMAGE%"
if errorlevel 1 goto :fail_test
goto :done

:run_tests_no_img
"%BUILD_DIR%\test_core.exe"
if errorlevel 1 goto :fail_test

:done
echo.
echo === Build and offline tests SUCCEEDED ===
exit /b 0

:fail_env
echo ERROR: Failed to initialize Visual Studio 14.0 x64 environment.
exit /b 1

:fail_build
echo ERROR: Build failed.
exit /b 1

:fail_stage
echo ERROR: Staging files into dist\ failed.
exit /b 1

:fail_test
echo ERROR: Offline tests failed.
exit /b 1
