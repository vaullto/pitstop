@echo off
rem Builds Pitstop, puts it on the PATH and gives /pitstop to the coding agents on this computer.
rem To update, run `git pull` here and then this again.
setlocal
set "cmake="
cd /d "%~dp0"
set "to=%LOCALAPPDATA%\Pitstop"
rem Visual Studio brings a CMake of its own, which is not on the PATH.
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for %%i in (cmake.exe) do set "cmake=%%~$PATH:i"
if not defined cmake for /f "delims=" %%i in ('vswhere -latest -products * -find **\CMake\bin\cmake.exe') do set "cmake=%%i"
if not defined cmake goto failed
echo pitstop: building, this takes less than a minute
"%cmake%" -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >build.log 2>&1
if errorlevel 1 goto failed
"%cmake%" --build build --config Release >>build.log 2>&1
if errorlevel 1 goto failed
rem A copy that is running cannot be replaced, but it can be moved out of the way.
if exist "%to%\bin\pitstop.exe" move /y "%to%\bin\pitstop.exe" "%to%\bin\pitstop.old" >nul
"%cmake%" --install build --config Release --prefix "%to%" >>build.log 2>&1
if errorlevel 1 goto failed
powershell -NoProfile -ExecutionPolicy Bypass -Command "$b = Join-Path $env:LOCALAPPDATA 'Pitstop\bin'; $p = (Get-Item 'HKCU:\Environment').GetValue('Path', '', 'DoNotExpandEnvironmentNames'); if (($p -split ';') -notcontains $b) { $n = ($b + ';' + $p).TrimEnd(';'); Set-ItemProperty -Path 'HKCU:\Environment' -Name Path -Value $n -Type ExpandString; [Environment]::SetEnvironmentVariable('PITSTOP', $null, 'User') }"
"%to%\bin\pitstop.exe" plugin
"%to%\bin\pitstop.exe" --version
echo pitstop: it is on the PATH of every terminal and app that starts from now on
exit /b 0
:failed
type build.log 2>nul
echo.
echo pitstop: this did not work. It needs Visual Studio or its Build Tools with "Desktop development with C++"
exit /b 1
