# Kompilerer og laster opp med USB-kabel (første gang på en ny enhet, eller ved feilsøking).
# Bruk:  .\last_opp.ps1 COM5
# Bruker riktig partisjonsoppsett (Minimal SPIFFS), ellers virker ikke oppdatering over nett.
param([Parameter(Mandatory = $true)][string]$Port)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$fqbn = "esp32:esp32:esp32:PartitionScheme=min_spiffs"

& $cli compile --fqbn $fqbn --build-path build .
if ($LASTEXITCODE -ne 0) { throw "Kompileringen feilet" }
& $cli upload -p $Port --fqbn $fqbn --input-dir build .
if ($LASTEXITCODE -ne 0) { throw "Opplastingen feilet" }
