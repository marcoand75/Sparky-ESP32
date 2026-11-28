# Build the desktop emulator (Game Boy / Game Boy Color) of the firmware.
#
# It needs a MinGW-w64 toolchain and raylib:
#   w64devkit  C:\Users\marco\AppData\Local\Temp\kilo\emu-tools\w64devkit\w64devkit\bin
#   raylib 6.2 C:\Users\marco\AppData\Local\Temp\kilo\emu-tools\raylib\raylib-6.2_win64_mingw-w64
#
# Both can be moved with the SPARKY_EMU_TOOLCHAIN and SPARKY_EMU_RAYLIB env vars.
#
# Usage:
#   .\emu_build.ps1            build (incremental)
#   .\emu_build.ps1 clean      remove the objects and the executable
#   .\emu_build.ps1 -j 4       extra arguments are passed to make
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)  # sparky-amoled
$emu = Join-Path $root 'emulator'

$toolchain = if ($env:SPARKY_EMU_TOOLCHAIN) {
  $env:SPARKY_EMU_TOOLCHAIN
} else {
  'C:\Users\marco\AppData\Local\Temp\kilo\emu-tools\w64devkit\w64devkit\bin'
}
$raylib = if ($env:SPARKY_EMU_RAYLIB) {
  $env:SPARKY_EMU_RAYLIB
} else {
  'C:\Users\marco\AppData\Local\Temp\kilo\emu-tools\raylib\raylib-6.2_win64_mingw-w64'
}

if (-not (Test-Path -LiteralPath (Join-Path $toolchain 'g++.exe'))) {
  throw "g++ not found in '$toolchain' (set SPARKY_EMU_TOOLCHAIN)"
}
if (-not (Test-Path -LiteralPath (Join-Path $raylib 'lib\libraylib.a'))) {
  throw "raylib not found in '$raylib' (set SPARKY_EMU_RAYLIB)"
}

$env:PATH = "$toolchain;$env:PATH"
$env:RAYLIB = $raylib

Push-Location $emu
try {
  & (Join-Path $toolchain 'make.exe') @Args
  if ($LASTEXITCODE -ne 0) { throw "make failed (exit $LASTEXITCODE)" }
} finally {
  Pop-Location
}
