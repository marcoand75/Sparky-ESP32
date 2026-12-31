# Sparky-ESP32 (sparky-amoled) Build & Flash Script via PlatformIO
# Usage:
#   .\build.ps1                    # Compile firmware (pio run -e sparky_amoled)
#   .\build.ps1 -Upload            # Compile + flash via USB (auto or -Port COMx)
#   .\build.ps1 -Monitor           # Open serial monitor (115200 baud)
#   .\build.ps1 -Clean             # Clean build artifacts
#   .\build.ps1 -OtaPartition      # Build using partitions_ota.csv env

param(
    [switch]$Upload,
    [switch]$Monitor,
    [switch]$Clean,
    [switch]$OtaPartition,
    [string]$Port = $env:SPARKY_PORT,
    [int]$Baud = 460800
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Find-Pio {
    $cmd = Get-Command pio -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @(
        "$env:USERPROFILE\.local\bin\pio.exe",
        "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { return $c }
    }
    throw "PlatformIO CLI ('pio') not found. Install PlatformIO or add pio to PATH."
}

$Pio = Find-Pio
$EnvName = if ($OtaPartition) { "sparky_amoled_ota" } else { "sparky_amoled" }

Write-Host "=== Sparky-ESP32 Build (env: $EnvName) ===" -ForegroundColor Cyan

if ($Clean) {
    & $Pio run -e $EnvName -t clean
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

& $Pio run -e $EnvName
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Upload) {
    $args = @("run", "-e", $EnvName, "-t", "upload")
    if ($Port) { $args += @("--upload-port", $Port) }
    & $Pio @args
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if ($Monitor) {
    $args = @("device", "monitor", "--baud", "115200")
    if ($Port) { $args += @("--port", $Port) }
    & $Pio @args
}
