# Windows development install: build this checkout and run the tray from build-win-release.
# Keep this file ASCII: Windows PowerShell 5.1 reads BOM-less files with the ANSI code page.
# Qt: set $env:QT_PREFIX once; later runs reuse the path stored in the CMake cache.
$ErrorActionPreference = 'Stop'
$repo = $PSScriptRoot
$build = Join-Path $repo 'build-win-release'

$qt = $env:QT_PREFIX
$cache = Join-Path $build 'CMakeCache.txt'
if (-not $qt -and (Test-Path $cache)) {
    $line = Select-String -Path $cache -Pattern '^Qt6_DIR:PATH=(.+)/lib/cmake/Qt6$' | Select-Object -First 1
    if ($line) { $qt = $line.Matches[0].Groups[1].Value }
}
if (-not $qt) { throw 'Set QT_PREFIX to the Qt 6 MSVC folder.' }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

# The running tray locks the executable.
Get-Process gipin -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 1

# A batch file avoids nested quoting between PowerShell and cmd.
$batch = Join-Path $env:TEMP 'gipin-build.cmd'
@(
    '@echo off'
    "call `"$vcvars`" >nul"
    "cmake -S `"$repo`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=`"$qt`" || exit /b 1"
    "cmake --build `"$build`" || exit /b 1"
) | Set-Content -Encoding Default $batch
& $batch
$code = $LASTEXITCODE
Remove-Item $batch
if ($code) { exit $code }

$exe = Join-Path $build 'gipin.exe'
& (Join-Path $qt 'bin\windeployqt.exe') --release --no-translations $exe | Out-Null
if ($LASTEXITCODE) { exit $LASTEXITCODE }

Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name Gipin -Value "`"$exe`" --tray"

# Start in the signed-in desktop session, also when this script runs over SSH.
$action = New-ScheduledTaskAction -Execute $exe -Argument '--tray'
$principal = New-ScheduledTaskPrincipal -UserId ([Security.Principal.WindowsIdentity]::GetCurrent().Name) -LogonType Interactive
Register-ScheduledTask -TaskName GipinStartOnce -Action $action -Principal $principal -Force | Out-Null
Start-ScheduledTask GipinStartOnce
Start-Sleep 3
Unregister-ScheduledTask GipinStartOnce -Confirm:$false
Get-Process gipin | Select-Object Id, SessionId, Path | Format-List
