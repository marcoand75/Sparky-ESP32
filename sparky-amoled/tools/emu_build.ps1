# Build the desktop emulator of the Sparky-ESP32 firmware.
#
# Needs MinGW-w64 (g++ + mingw32-make/make in PATH, or SPARKY_EMU_TOOLCHAIN)
# and raylib 6.2 (SPARKY_EMU_RAYLIB or cached in emulator/.cache/raylib).
# Pass -FetchRaylib (default auto-download if missing unless -NoDownload) to
# download official raylib-6.2_win64_mingw-w64.zip automatically.
#
# Usage:
#   .\emu_build.ps1            build (incremental)
#   .\emu_build.ps1 clean      remove objects and robot_emu.exe
#   .\emu_build.ps1 -j 4       pass extra make arguments
param(
  [switch]$FetchRaylib,
  [switch]$NoDownload,
  [Parameter(ValueFromRemainingArguments = $true)]
  [string[]]$MakeArgs
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)  # sparky-amoled
$emu = Join-Path $root 'emulator'

$toolchain = if ($env:SPARKY_EMU_TOOLCHAIN) {
  $env:SPARKY_EMU_TOOLCHAIN
} else {
  $gppCmd = Get-Command g++ -ErrorAction SilentlyContinue
  if ($gppCmd) {
    Split-Path -Parent $gppCmd.Source
  } else {
    $found = ''
    foreach ($cand in @('C:\mingw64\bin', 'C:\msys64\mingw64\bin', 'C:\ProgramData\mingw64\mingw64\bin')) {
      if (Test-Path -LiteralPath (Join-Path $cand 'g++.exe')) { $found = $cand; break }
    }
    $found
  }
}

$defaultRaylib = Join-Path $emu '.cache\raylib\raylib-6.2_win64_mingw-w64'
$raylib = if ($env:SPARKY_EMU_RAYLIB) { $env:SPARKY_EMU_RAYLIB } else { $defaultRaylib }

if (-not $toolchain -or -not (Test-Path -LiteralPath (Join-Path $toolchain 'g++.exe'))) {
  throw "g++ not found (install MinGW-w64 / WinLibs in PATH or set SPARKY_EMU_TOOLCHAIN)"
}

if (-not (Test-Path -LiteralPath (Join-Path $raylib 'lib\libraylib.a'))) {
  if ($NoDownload -and -not $FetchRaylib) {
    throw "raylib not found in '$raylib' (set SPARKY_EMU_RAYLIB or omit -NoDownload)"
  }
  $cacheDir = Split-Path -Parent $raylib
  New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
  $zipPath = Join-Path $cacheDir 'raylib-6.2_win64_mingw-w64.zip'
  $url = 'https://github.com/raysan5/raylib/releases/download/6.2/raylib-6.2_win64_mingw-w64.zip'
  Write-Host "Downloading raylib 6.2 -> $zipPath" -ForegroundColor Cyan
  Invoke-WebRequest -Uri $url -OutFile $zipPath -UseBasicParsing
  Expand-Archive -Path $zipPath -DestinationPath $cacheDir -Force
  if (-not (Test-Path -LiteralPath (Join-Path $raylib 'lib\libraylib.a'))) {
    throw "raylib extraction failed: lib/libraylib.a not found under '$raylib'"
  }
}

$makeExe = Join-Path $toolchain 'make.exe'
if (-not (Test-Path -LiteralPath $makeExe)) {
  $makeExe = Join-Path $toolchain 'mingw32-make.exe'
}
if (-not (Test-Path -LiteralPath $makeExe)) {
  $makeCmd = Get-Command make, mingw32-make -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($makeCmd) { $makeExe = $makeCmd.Source } else { throw "make/mingw32-make not found" }
}

$env:PATH = "$toolchain;$env:PATH"
$env:RAYLIB = ($raylib -replace '\\', '/')

Push-Location $emu
try {
  & $makeExe @MakeArgs
  if ($LASTEXITCODE -ne 0) { throw "make failed (exit $LASTEXITCODE)" }
} finally {
  Pop-Location
}
