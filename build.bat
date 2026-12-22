@echo off
rem Builds both programs into bin\. Run from any terminal.
setlocal
cd /d "%~dp0"

where cl >nul 2>nul
if not errorlevel 1 goto havecl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto nocl
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto nocl
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl >nul 2>nul
if errorlevel 1 goto nocl
:havecl

if not defined MSMPI_INC set "MSMPI_INC=%ProgramFiles(x86)%\Microsoft SDKs\MPI\Include\"
if not defined MSMPI_LIB64 set "MSMPI_LIB64=%ProgramFiles(x86)%\Microsoft SDKs\MPI\Lib\x64\"
if not exist "%MSMPI_INC%\mpi.h" goto nompi
if not exist src\sequential_analytics.cpp goto nosrc
if not exist src\mpi_analytics.cpp goto nosrc
if not exist bin mkdir bin

rem /MT puts the C++ runtime inside the exe, so the other laptops do not need it.
rem The dot after MSMPI_INC stops its trailing backslash from escaping the quote.
cl /nologo /EHsc /O2 /MT src\sequential_analytics.cpp /Fo:bin\ /Fe:bin\sequential_analytics.exe
if errorlevel 1 goto failed
cl /nologo /EHsc /O2 /MT src\mpi_analytics.cpp /I "%MSMPI_INC%." /Fo:bin\ /Fe:bin\mpi_analytics.exe /link "%MSMPI_LIB64%\msmpi.lib"
if errorlevel 1 goto failed
echo Build OK. Copy both .exe files from bin\ to C:\mpi on every laptop.
exit /b 0

:nocl
echo ERROR: C++ compiler not found. Install Visual Studio Build Tools with "Desktop development with C++".
exit /b 1
:nompi
echo ERROR: mpi.h not found. Install msmpisdk.msi, then open a new terminal.
exit /b 1
:nosrc
echo ERROR: src\sequential_analytics.cpp or src\mpi_analytics.cpp is missing.
exit /b 1
:failed
echo ERROR: Build failed.
exit /b 1
