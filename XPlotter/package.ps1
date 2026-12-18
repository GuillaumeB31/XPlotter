# ============================================================================
#  Cree le zip de distribution de XPlotter a partir de la build Release x64.
#
#  1. Compiler XPlotter en Release x64 dans Visual Studio
#  2. Lancer (depuis n'importe quel dossier) :
#       powershell -ExecutionPolicy Bypass -File XPlotter\package.ps1
#  -> XPlotter\dist\XPlotter_v<version>.zip
#
#  Contenu du zip :
#    XPlotter/win_x64/XPlotter.xpl
#    XPlotter/README.txt
#    XPlotter/LICENSES.txt   (XPlotter + Dear ImGui + ImPlot)
#  Le .pdb (symboles de debogage) n'est pas inclus : le garder de cote pour
#  analyser un plantage signale par un utilisateur.
# ============================================================================

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path $here -Parent

# Version lue dans XPlotterAPI.h
$api = Get-Content (Join-Path $here 'XPlotterAPI.h') -Raw
if ($api -notmatch '#define\s+XPLOTTER_VERSION\s+"([^"]+)"') { throw 'XPLOTTER_VERSION introuvable dans XPlotterAPI.h' }
$version = $Matches[1]

$xpl = Join-Path $here 'Release\plugins\XPlotter\win_x64\XPlotter.xpl'
if (-not (Test-Path $xpl)) { throw "Build Release introuvable : $xpl (compiler en Release x64 d'abord)" }

$dist  = Join-Path $here 'dist'
$stage = Join-Path $dist 'stage'
$pkg   = Join-Path $stage 'XPlotter'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path (Join-Path $pkg 'win_x64') | Out-Null

Copy-Item $xpl (Join-Path $pkg 'win_x64\XPlotter.xpl')

# README avec la version
$readme = (Get-Content (Join-Path $here 'README.txt') -Raw).Replace('{VERSION}', $version)
[IO.File]::WriteAllText((Join-Path $pkg 'README.txt'), ($readme -replace "`r?`n", "`r`n"))

# LICENSES.txt construit depuis les fichiers de licence du depot
$sep = '=' * 78
$lic = @(
    "XPlotter $version", $sep, (Get-Content (Join-Path $root 'LICENSE') -Raw), '',
    'Dear ImGui (https://github.com/ocornut/imgui)', $sep, (Get-Content (Join-Path $root 'third_party\imgui\LICENSE.txt') -Raw), '',
    'ImPlot (https://github.com/epezent/implot)', $sep, (Get-Content (Join-Path $root 'third_party\implot\LICENSE') -Raw)
) -join "`r`n"
[IO.File]::WriteAllText((Join-Path $pkg 'LICENSES.txt'), ($lic -replace "`r?`n", "`r`n"))

$zip = Join-Path $dist "XPlotter_v$version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
# ZipFile plutot que Compress-Archive : chemins avec '/' quel que soit
# la version de PowerShell (compatibilite avec tous les outils de dezippage)
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $false)
Remove-Item $stage -Recurse -Force

Write-Host "Cree : $zip"
