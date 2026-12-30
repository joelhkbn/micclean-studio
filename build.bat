@echo off
setlocal
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
set "CMAKE=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=both"
if /i "%TARGET%"=="all" set "TARGET=both"

if /i "%TARGET%"=="x64" (
  call :build x64 || exit /b 1
) else if /i "%TARGET%"=="x86" (
  call :build x86 || exit /b 1
) else if /i "%TARGET%"=="both" (
  call :build x64 || exit /b 1
  call :build x86 || exit /b 1
) else (
  echo [build] usage: build.bat [x64^|x86^|both]
  exit /b 1
)

echo [build] selesai: dist\MicClean.exe ^(64-bit^) dan dist\MicClean-x86.exe ^(32-bit^)
exit /b 0

:build
set "ARCH=%~1"
if /i "%ARCH%"=="x64" (
  set "VCVARS=vcvars64.bat"
  set "BDIR=build"
  set "OUT=dist\MicClean.exe"
) else (
  set "VCVARS=vcvars32.bat"
  set "BDIR=build-x86"
  set "OUT=dist\MicClean-x86.exe"
)
call "%VS%\VC\Auxiliary\Build\%VCVARS%" >nul
if errorlevel 1 (
  echo [build] %VCVARS% failed
  exit /b 1
)
"%CMAKE%" -S "%ROOT%" -B "%ROOT%\%BDIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MAKE_PROGRAM="%NINJA%"
if errorlevel 1 (
  echo [build] cmake configure failed - %ARCH%
  exit /b 1
)
"%CMAKE%" --build "%ROOT%\%BDIR%" --config Release
if errorlevel 1 (
  echo [build] build failed - %ARCH%
  exit /b 1
)
echo [build] OK %ARCH% -^> "%ROOT%\%OUT%"
exit /b 0
