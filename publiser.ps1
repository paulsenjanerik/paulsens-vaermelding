# Publiserer en ny versjon. Alle værstasjonene henter den automatisk (kl. 03 om natten, hver 3. time,
# og 2 minutter etter at de slås på) og starter på nytt med den.
#
# 1. Øk FW_VERSION i paulsens_vaermelding.ino og skriv hva som er nytt i CHANGELOG.md
# 2. Test på én enhet med kabel:  .\last_opp.ps1 COM5
# 3. Kjør:  .\publiser.ps1 "Kort beskrivelse av hva som er nytt"
#
# Releasen får tre filer:
#   firmware.bin                    – selve programmet (det enhetene laster ned over nett)
#   version.txt                     – versjonsnummeret (det enhetene sjekker)
#   paulsens_vaermelding_komplett.bin – hele flashminnet fra adresse 0 (for nye/ødelagte enheter, se docs/VEDLIKEHOLD.md)
param([string]$Notater = "")
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
. "$PSScriptRoot\verktoy\felles.ps1"

$m = Select-String -Path paulsens_vaermelding.ino -Pattern '^#define FW_VERSION (\d+)'
if (-not $m) { throw "Fant ikke FW_VERSION i paulsens_vaermelding.ino" }
$ver = [int]$m.Matches[0].Groups[1].Value
$tag = "v$ver"

gh release view $tag *> $null
if ($LASTEXITCODE -eq 0) { throw "Versjon $tag er allerede publisert. Øk FW_VERSION først." }
$branch = git rev-parse --abbrev-ref HEAD
if ($branch -ne "main") { throw "Du står på grenen '$branch'. Publiser fra main." }

Write-Host "Kompilerer versjon $ver ..."
Build-Firmware -BuildPath build   # vanlig bygg, aldri med utviklerverktøyene (DEV_TOOLS)

$app = "build\paulsens_vaermelding.ino.bin"
$size = (Get-Item $app).Length
if ($size -gt $MaxAppSize) { throw "Programmet er for stort for OTA ($size > $MaxAppSize byte)" }
if ($size -gt 0.95 * $MaxAppSize) { Write-Warning "Programmet bruker over 95 % av plassen ($size byte)." }

New-Item -ItemType Directory -Force release | Out-Null
Copy-Item $app release\firmware.bin -Force
Set-Content release\version.txt "$ver" -NoNewline
New-MergedImage -BuildPath build -Out release\paulsens_vaermelding_komplett.bin

# Kildekoden for versjonen legges på GitHub sammen med programfila
if (git status --porcelain) {
  git add -A
  git commit -m "Versjon $ver" -m $Notater
}
git push
if ($LASTEXITCODE -ne 0) { throw "git push feilet" }

if (-not $Notater) { $Notater = "Versjon $ver" }
gh release create $tag release\firmware.bin release\version.txt release\paulsens_vaermelding_komplett.bin `
  --title "Versjon $ver" --notes $Notater --latest
if ($LASTEXITCODE -ne 0) { throw "Kunne ikke lage release" }

# Kontroll: det enhetene ser (GitHub kan bruke et minutt på å oppdatere «latest»)
Start-Sleep -Seconds 20
for ($i = 0; $i -lt 6; $i++) {
  try {
    $seen = (Invoke-WebRequest -UseBasicParsing "https://github.com/paulsenjanerik/paulsens-vaermelding/releases/latest/download/version.txt").Content
    if ([string]$seen -eq "$ver") { Write-Host "Ferdig: versjon $ver er publisert, og enhetene ser den."; exit 0 }
  } catch { }
  Start-Sleep -Seconds 15
}
Write-Warning "Releasen er laget, men GitHub viser ikke versjon $ver som nyeste ennå. Sjekk om et par minutter."
