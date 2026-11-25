# Capture clean device app screens from robot_emu.exe, cropped to the native 368x448 glass.
# Drives the emulator like a person:
#   Shift+N (long)  -> launcher (home)
#   N (short) x k   -> move launcher cursor to row k
#   click row r     -> open the app on that row (scroll keeps row k visible)
#   P               -> emulator saves its own framebuffer; crop the glass
# Usage: pwsh tools/emu_capture.ps1   (writes site/img/dev-*.png)
param([switch]$OnlyLauncher)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, uint w, uint l);
  public struct RECT { public int L, T, R, B; }
  public struct POINT { public int X, Y; }
}
"@
[void][W]::SetProcessDPIAware()

$exe = (Resolve-Path (Join-Path $PSScriptRoot "..\sparky-amoled\emulator\robot_emu.exe")).Path
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$capDir = Join-Path (Split-Path $exe) "captures"
New-Item -ItemType Directory -Force -Path $capDir | Out-Null

$apps = @(
  @{ name="music";      title="MP3 player";      downs=0 }
  @{ name="gallery";    title="Foto";            downs=1 }
  @{ name="gbc";        title="Game Boy";        downs=2 }
  @{ name="news";       title="News";            downs=3 }
  @{ name="stream";     title="Camera";          downs=4 }
  @{ name="info";       title="Informazioni";    downs=5 }
  @{ name="settings";   title="Impostazioni";    downs=6 }
  @{ name="assistant";  title="Assistente AI";   downs=7 }
  @{ name="diag";       title="Verifica globale"; downs=8 }
  @{ name="bruce";      title="Strumenti di rete"; downs=9 }
)

function Key($vk){ [void][W]::PostMessage($h,0x0100,$vk,1); Start-Sleep -Milliseconds 60; [void][W]::PostMessage($h,0x0101,$vk,0); Start-Sleep -Milliseconds 60 }
function Click($cx,$cy){
  $sx=[int]($pt.X+$cx); $sy=[int]($pt.Y+$cy)
  [void][W]::SetCursorPos($sx,$sy); Start-Sleep -Milliseconds 60
  [W]::mouse_event(0x0002,0,0,0,[UIntPtr]::Zero); Start-Sleep -Milliseconds 45
  [W]::mouse_event(0x0004,0,0,0,[UIntPtr]::Zero); Start-Sleep -Milliseconds 120
}
function Shot($outRel){
  $before=@(Get-ChildItem $capDir -Filter "shot_*.png" -ErrorAction SilentlyContinue|ForEach-Object FullName)
  [void][W]::SetForegroundWindow($h); Start-Sleep -Milliseconds 80
  [void][W]::PostMessage($h,0x0100,0x50,1); Start-Sleep -Milliseconds 90
  [void][W]::PostMessage($h,0x0101,0x50,1)
  $shot=$null
  for($i=0;$i -lt 40 -and -not $shot;$i++){
    Start-Sleep -Milliseconds 100
    $shot=Get-ChildItem $capDir -Filter "shot_*.png"|Where-Object{$before -notcontains $_.FullName}|Sort-Object LastWriteTime -Descending|Select-Object -First 1
  }
  if(-not $shot){ throw "emulator did not save screenshot for $outRel" }
  $full=[System.Drawing.Bitmap]::FromFile($shot.FullName)
  $w=$full.Width; $hh2=$full.Height
  $viewW=$w-520
  $size=[math]::Min($viewW-170.0,($hh2-150.0)*368.0/448.0)
  $hgt=$size*448.0/368.0
  $lx=($viewW-$size)/2.0; $ly=($hh2-$hgt)/2.0+6.0
  $dst=New-Object System.Drawing.Bitmap 368,448
  $g=[System.Drawing.Graphics]::FromImage($dst); $g.InterpolationMode=[System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $sr=New-Object System.Drawing.Rectangle ([int]$lx),([int]$ly),([int]$size),([int]$hgt)
  $dr=New-Object System.Drawing.Rectangle 0,0,368,448
  $g.DrawImage($full,$dr,$sr,[System.Drawing.GraphicsUnit]::Pixel); $g.Dispose()
  $full.Dispose()
  $out=Join-Path $root $outRel
  New-Item -ItemType Directory -Force -Path (Split-Path $out)|Out-Null
  $dst.Save($out,[System.Drawing.Imaging.ImageFormat]::Png); $dst.Dispose()
  Remove-Item $shot.FullName -Force
  "OK $outRel ($w x $hh2 -> 368x448)"
}

$targets = if($OnlyLauncher){ @{ name="launcher"; downs=-1 } } else { @(@{ name="launcher"; downs=-1 }) + $apps }

foreach($t in $targets){
  $p = Start-Process -FilePath $exe -PassThru
  try{
    $h=[IntPtr]::Zero
    for($i=0;$i -lt 120 -and $h -eq [IntPtr]::Zero;$i++){
      Start-Sleep -Milliseconds 100; $p.Refresh()
      if($p.MainWindowHandle -ne 0){ $h=$p.MainWindowHandle }
    }
    if($h -eq [IntPtr]::Zero){ throw "window not found for $($t.name)" }
    Start-Sleep -Milliseconds 900   # boot to face
    [void][W]::SetForegroundWindow($h)
    $r=New-Object W+RECT; [void][W]::GetClientRect($h,[ref]$r); $cw=$r.R; $ch=$r.B
    $viewW=$cw-520; $size=[math]::Min($viewW-170.0,($ch-150.0)*368.0/448.0); $scale=$size/368.0
    $hgt=$size*448.0/368.0; $lx=($viewW-$size)/2.0; $ly=($ch-$hgt)/2.0+6.0
    $pt=New-Object W+POINT; [void][W]::ClientToScreen($h,[ref]$pt)

    # open launcher: Shift+N long press (emulator treats KEY_N + Shift as long PWR -> home)
    [void][W]::PostMessage($h,0x0100,0x10,1); Start-Sleep -Milliseconds 30   # shift down
    Key 0x4E                                                          # N long
    Start-Sleep -Milliseconds 30
    [void][W]::PostMessage($h,0x0101,0x10,0)                          # shift up
    Start-Sleep -Milliseconds 800

    if($t.downs -ge 0){
      # step cursor down to row index = downs (side buttons are debounced at 400 ms;
      # space presses above that so each one counts as a separate step)
      for($k=0;$k -lt $t.downs;$k++){ Key 0x4E; Start-Sleep -Milliseconds 550 }
      Start-Sleep -Milliseconds 400
      # click the row that holds the cursor (launcher keeps it visible)
      $row=[Math]::Min($t.downs,3)
      Click ($lx+184*$scale) ($ly+(31.4+20.5*$row)*2.875*$scale)
      Start-Sleep -Milliseconds 900
    }
    Shot "site/img/dev-$($t.name).png"
    "captured dev-$($t.name).png ($($t.title))"
  }finally{
    if($p -and -not $p.HasExited){ $p.CloseMainWindow()|Out-Null; Start-Sleep -Milliseconds 300; if(-not $p.HasExited){$p.Kill()} }
  }
}
"done"
