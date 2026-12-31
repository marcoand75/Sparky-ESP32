<#
Build and package Sparky-ESP32 release artifacts into dist/ (and mirror core bins into release/).

Produces:
  - dist/Sparky-ESP32-<ver>-firmware.bin
  - dist/Sparky-ESP32-<ver>-esp32s3-merged.bin      (all-in-one flash @ 0x0)
  - dist/Sparky-ESP32-<ver>-firmware-kit.zip       (merged + individual bins + flash scripts + docs + notices)
  - dist/Sparky-ESP32-<ver>-emulator-win64.zip     (if robot_emu.exe is built or -BuildEmulator is passed)
  - dist/SHA256SUMS.txt

Usage:
  pwsh tools/build_release.ps1
  pwsh tools/build_release.ps1 -EmulatorOnly
  pwsh tools/build_release.ps1 -SkipBuild -SkipEmulator
#>
param(
  [switch]$SkipBuild,
  [switch]$BuildEmulator,
  [switch]$SkipEmulator,
  [switch]$EmulatorOnly,
  [string]$OutDir = "dist",
  [switch]$NoMirrorRelease
)
$ErrorActionPreference = "Stop"

$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $Root

$Version = (Get-Content (Join-Path $Root "VERSION") -Raw).Trim()
if (-not ($Version -match '^\d+\.\d+\.\d+$')) {
  throw "Invalid VERSION: '$Version'"
}

function Find-Pio {
  $cmd = Get-Command pio -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  foreach ($c in @("$env:USERPROFILE\.local\bin\pio.exe", "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe")) {
    if (Test-Path $c) { return $c }
  }
  return $null
}

$SparkyDir = Join-Path $Root "sparky-amoled"
$PioBuild = Join-Path $SparkyDir ".pio\build\sparky_amoled"

