# Flasher alle tilkoblede værstasjoner med den komplette flash-fila (som ny: Wi-Fi og innstillinger slettes).
# Trenger ikke kompilering: bruker fila fra siste GitHub-release, eller en fil du oppgir.
#
# Bruk:  .\flash_alle.ps1                        (alle CYD-er som er koblet til, siste release)
#        .\flash_alle.ps1 -Porter COM5,COM7      (bare disse)
#        .\flash_alle.ps1 -Fil release\paulsens_vaermelding_komplett.bin
param([string[]]$Porter = @(), [string]$Fil = "")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
. "$PSScriptRoot\verktoy\felles.ps1"

if (-not $Fil) {
  $Fil = Join-Path $env:TEMP "paulsens_vaermelding_komplett.bin"
  Write-Host "Laster ned komplett flash-fil fra siste release ..."
  Invoke-WebRequest -UseBasicParsing -OutFile $Fil `
    "https://github.com/paulsenjanerik/paulsens-vaermelding/releases/latest/download/paulsens_vaermelding_komplett.bin"
}
if (-not (Test-Path $Fil)) { throw "Fant ikke $Fil" }
if (-not $Porter) { $Porter = @(Get-CydPorts) }
if (-not $Porter) { throw "Fant ingen CYD på USB. Koble til, eller oppgi -Porter COMx." }

$esptool = Get-Esptool
$ok = @(); $feil = @()
foreach ($p in $Porter) {
  Write-Host "`n=== $p ==="
  & $esptool --chip esp32 --port $p --baud 921600 write_flash 0x0 $Fil
  if ($LASTEXITCODE -eq 0) { $ok += $p } else { $feil += $p }
}
Write-Host "`nFerdig: $($ok.Count) OK ($($ok -join ', '))"
if ($feil) { Write-Warning "Feilet: $($feil -join ', '). Prøv igjen, ev. med lavere fart eller hold BOOT-knappen inne." }
