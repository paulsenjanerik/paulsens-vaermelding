# Kompilerer og laster opp med USB-kabel (første gang på en ny enhet, eller ved feilsøking).
# Bruk:  .\last_opp.ps1 COM5          (beholder Wi-Fi og innstillinger)
#        .\last_opp.ps1 COM5 -Slett   (tømmer flashminnet først: som ny, til enheter som skal gis bort)
# Bruker riktig partisjonsoppsett (Minimal SPIFFS), ellers virker ikke oppdatering over nett.
param([Parameter(Mandatory = $true)][string]$Port, [switch]$Slett)
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
. "$PSScriptRoot\verktoy\felles.ps1"

Build-Firmware -BuildPath build

if ($Slett) {
  & (Get-Esptool) --chip esp32 --port $Port erase_flash
  if ($LASTEXITCODE -ne 0) { throw "Sletting av flashminnet feilet" }
}
& $Cli upload -p $Port --fqbn $Fqbn --input-dir build .
if ($LASTEXITCODE -ne 0) { throw "Opplastingen feilet. Kobler du kabelen ut og inn igjen, får porten ofte et nytt nummer." }
Write-Host "Ferdig. Seriellogg: 115200 baud."
