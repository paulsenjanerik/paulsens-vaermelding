# Publiserer en ny versjon. Alle værstasjonene henter den automatisk (kl. 03 om natten,
# eller 2 minutter etter at de slås på) og starter på nytt med den.
#
# 1. Øk FW_VERSION i paulsens_vaermelding.ino
# 2. Kjør:  .\publiser.ps1 "Kort beskrivelse av hva som er nytt"
param([string]$Notater = "")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$fqbn = "esp32:esp32:esp32:PartitionScheme=min_spiffs"  # må ha plass til to programmer (OTA)

$m = Select-String -Path paulsens_vaermelding.ino -Pattern '^#define FW_VERSION (\d+)'
if (-not $m) { throw "Fant ikke FW_VERSION i paulsens_vaermelding.ino" }
$ver = [int]$m.Matches[0].Groups[1].Value
$tag = "v$ver"

gh release view $tag *> $null
if ($LASTEXITCODE -eq 0) { throw "Versjon $tag er allerede publisert. Øk FW_VERSION først." }

Write-Host "Kompilerer versjon $ver ..."
& $cli compile --fqbn $fqbn --build-path build .
if ($LASTEXITCODE -ne 0) { throw "Kompileringen feilet" }

New-Item -ItemType Directory -Force release | Out-Null
Copy-Item build\paulsens_vaermelding.ino.bin release\firmware.bin -Force
Set-Content release\version.txt "$ver" -NoNewline

# Kildekoden for versjonen legges på GitHub sammen med programfila
if (git status --porcelain) {
  git add -A
  git commit -m "Versjon $ver" -m $Notater
}
git push

if (-not $Notater) { $Notater = "Versjon $ver" }
gh release create $tag release\firmware.bin release\version.txt --title "Versjon $ver" --notes $Notater --latest
if ($LASTEXITCODE -ne 0) { throw "Kunne ikke lage release" }
Write-Host "Ferdig: versjon $ver er publisert."
