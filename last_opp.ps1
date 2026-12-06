# Kompilerer og laster opp med USB-kabel (første gang på en ny enhet, eller ved feilsøking).
# Bruk:  .\last_opp.ps1 COM5
# Bruker riktig partisjonsoppsett (Minimal SPIFFS), ellers virker ikke oppdatering over nett.
param([Parameter(Mandatory = $true)][string]$Port, [switch]$Slett)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$fqbn = "esp32:esp32:esp32:PartitionScheme=min_spiffs"

& $cli compile --fqbn $fqbn --build-path build .
if ($LASTEXITCODE -ne 0) { throw "Kompileringen feilet" }

# -Slett: tøm hele flashminnet først (fjerner lagret Wi-Fi, sted og innstillinger). Brukes på enheter som skal gis bort.
if ($Slett) {
  $esptool = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools\esptool_py" -Recurse -Filter esptool.exe | Select-Object -First 1
  & $esptool.FullName --chip esp32 --port $Port erase_flash
  if ($LASTEXITCODE -ne 0) { throw "Sletting av flashminnet feilet" }
}
& $cli upload -p $Port --fqbn $fqbn --input-dir build .
if ($LASTEXITCODE -ne 0) { throw "Opplastingen feilet" }
