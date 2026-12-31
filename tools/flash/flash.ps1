<#
Flash Sparky-ESP32 firmware binaries onto an ESP32-S3 via esptool / python -m esptool.
Works both inside a packaged Release Kit (bins next to flash.ps1) and inside the git repo.
#>
param(
  [string]$Port = $env:SPARKY_PORT,
  [int]$Baud = 460800,
  [switch]$AppOnly,
  [switch]$EraseFirst
)
$ErrorActionPreference = "Stop"

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$merged = Get-ChildItem -Path $here -Filter "*-merged.bin" -ErrorAction SilentlyContinue | Select-Object -First 1
$fw = Join-Path $here "firmware.bin"
$boot = Join-Path $here "bootloader.bin"
$part = Join-Path $here "partitions.bin"
$bootApp = Join-Path $here "boot_app0.bin"

if (-not (Test-Path $fw)) {
  $pioDir = Join-Path $here "..\..\sparky-amoled\.pio\build\sparky_amoled"
  if (Test-Path (Join-Path $pioDir "firmware.bin")) {
    $fw = (Resolve-Path (Join-Path $pioDir "firmware.bin")).Path
    $boot = (Resolve-Path (Join-Path $pioDir "bootloader.bin")).Path
    $part = (Resolve-Path (Join-Path $pioDir "partitions.bin")).Path
  }
}

if (-not (Test-Path $fw)) {
  throw "firmware.bin not found in '$here' or PlatformIO build directory."
}

if (-not $Port) {
  $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
  if ($ports.Count -eq 1) {
    $Port = $ports[0]
    Write-Host "Auto-detected port: $Port" -ForegroundColor Cyan
  } elseif ($ports.Count -gt 1) {
    Write-Host "Available serial ports: $($ports -join ', ')" -ForegroundColor Yellow
    $Port = Read-Host "Enter Sparky USB serial port (e.g. $($ports[-1]))"
  } else {
    throw "No serial ports detected. Connect Sparky via USB-C and retry (or pass -Port COMx)."
  }
}

$esptoolArgs = @()
$esptoolExe = Get-Command esptool, esptool.exe -ErrorAction SilentlyContinue | Select-Object -First 1
$pioEsptool = "$env:USERPROFILE\.platformio\packages\tool-esptoolpy\esptool.py"
$pyCmd = Get-Command py, python, python3 -ErrorAction SilentlyContinue | Select-Object -First 1

function Run-Esptool([string[]]$ToolArgs) {
  if ($esptoolExe) {
    & $esptoolExe.Source @ToolArgs
  } elseif ($pyCmd -and (Test-Path $pioEsptool)) {
    & $pyCmd.Source $pioEsptool @ToolArgs
  } elseif ($pyCmd) {
    & $pyCmd.Source -m esptool @ToolArgs
  } else {
    throw "Neither esptool nor Python with esptool installed was found. Install with: pip install esptool"
  }
  if ($LASTEXITCODE -ne 0) { throw "esptool failed with exit code $LASTEXITCODE" }
}

if ($EraseFirst) {
  Write-Host "Erasing flash on $Port..." -ForegroundColor Yellow
  Run-Esptool @("--chip", "esp32s3", "--port", $Port, "--baud", "$Baud", "erase-flash")
}

$writeArgs = @("--chip", "esp32s3", "--port", $Port, "--baud", "$Baud", "--before", "default-reset", "--after", "hard-reset", "write-flash", "-z")

if ($AppOnly) {
  Write-Host "Flashing firmware.bin @ 0x10000 on $Port..." -ForegroundColor Cyan
  $writeArgs += @("0x10000", $fw)
} elseif ($merged) {
  Write-Host "Flashing full merged image $($merged.Name) @ 0x0 on $Port..." -ForegroundColor Cyan
  $writeArgs += @("0x0", $merged.FullName)
} elseif ((Test-Path $boot) -and (Test-Path $part)) {
  Write-Host "Flashing bootloader + partitions + firmware on $Port..." -ForegroundColor Cyan
  $writeArgs += @("0x0", $boot, "0x8000", $part)
  if (Test-Path $bootApp) { $writeArgs += @("0xe000", $bootApp) }
  $writeArgs += @("0x10000", $fw)
} else {
  Write-Host "Flashing firmware.bin @ 0x10000 on $Port..." -ForegroundColor Cyan
  $writeArgs += @("0x10000", $fw)
}

Run-Esptool $writeArgs
Write-Host "Flash completed successfully!" -ForegroundColor Green
