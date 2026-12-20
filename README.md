# Paulsens værmelding

En liten værstasjon med berøringsskjerm, laget som julegave til familien (jul 2026).
Den viser været fra **yr / MET Norway** for der du bor, og oppdaterer seg selv over nett.

<p>
<img src="docs/skjermbilder/hoved_lys.png" width="200" alt="Hovedskjerm, lyst tema">
<img src="docs/skjermbilder/hoved_mork.png" width="200" alt="Hovedskjerm, mørkt tema">
<img src="docs/skjermbilder/timer_lys.png" width="200" alt="Time for time">
<img src="docs/skjermbilder/nattklokke.png" width="200" alt="Nattklokke">
</p>

## Hva den viser

- **Nå:** temperatur, «føles som» og værikon. Under går en infolinje som bytter hvert 4. sekund:
  vind og retning, sol opp/ned, UV-indeks (fra 3), regn fra radar («Regn om 20 min», «Tørt om 15 min»)
  og «Glatt føre!» når det er nedbør rundt null grader.
- **7 dager** eller **time for time** (trykk på boksen for å bytte), med høyeste dagtemperatur og laveste nattemperatur.
- **Farevarsler** fra MET som gul, oransje eller rød stripe (f.eks. «Oransje farevarsel: Kraftige vindkast»).
- **Om natten** (kl. 22–06): en svak klokke med temperatur. Et trykk gir fullt lys i 15 sekunder.
- Seks **fargetemaer** (Gruvbox er standard), hver med mørk og lys variant. Standard er «Auto»: lys mens sola er oppe.
- Alt på norsk. Stedssøk med norsk tastatur (æ, ø, å).

<p>
<img src="docs/skjermbilder/farevarsel.png" width="200" alt="Farevarsel">
<img src="docs/skjermbilder/innstillinger.png" width="200" alt="Innstillinger">
<img src="docs/skjermbilder/sted_tastatur.png" width="200" alt="Stedssøk med norsk tastatur">
<img src="docs/skjermbilder/om.png" width="200" alt="Om-siden">
</p>

## Dokumentasjon

| Dokument | For hvem |
|---|---|
| [Brukerveiledning](docs/BRUKERVEILEDNING.md) | Den som får værstasjonen. Kort, kan skrives ut. |
| [Vedlikehold](docs/VEDLIKEHOLD.md) | Den som vedlikeholder: publisere ny versjon, flashe enheter, OTA, feilsøking, nødprosedyrer. |
| [Arkitektur](docs/ARKITEKTUR.md) | Hvordan programmet er bygd opp, og feller å unngå. |
| [QA-rapport](docs/QA-RAPPORT.md) | Gjennomgangen før levering (20.12.2026): funn, rettelser og tester. |
| [Endringslogg](CHANGELOG.md) | Hva som er nytt i hver versjon. |

## Kort for vedlikeholderen

```powershell
.\oppsett\installer.ps1                 # én gang på en ny PC: kjerne, biblioteker og oppsettfiler
.\last_opp.ps1 COM5                     # bygg og last opp med kabel (test)
.\publiser.ps1 "Hva er nytt"            # ny versjon til alle enhetene (øk FW_VERSION først)
.\flash_alle.ps1                        # flash alle tilkoblede enheter med siste release (som nye)
```

Enhetene henter nye versjoner selv fra
[GitHub Releases](https://github.com/paulsenjanerik/paulsens-vaermelding/releases) (kl. 03, hver 3. time og
2 minutter etter oppstart). En ny versjon som krasjer eller ikke får kontakt med GitHub, rulles automatisk
tilbake. Se [Vedlikehold](docs/VEDLIKEHOLD.md).

## Maskinvare

ESP32-2432S028R, «Cheap Yellow Display» (CYD): ESP32 med 4 MB flash, 2,8" ILI9341-skjerm (240x320) og
XPT2046-berøring. Strøm via USB (micro-USB eller USB-C, avhengig av variant). 3D-printet kabinett.

## Mapper

| Sti | Innhold |
|---|---|
| `paulsens_vaermelding.ino` | Hele programmet (Arduino krever at den ligger i en mappe med samme navn) |
| `tekster.h` | Alle tekster på skjermen |
| `ota_sertifikater.h`, `ota_rotbundle.h` | Rotsertifikater for oppdatering over nett (genereres) |
| `lv_font_*.c` | Fonter og værikoner (genereres med `verktoy/lag_font.py`) |
| `publiser.ps1`, `last_opp.ps1`, `flash_alle.ps1` | Publisere, laste opp med kabel, flashe mange |
| `oppsett/` | Oppsettfiler som må inn i bibliotekene, og `installer.ps1` |
| `verktoy/` | Fonter, sertifikater, skjermbilder og felles skriptfunksjoner |
| `docs/` | Dokumentasjon og skjermbilder |

## Kilder og lisenser

Værdata, farevarsler og radar: [MET Norway](https://api.met.no) (CC BY 4.0). Reserve og stedssøk:
[Open-Meteo](https://open-meteo.com) (CC BY 4.0). Værikoner: Weather Icons (SIL OFL 1.1) via Meslo Nerd Font.
Fonter: Montserrat og Meslo LG (SIL OFL 1.1). Tegneserier i påskeegget: [xkcd](https://xkcd.com) (CC BY-NC 2.5).
