<#
Capture one screen as PNG.
  .\snap.ps1 -App launcher -Name launcher
  .\snap.ps1 -Raw -Name face          # capture current screen without opening an app
Waits -Wait seconds after the POST (default 2.0) before the BMP fetch.
#>
param(
  [string]$App = "",
  [string]$Name = "shot",
  [switch]$Raw,
  [double]$Wait = 2.0
)
$ErrorActionPreference = 'Stop'
$ip = '192.168.100.59'
$base = "http://$ip"
$outDir = Join-Path $PSScriptRoot 'out'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

if (-not $Raw) {
  if (-not $App) { throw 'App is required unless -Raw is used' }
  $null = Invoke-WebRequest -Uri "$base/api/app/$App" -Method Post -TimeoutSec 20
  Start-Sleep -Seconds $Wait
}

$bmpPath = Join-Path $outDir "$Name.bmp"
$pngPath = Join-Path $outDir "$Name.png"
Invoke-WebRequest -Uri "$base/api/screen.bmp" -TimeoutSec 25 -OutFile $bmpPath

Add-Type -AssemblyName System.Drawing
$bmp = [System.Drawing.Bitmap]::FromFile($bmpPath)
$bmp.Save($pngPath, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
Get-Item $pngPath | Select-Object Name, Length
