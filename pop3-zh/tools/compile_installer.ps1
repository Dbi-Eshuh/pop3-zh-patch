$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$cxx = Join-Path $root 'toolchain/llvm-mingw-20261020-msvcrt-i686/bin/i686-w64-mingw32-clang++.exe'
$windres = Join-Path (Split-Path $cxx) 'i686-w64-mingw32-windres.exe'
& $windres -I (Join-Path $root 'src/installer') (Join-Path $root 'src/installer/installer.rc') -O coff -o (Join-Path $root 'build/installer-res.o')
if ($LASTEXITCODE -ne 0) { throw 'Installer resource build failed' }
& $cxx -std=c++17 -O2 -municode -mwindows -static -s (Join-Path $root 'src/installer/main.cpp') (Join-Path $root 'build/installer-res.o') -o (Join-Path $root 'build/pop3-zh-installer.exe') -lwinhttp -lole32 -lshell32 -luuid -ladvapi32 -lgdi32 -luser32
if ($LASTEXITCODE -ne 0) { throw 'Installer build failed' }
Get-Item (Join-Path $root 'build/pop3-zh-installer.exe') | Select-Object Name,Length
