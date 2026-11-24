# Builds the face of the firmware on Windows, to compare it with the page.
#
# It needs Visual Studio's C++ tools (cl.exe). The script finds them, so a normal
# "Developer PowerShell" is not required.
#
#   .\build.ps1            # -> host_face.exe
#   .\build.ps1 -Run Normal
#
param(
  [string]$Run = ""
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Resolve-Path (Join-Path $here '..\..')
$src = Join-Path $root 'src'
$stub = Join-Path $here 'stub'

$vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found: install Visual Studio with the C++ tools" }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "no Visual Studio installation with the C++ tools" }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found" }

$sources = @(
  "host_face.cpp",
  "$src\core\Canvas.cpp",
  "$src\face\FaceRenderer.cpp",
  "$src\face\Decor.cpp",
  "$src\face\Expressions.cpp",
  "$src\face\ExpressionGraph.cpp",
  "$src\face\FaceEngine.cpp"
) -join '" "'

$args = "/nologo /std:c++17 /EHsc /O2 /W3 /D_CRT_SECURE_NO_WARNINGS /I `"$src`" /I `"$stub`" `"$sources`" /Fe:host_face.exe"
Push-Location $here
try {
  cmd /c "`"$vcvars`" >nul && cl $args"
  if ($LASTEXITCODE -ne 0) { throw "compilation failed" }
  Write-Host "built $here\host_face.exe"
  if ($Run) { & "$here\host_face.exe" $Run "face-$($Run.ToLower()).bmp" 0 }
} finally {
  Pop-Location
}