$OutPath = if ([IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $Root $OutDir }
New-Item -ItemType Directory -Force -Path $OutPath | Out-Null

if (-not $EmulatorOnly) {
if (-not $SkipBuild) {
  $pio = Find-Pio
  if (-not $pio) { throw "PlatformIO CLI ('pio') not found." }
  Write-Host "=== Compiling firmware v$Version ===" -ForegroundColor Cyan
  Push-Location $SparkyDir
  try {
    & $pio run -e sparky_amoled
    if ($LASTEXITCODE -ne 0) { throw "pio run failed ($LASTEXITCODE)" }
  } finally {
    Pop-Location
  }
}

$fwBin = Join-Path $PioBuild "firmware.bin"
$bootBin = Join-Path $PioBuild "bootloader.bin"
$partBin = Join-Path $PioBuild "partitions.bin"
if (-not (Test-Path $fwBin)) { throw "Missing $fwBin" }
if (-not (Test-Path $bootBin)) { throw "Missing $bootBin" }
if (-not (Test-Path $partBin)) { throw "Missing $partBin" }

$bootApp0 = $null
$bootAppCandidates = @(
  "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif32\tools\partitions\boot_app0.bin"
)
foreach ($cand in $bootAppCandidates) {
  if (Test-Path $cand) { $bootApp0 = $cand; break }
}

$MergedName = "Sparky-ESP32-$Version-esp32s3-merged.bin"
$MergedPath = Join-Path $OutPath $MergedName
$StandaloneFwName = "Sparky-ESP32-$Version-firmware.bin"
$StandaloneFwPath = Join-Path $OutPath $StandaloneFwName
Copy-Item -Path $fwBin -Destination $StandaloneFwPath -Force

$pioEsptoolExe = "$env:USERPROFILE\.platformio\packages\tool-esptool\esptool.exe"
$pioEsptool = "$env:USERPROFILE\.platformio\packages\tool-esptoolpy\esptool.py"
$pioPy = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"
$sysEsptool = Get-Command esptool, esptool.exe -ErrorAction SilentlyContinue | Select-Object -First 1
$sysPy = Get-Command py, python, python3 -ErrorAction SilentlyContinue | Select-Object -First 1

function Invoke-MergeBin([string]$Dest) {
  $addrArgs = @("--chip", "esp32s3", "merge-bin", "-o", $Dest, "--flash-mode", "qio", "--flash-freq", "80m", "--flash-size", "16MB", "0x0", $bootBin, "0x8000", $partBin)
  if ($bootApp0) { $addrArgs += @("0xe000", $bootApp0) }
  $addrArgs += @("0x10000", $fwBin)

  if (Test-Path $pioEsptoolExe) {
    & $pioEsptoolExe @addrArgs
  } elseif ((Test-Path $pioPy) -and (Test-Path $pioEsptool)) {
    & $pioPy $pioEsptool @addrArgs
  } elseif ($sysEsptool) {
    & $sysEsptool.Source @addrArgs
  } elseif ($sysPy) {
    & $sysPy.Source -m esptool @addrArgs
  } else {
    throw "esptool not found to build merged binary."
  }
  if ($LASTEXITCODE -ne 0) { throw "esptool merge-bin failed ($LASTEXITCODE)" }
}

Write-Host "=== Generating merged flash image ($MergedName) ===" -ForegroundColor Cyan
Invoke-MergeBin $MergedPath

$StageFw = Join-Path $OutPath "_stage_fw"
if (Test-Path $StageFw) { Remove-Item -Recurse -Force $StageFw }
New-Item -ItemType Directory -Force -Path $StageFw | Out-Null

Copy-Item $fwBin (Join-Path $StageFw "firmware.bin") -Force
Copy-Item $bootBin (Join-Path $StageFw "bootloader.bin") -Force
Copy-Item $partBin (Join-Path $StageFw "partitions.bin") -Force
if ($bootApp0) { Copy-Item $bootApp0 (Join-Path $StageFw "boot_app0.bin") -Force }
Copy-Item $MergedPath (Join-Path $StageFw $MergedName) -Force
Copy-Item (Join-Path $SparkyDir "partitions.csv") (Join-Path $StageFw "partitions.csv") -Force
Copy-Item (Join-Path $Root "VERSION") (Join-Path $StageFw "VERSION") -Force
Copy-Item (Join-Path $Root "LICENSE") (Join-Path $StageFw "LICENSE") -Force
Copy-Item (Join-Path $Root "THIRD-PARTY-NOTICES.txt") (Join-Path $StageFw "THIRD-PARTY-NOTICES.txt") -Force
Copy-Item (Join-Path $Root "tools\flash\flash.bat") (Join-Path $StageFw "flash.bat") -Force
Copy-Item (Join-Path $Root "tools\flash\flash.ps1") (Join-Path $StageFw "flash.ps1") -Force
Copy-Item (Join-Path $Root "tools\flash\flash.sh") (Join-Path $StageFw "flash.sh") -Force
Copy-Item (Join-Path $Root "tools\flash\README-FLASH.md") (Join-Path $StageFw "README-FLASH.md") -Force

$FwZipName = "Sparky-ESP32-$Version-firmware-kit.zip"
$FwZipPath = Join-Path $OutPath $FwZipName
if (Test-Path $FwZipPath) { Remove-Item -Force $FwZipPath }
Compress-Archive -Path "$StageFw\*" -DestinationPath $FwZipPath -CompressionLevel Optimal
Remove-Item -Recurse -Force $StageFw
}

# Optional Windows Emulator bundle
$EmuExe = Join-Path $SparkyDir "emulator\robot_emu.exe"
if ($BuildEmulator -and -not $SkipEmulator) {
  Write-Host "=== Building desktop emulator ===" -ForegroundColor Cyan
  & pwsh (Join-Path $SparkyDir "tools\emu_build.ps1")
  if ($LASTEXITCODE -ne 0) { throw "emu_build.ps1 failed ($LASTEXITCODE)" }
}

if ($EmulatorOnly -and -not (Test-Path $EmuExe)) {
  throw "Missing desktop emulator binary: $EmuExe"
}

if (-not $SkipEmulator -and (Test-Path $EmuExe)) {
  $StageEmu = Join-Path $OutPath "_stage_emu"
  if (Test-Path $StageEmu) { Remove-Item -Recurse -Force $StageEmu }
  New-Item -ItemType Directory -Force -Path $StageEmu | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $StageEmu "sdcard\photos") | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $StageEmu "sdcard\sparky\gbc") | Out-Null

  Copy-Item $EmuExe (Join-Path $StageEmu "robot_emu.exe") -Force
  Copy-Item (Join-Path $Root "VERSION") (Join-Path $StageEmu "VERSION") -Force
  Copy-Item (Join-Path $Root "LICENSE") (Join-Path $StageEmu "LICENSE") -Force
  Copy-Item (Join-Path $Root "THIRD-PARTY-NOTICES.txt") (Join-Path $StageEmu "THIRD-PARTY-NOTICES.txt") -Force

  $emuReadme = @"
