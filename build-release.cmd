@echo off
setlocal
cd /d "%~dp0"
if not defined QT_ROOT (
  echo Set QT_ROOT to your Qt 6.10 MSVC x64 kit directory.
  exit /b 1
)
cmake --preset windows-release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release
if errorlevel 1 exit /b %errorlevel%
cmake --build --preset windows-release --parallel 4
if errorlevel 1 exit /b %errorlevel%
"%QT_ROOT%\bin\windeployqt.exe" --release --no-translations "build\release\Silo.exe"
exit /b %errorlevel%
