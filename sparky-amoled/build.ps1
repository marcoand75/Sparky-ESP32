<#
.SYNOPSIS
    Build, upload, and monitor script for vocat-eyes-amoled firmware
    
.DESCRIPTION
    This script provides a unified interface for compiling, flashing, and monitoring
    the vocat-eyes-amoled firmware for Waveshare ESP32-S3-Touch-AMOLED-1.8 V2.
    
.PARAMETER Action
    The action to perform: build, upload, monitor, or all (build+upload+monitor)
    
.PARAMETER Port
    Serial port for upload and monitor (auto-detected if not specified)
    
.PARAMETER Baud
    Baud rate for serial monitor (default: 115200)
    
.PARAMETER Board
    Board definition (default: waveshare:esp32-s3:esp32s3_touch_amoled_18_v2)
    
.PARAMETER VerboseBuild
    Enable verbose output
    
.EXAMPLE
    .\build.ps1 -Action all
    .\build.ps1 -Action build -Verbose
    .\build.ps1 -Action upload -Port COM3
    .\build.ps1 -Action monitor -Port COM3 -Baud 115200
#>

param(
    [Parameter(Mandatory=$false)]
    [ValidateSet('build', 'upload', 'monitor', 'all', 'clean', 'menuconfig')]
    [string]$Action = 'all',
    
    [Parameter(Mandatory=$false)]
    [string]$Port = '',
    
    [Parameter(Mandatory=$false)]
    [int]$Baud = 115200,
    
    [Parameter(Mandatory=$false)]
    [string]$Board = 'waveshare:esp32-s3:esp32s3_touch_amoled_18_v2',
    
    [Parameter(Mandatory=$false)]
    [switch]$VerboseBuild
)

# Configuration
$ProjectDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$SketchFile = Join-Path $ProjectDir "vocat-eyes-amoled.ino"
$BuildDir = Join-Path $ProjectDir "build"
$ArduinoCLI = "arduino-cli"

# Colors for output
$Green = "\033[32m"
$Red = "\033[31m"
$Yellow = "\033[33m"
$Cyan = "\033[36m"
$Reset = "\033[0m"

function Write-Log($message, $color = "") {
    $timestamp = Get-Date -Format "HH:mm:ss"
    Write-Host "[$timestamp] $color$message$Reset"
}

function Check-Requirements {
    Write-Log "Checking requirements..." $Cyan
    
    # Check arduino-cli
    if (-not (Get-Command $ArduinoCLI -ErrorAction SilentlyContinue)) {
        Write-Log "ERROR: arduino-cli not found in PATH" $Red
        Write-Log "Install from: https://arduino.github.io/arduino-cli/latest/installation/" $Yellow
        exit 1
    }
    
    # Check sketch file
    if (-not (Test-Path $SketchFile)) {
        Write-Log "ERROR: Sketch file not found: $SketchFile" $Red
        exit 1
    }
    
    Write-Log "Requirements OK" $Green
}

function Detect-Port {
    if ($Port) { return $Port }
    
    $ports = Get-CimInstance -ClassName Win32_SerialPort | Where-Object {
        $_.Name -match "USB|CP210|CH340|ESP32|Silicon Labs"
    } | Select-Object -ExpandProperty DeviceID
    
    if ($ports.Count -eq 1) {
        Write-Log "Auto-detected port: $($ports[0])" $Green
        return $ports[0]
    } elseif ($ports.Count -gt 1) {
        Write-Log "Multiple ports detected:" $Yellow
        $ports | ForEach-Object { Write-Log "  $_" $Yellow }
        Write-Log "Please specify with -Port parameter" $Yellow
        exit 1
    } else {
        Write-Log "No ESP32 serial port detected" $Red
        exit 1
    }
}

function Build-Firmware {
    Write-Log "Building firmware..." $Cyan
    
    $args = @(
        "compile",
        "--fqbn", $Board,
        "--output-dir", $BuildDir,
        $SketchFile
    )
    
    if ($VerboseBuild) { $args += "--verbose" }
    
    $result = & $ArduinoCLI @args
    $exitCode = $LASTEXITCODE
    
    if ($exitCode -eq 0) {
        Write-Log "Build successful!" $Green
        $binFile = Get-ChildItem $BuildDir -Filter "*.bin" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($binFile) {
            Write-Log "Binary: $($binFile.FullName) ($([math]::Round($binFile.Length/1024,1)) KB)" $Cyan
        }
    } else {
        Write-Log "Build failed!" $Red
        exit $exitCode
    }
}

function Upload-Firmware {
    $port = Detect-Port
    Write-Log "Uploading to $port..." $Cyan
    
    $args = @(
        "upload",
        "--fqbn", $Board,
        "--port", $port,
        "--input-dir", $BuildDir
    )
    
    if ($VerboseBuild) { $args += "--verbose" }
    
    $result = & $ArduinoCLI @args
    $exitCode = $LASTEXITCODE
    
    if ($exitCode -eq 0) {
        Write-Log "Upload successful!" $Green
    } else {
        Write-Log "Upload failed!" $Red
        exit $exitCode
    }
}

function Monitor-Serial {
    $port = Detect-Port
    Write-Log "Starting serial monitor on $port at $Baud baud..." $Cyan
    Write-Log "Press Ctrl+C to exit" $Yellow
    
    $args = @(
        "monitor",
        "--port", $port,
        "--config", "baudrate=$Baud"
    )
    
    & $ArduinoCLI @args
}

function Clean-Build {
    Write-Log "Cleaning build directory..." $Cyan
    if (Test-Path $BuildDir) {
        Remove-Item -Recurse -Force $BuildDir
        Write-Log "Build directory cleaned" $Green
    } else {
        Write-Log "Build directory doesn't exist" $Yellow
    }
}

function Run-Menuconfig {
    Write-Log "Opening menuconfig..." $Cyan
    $args = @("board", "menuconfig", "--fqbn", $Board)
    & $ArduinoCLI @args
}

# Main execution
Check-Requirements

switch ($Action) {
    'build' { Build-Firmware }
    'upload' { 
        if (-not (Test-Path $BuildDir)) { Build-Firmware }
        Upload-Firmware 
    }
    'monitor' { Monitor-Serial }
    'all' {
        Build-Firmware
        Upload-Firmware
        Monitor-Serial
    }
    'clean' { Clean-Build }
    'menuconfig' { Run-Menuconfig }
    default { Write-Log "Unknown action: $Action" $Red; exit 1 }
}