Sparky-ESP32 Desktop Emulator v$Version (Windows x64)
======================================================

1. Launch directly:
   robot_emu.exe

2. Or script automated frame captures:
   robot_emu.exe --script "2:tap=184,224; 3:shot=shot.png; 4:quit"

Keyboard shortcuts:
  [Space] / Left-click  Tap screen
  [B] / [P]             BOOT / PWR hardware buttons
  [Esc]                 Close emulator

Virtual SD card: place optional MP3s, photos (.jpg/.png), or Game Boy (.gb/.gbc)
ROMs in the local sdcard\ folder next to robot_emu.exe.

Author: Marco Andreacchio (marcoand75)
Repository: https://github.com/marcoand75/Sparky-ESP32
Website: https://marcoand75.github.io/Sparky-ESP32/
"@
  Set-Content -Path (Join-Path $StageEmu "README-EMULATOR.txt") -Value $emuReadme -Encoding UTF8

  $EmuZipName = "Sparky-ESP32-$Version-emulator-win64.zip"
  $EmuZipPath = Join-Path $OutPath $EmuZipName
  if (Test-Path $EmuZipPath) { Remove-Item -Force $EmuZipPath }
  Compress-Archive -Path "$StageEmu\*" -DestinationPath $EmuZipPath -CompressionLevel Optimal
  Remove-Item -Recurse -Force $StageEmu
}

# SHA256SUMS.txt
$CheckTargets = Get-ChildItem -Path $OutPath -File | Where-Object { $_.Extension -in @('.zip', '.bin') } | Sort-Object Name
$SumLines = foreach ($f in $CheckTargets) {
  $h = (Get-FileHash -Path $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
  "$h  $($f.Name)"
}
$SumsPath = Join-Path $OutPath "SHA256SUMS.txt"
Set-Content -Path $SumsPath -Value ($SumLines -join "`n") -Encoding UTF8

if (-not $EmulatorOnly -and -not $NoMirrorRelease -and (Test-Path $fwBin)) {
  $RelDir = Join-Path $Root "release"
  New-Item -ItemType Directory -Force -Path $RelDir | Out-Null
  Copy-Item $fwBin (Join-Path $RelDir "firmware.bin") -Force
  Copy-Item $bootBin (Join-Path $RelDir "bootloader.bin") -Force
  Copy-Item $partBin (Join-Path $RelDir "partitions.bin") -Force
  Copy-Item (Join-Path $SparkyDir "partitions.csv") (Join-Path $RelDir "partitions.csv") -Force
  Copy-Item (Join-Path $Root "VERSION") (Join-Path $RelDir "VERSION") -Force
  Copy-Item $SumsPath (Join-Path $RelDir "SHA256SUMS.txt") -Force
}

Write-Host "`nRelease artifacts generated in ${OutPath}:" -ForegroundColor Green
Get-ChildItem -Path $OutPath -File | Select-Object Name, Length | Format-Table -AutoSize
