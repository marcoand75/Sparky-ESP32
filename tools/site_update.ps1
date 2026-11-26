# Regenera le statistiche del sito (site/assets/stats.js) e stampa le istruzioni.
# Uso:  pwsh tools/site_update.ps1
#   - conta commit, file, righe di codice (src/web) e scrive site/assets/stats.js
#   - ogni pagina legge stats.js e aggiorna i contatori (data-key)
#   - per gli screenshot device: vedi site/UPDATE.md e site/SITE_GOVERNANCE.md
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot   # repo root (tools/..)
Set-Location $root

$tracked = git ls-files
$src = $tracked | Where-Object { $_ -match '\.(cpp|h|ino)$' }
$web = $tracked | Where-Object { $_ -match '\.(js|css|html)$' }
$locSrc = ($src | ForEach-Object { (Get-Content $_ | Measure-Object -Line).Lines } | Measure-Object -Sum).Sum
$locWeb = ($web | ForEach-Object { (Get-Content $_ | Measure-Object -Line).Lines } | Measure-Object -Sum).Sum
$commits = (git rev-list --count HEAD)
$files = ($tracked | Measure-Object).Count

$stats = @"
// Generato da tools/site_update.ps1 — non modificare a mano.
window.SITE_STATS = {
  commits: $commits,
  files: $files,
  srcFiles: $($src.Count),
  webFiles: $($web.Count),
  loc: $($locSrc + $locWeb),
  locSrc: $locSrc,
  locWeb: $locWeb
};
"@
Set-Content -Path "site/assets/stats.js" -Value $stats -Encoding UTF8
Write-Host "site/assets/stats.js aggiornato: commits=$commits files=$files loc=$($locSrc+$locWeb)"
Write-Host ""
Write-Host "Screenshot device (emulatore/dispositivo):  vedi site/UPDATE.md"
Write-Host "  robot_emu.exe --script `"1:shot=site/img/dev-launcher.png; 2:tap=184,224; 3:shot=site/img/dev-music.png; 5:quit`""
Write-Host "  oppure tools/device_capture.ps1 (dispositivo fisico via API)"
