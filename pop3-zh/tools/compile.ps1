param([switch]$Clean)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot
$tc = Join-Path $root "toolchain\llvm-mingw-20261020-msvcrt-i686"
if (-not (Test-Path $tc)) {
    $cand = Get-ChildItem (Join-Path $root "toolchain") -Directory | Where-Object { $_.Name -like "llvm-mingw*i686*" } | Select-Object -First 1
    if ($cand) { $tc = $cand.FullName } else { throw "toolchain not extracted" }
}
$cxx = Join-Path $tc "bin\i686-w64-mingw32-clang++.exe"
if (-not (Test-Path $cxx)) { throw "compiler not found: $cxx" }

$src = Join-Path $root "src\d3d9-proxy"
$out = Join-Path $root "build"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$dll = Join-Path $out "d3d9.dll"
if ($Clean -and (Test-Path $dll)) { Remove-Item $dll -Force }
if (Test-Path $dll) { Remove-Item $dll -Force }

$log = Join-Path $out "compile.log"
# Clang's ordinary warnings arrive on stderr; retain them in the log without
# PowerShell treating each warning as a terminating NativeCommandError.
$ErrorActionPreference = "Continue"
& $cxx -std=c++17 -O2 -shared -o $dll `
    (Join-Path $src "proxy.cpp") `
    '-Wl,--kill-at' -ld3d9 -luser32 -lgdi32 -lole32 -static-libgcc -static-libstdc++ *> $log
$code = $LASTEXITCODE
$ErrorActionPreference = "Stop"

Get-Content $log | Where-Object { $_ -match "error|warning" } | Select-Object -First 20
if ($code -eq 0 -and (Test-Path $dll)) {
    $f = Get-Item $dll
    Write-Output ("built {0}  {1:N0} bytes (clang exit {2})" -f $f.FullName, $f.Length, $code)
} else {
    Write-Output "BUILD FAILED (clang exit $code)"
    Get-Content $log | Select-Object -Last 25
    exit 1
}
