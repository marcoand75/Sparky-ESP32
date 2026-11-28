# Aggiorna i contatori del sito scrivendo i valori reali direttamente nell'HTML.
# Uso:  pwsh tools/site_update.ps1
#   - conta commit, file e righe di codice (src/web)
#   - scrive i valori in site/*.html sugli elementi <b data-stat="...">
#     (lo standard 2.0.0 vuole il numero vero nell'HTML: lo script si limita
#      poi a rianimarlo, non a inventarlo)
#   - per gli screenshot device: vedi docs/SITE-UPDATE.md e SITE_GOVERNANCE.md
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot   # repo root (tools/..)
Set-Location $root

$tracked = @(git ls-files)
$src = @($tracked | Where-Object { $_ -match '\.(cpp|h|ino)$' })
$web = @($tracked | Where-Object { $_ -match '\.(js|css|html)$' })
$locSrc = ($src | ForEach-Object { (Get-Content $_ | Measure-Object -Line).Lines } | Measure-Object -Sum).Sum
$locWeb = ($web | ForEach-Object { (Get-Content $_ | Measure-Object -Line).Lines } | Measure-Object -Sum).Sum
$commits = [int](git rev-list --count HEAD)
$files = $tracked.Count

$stats = [ordered]@{
  commits  = $commits
  files    = $files
  srcFiles = $src.Count
  webFiles = $web.Count
  loc      = [int]($locSrc + $locWeb)
  locSrc   = [int]$locSrc
  locWeb   = [int]$locWeb
}

function Get-DisplayValue {
  param([int]$Value, [string]$Divisor, [string]$Suffix)
  $d = 1
  if ($Divisor -and $Divisor -ne "") { $d = [double]$Divisor }
  if ($d -gt 1) { return (($Value / $d).ToString("0.0", [System.Globalization.CultureInfo]::InvariantCulture)) + $Suffix }
  return [string]$Value + $Suffix
}

$evaluator = {
  param($m)
  $tag = $m.Value
  $key = $m.Groups['key'].Value
  if (-not $stats.Contains($key)) { return $tag }
  $value = [int]$stats[$key]
  $divisor = ""
  $suffix = ""
  if ($tag -match 'data-div="([^"]*)"') { $divisor = $Matches[1] }
  if ($tag -match 'data-suffix="([^"]*)"') { $suffix = $Matches[1] }
  $display = Get-DisplayValue -Value $value -Divisor $divisor -Suffix $suffix

  # il testo visibile
  $tag = [regex]::Replace($tag, '(<b\b[^>]*>)([^<]*)(</b>)', '${1}' + $display + '${3}')
  # l'attributo con il valore reale
  if ($tag -match 'data-count="[^"]*"') {
    $tag = [regex]::Replace($tag, 'data-count="[^"]*"', "data-count=`"$value`"")
  } else {
    $tag = $tag -replace '(<b\b)', '$1 data-count="' + $value + '"'
  }
  return $tag
}

$pattern = '<b\b[^>]*data-stat="(?<key>[A-Za-z]+)"[^>]*>.*?</b>'
$updated = 0
foreach ($file in Get-ChildItem "site" -Filter "*.html" -File) {
  $html = Get-Content $file.FullName -Raw -Encoding UTF8
  $new = [regex]::Replace($html, $pattern, $evaluator)
  if ($new -ne $html) {
    Set-Content -Path $file.FullName -Value $new -Encoding UTF8 -NoNewline
    $updated++
  }
}

Write-Host "Contatori aggiornati in $updated pagine: commits=$commits files=$files loc=$($locSrc + $locWeb) srcFiles=$($src.Count) webFiles=$($web.Count)"
Write-Host ""
Write-Host "Controllo statico del sito:  py tools/check_site.py"
Write-Host "Screenshot device (emulatore/dispositivo):  vedi docs/SITE-UPDATE.md"
Write-Host "  robot_emu.exe --script `"1:shot=site/img/dev-launcher.png; 2:tap=184,224; 3:shot=site/img/dev-music.png; 5:quit`""
Write-Host "  oppure tools/device_capture.ps1 (dispositivo fisico via API)"
