# QA-rapport før levering

**Dato:** 20.12.2026 · **Versjon:** v12 · **Maskinvare:** ESP32-2432S028R (CYD) · **Kjerne:** esp32 2.0.17

Hele `paulsens_vaermelding.ino` (ca. 3200 linjer), `tekster.h`, skriptene og OTA-kjeden er gått gjennom.
Rettelsene er testet på enhet over seriell med testbygget (`-DDEV_TOOLS`).

## Funn og rettelser

| # | Alvor | Funn | Rettelse | Testet |
|---|---|---|---|---|
| 1 | **Kritisk** | Hver ny versjon ble godkjent med en gang den startet (Arduino-standard). En release som krasjer eller henger ved oppstart, ville havnet i en evig omstartsløkke på **alle** enheter, og kunne bare fikses med kabel hos hver mottaker. | Tilbakerulling: `verifyRollbackLater()` = true, og versjonen godkjennes først når en OTA-sjekk har nådd GitHub. Krasj før det → bootloaderen starter forrige versjon. Mislykket versjon huskes i 7 dager (`otaBad`). Ingen nattlig omstart mens en versjon er på prøve. | Ja: test A (ny versjon godkjent etter 2 min) og test B (krasj før godkjenning → tilbake til forrige plass) |
| 2 | Høy | OTA stolte bare på 8 faste rotsertifikater. Bytter GitHub til en leverandør utenfor dem (GitHub byttet i 2024), stopper alle oppdateringer for godt. | Reserve: hele Mozilla-lista (150 røtter, 68 KB) i ESP-IDF-format, brukes ved TLS-feil. Lages av `verktoy/lag_ota_sertifikater.py`. | Ja: OTA-sjekk med faste røtter og med sertifikatlista (kommando `B`) |
| 3 | Høy | Glemte innstillinger blokkerte omstart etter oppdatering og nattlig omstart for alltid. | Innstillinger og meldingsbokser lukkes etter 3 min uten trykk. | Ja: åpnet, ventet 195 s, hovedskjermen var tilbake |
| 4 | Middels | Boot-sjekken etter oppdateringer krevde værdata. Hvis værtjenestene sluttet å virke, ble enhetene bare oppdatert kl. 03. | Boot-sjekk senest etter 10 min uansett. | Kodegjennomgang |
| 5 | Middels | Byggemiljøet var avhengig av filer som bare lå på én PC (`lv_conf.h`, TFT_eSPI-oppsett). | Kopiert til `oppsett/`, med `oppsett/installer.ps1` som installerer låste versjoner. | Filene sammenlignet med de som brukes i bygget |
| 6 | Middels | Ingen måte å gjenopprette en enhet uten byggemiljø. | Release får `paulsens_vaermelding_komplett.bin` (flash fra 0x0, også fra nettleser). `flash_alle.ps1` flasher alle tilkoblede. | Fila lages av samme `esptool merge_bin` som Espressif bruker |
| 7 | Lav | `version.txt` med søppel ga «versjon 0» og ble tolket som «ingen oppdatering». | Behandles som feil (prøver igjen senere). | Kodegjennomgang |
| 8 | Lav | Utdaterte kommentarer i `tekster.h` (feil filnavn, feil beskrivelse av påskeegget). | Rettet. | – |
| 9 | Lav | Stedssøket manglet æ, ø, å. | Norsk tastatur. | Ja: skrev «tromsø», fikk «Tromsø, Troms» |
| 10 | Lav | xkcd viste «Fant ingen tegneserie» (for streng minnesjekk). | Krever én ledig blokk + 40 KB ledig totalt. | Ja: stripe vist på enhet |

## Gjennomgått uten funn

- **Nettverksoppgave og køer:** én TLS om gangen, svar for gammelt sted kastes, køene har plass til alle jobbtyper.
- **MET-lesing:** strømmet med filter, tidsavbrudd satt riktig, `If-Modified-Since`, ingen store dokumenter.
- **Reserve og nye forsøk:** Open-Meteo når MET feiler; 1-2-4-8-10 min mellom forsøk; «! data fra HH:MM» etter 30 min.
- **Vakthund:** alle lange løkker (kalibrering, xkcd, OTA-nedlasting) mater vakthunden.
- **Tid:** `millis()`-sammenligninger med subtraksjon; daglig omstart hindrer overløp etter 49 dager.
- **Nattmodus, Auto-tema, solberegning** (mørketid/midnattssol håndtert), farevarsel-filter (bare land, innen 24 t).
- **Minne:** ca. 150 KB ledig i ro, laveste 67 KB under OTA med sertifikatlista, største blokk ca. 53 KB.
- **Flash:** 1 618 965 byte av 1 966 080 (82 %).
- **Personvern:** e-post i `MET_USER_AGENT` (krav fra MET, akseptert). Skjermbildene viser Kristiansand,
  og Wi-Fi-navn og IP-adresse er sladdet.

## Kjente begrensninger (bevisst)

- Vær, stedssøk og xkcd brukes uten sertifikatsjekk (`setInsecure`): dataene er ikke hemmelige, og det sparer
  minne. OTA har full sjekk, og ESP32 sjekker i tillegg SHA-256 for programmet.
- Sikkerhetsnettet fanger krasj og manglende nettkontakt, ikke logiske feil i en ny versjon. Test alltid med kabel først.
- Mister en enhet strømmen de ~2 minuttene en ny versjon er på prøve, rulles den tilbake og venter en uke.
- Etter stille omstart (kl. 04) åpnes ikke Wi-Fi-oppsettet. Ny router krever at strømmen tas av og på.
- Enhetene sender ingen data tilbake. Status ses bare på Om-siden eller i serielloggen.

## Testlogg (utdrag fra serielloggen)

```
OTA: denne versjonen v12, nyeste v11                       ← faste røtter
OTA: denne versjonen v12, nyeste v11                       ← sertifikatlista (B)
X: kopiert app0 -> app1, starter på nytt                   ← test A
OTA: kjører fra app1
OTA: v12 er ny og venter på godkjenning
OTA: v12 er godkjent                                       ← etter første OTA-sjekk
X: kopiert app1 -> app0, starter på nytt                   ← test B
OTA: v12 er ny og venter på godkjenning
K: krasjer med vilje
abort() was called at PC 0x400dd6be on core 1
OTA: kjører fra app1                                       ← rullet tilbake
```

## Før enhetene gis bort

- [ ] Godkjenn utseendet (lyst tema) på enheten
- [ ] `.\publiser.ps1 "Leveringsversjon"` (v12)
- [ ] `.\flash_alle.ps1` på alle enhetene
- [ ] Slå på hver enhet, se at den henter vær og viser v12 i innstillingene
- [ ] Legg ved `docs/BRUKERVEILEDNING.md` (skriv ut)
