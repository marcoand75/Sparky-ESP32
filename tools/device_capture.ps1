# Capture every device app screen directly from the live robot via its HTTP API.
#   pwsh tools/device_capture.ps1 [-BaseUrl http://192.168.1.100]
# Opens each app (POST /api/app/<path>?action=open), waits for the frame, grabs
# /api/screen.bmp (368x448 RGB565) and converts it to site/img/dev-<app>.png.
param(
  [string]$BaseUrl = $(if ($env:SPARKY_URL) { $env:SPARKY_URL } else { "http://192.168.1.100" }),
  [switch]$KeepAppOpen
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$base = $BaseUrl.TrimEnd("/")
$apps = @(
  @{ path="music";   title="MP3 player"   }
  @{ path="gallery"; title="Foto"         }
  @{ path="gbc";     title="Game Boy"     }
  @{ path="news";    title="News"         }
  @{ path="stream";  title="Camera"       }
  @{ path="info";    title="Informazioni" }
  @{ path="settings";title="Impostazioni" }
  @{ path="assistant";title="Assistente AI"}
  @{ path="diag";    title="Verifica globale"}
  @{ path="bruce";   title="Strumenti di rete"}
  @{ path="launcher";title="Launcher"}
  @{ path="ble";     title="BLE Scanner"  }
  @{ path="radar";   title="CSI Radar"    }
  @{ path="wifi";    title="Wi-Fi"        }
)
$outRoot = Join-Path $PSScriptRoot "..\site\img"
foreach($t in $apps){
  try{
    $r = Invoke-WebRequest -Uri "$base/api/app/$($t.path)?action=open" -Method Post -TimeoutSec 6 -UseBasicParsing
    Start-Sleep -Milliseconds 1200
    $img = Invoke-WebRequest -Uri "$base/api/screen.bmp" -TimeoutSec 10 -UseBasicParsing
    $bmpPath = Join-Path $env:TEMP "dev-$($t.path).bmp"
    [IO.File]::WriteAllBytes($bmpPath, $img.Content)
    $b = [System.Drawing.Bitmap]::FromFile($bmpPath)
    $png = Join-Path $outRoot "dev-$($t.path).png"
    $b.Save($png, [System.Drawing.Imaging.ImageFormat]::Png)
    $b.Dispose()
    "OK dev-$($t.path).png ($($b.Width)x$($b.Height)) $($t.title)"
    if(-not $KeepAppOpen){
      Invoke-WebRequest -Uri "$base/api/app/$($t.path)?action=close" -Method Post -TimeoutSec 4 -UseBasicParsing | Out-Null
    }
  }catch{
    "ERR $($t.path): $($_.Exception.Message)"
  }
}
# leave the robot on the launcher/home
try{ Invoke-WebRequest -Uri "$base/api/app/launcher?action=open" -Method Post -TimeoutSec 4 -UseBasicParsing|Out-Null }catch{}
