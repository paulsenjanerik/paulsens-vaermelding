# Vedlikehold

Alt du trenger for å holde værstasjonene i live i mange år, også uten å ha sett koden på en stund.

## 1. Byggemiljø (én gang per PC)

```powershell
.\oppsett\installer.ps1
```

Skriptet installerer **ESP32-kjerne 2.0.17**, **lvgl 9.2.2**, **TFT_eSPI 2.5.43**, **XPT2046_Touchscreen 1.4**,
**WiFiManager 2.0.17** og **ArduinoJson 7.4.1**, og kopierer oppsettfilene i `oppsett/` inn i bibliotekene:

| Fil | Kopieres til | Hvorfor |
|---|---|---|
| `lv_conf.h` | `libraries/lvgl/src/lv_conf.h` | LVGL-oppsett (fargedybde, minne, fonter) |
| `TFT_eSPI_User_Setup.h` | `libraries/TFT_eSPI/User_Setup.h` | Pinner og driver for CYD (`ILI9341_2_DRIVER`) |
| `wm_strings_no.h` | `libraries/WiFiManager/wm_strings_no.h` | Norsk Wi-Fi-oppsettside (`build_opt.h` peker hit) |

Versjonene er låst. Ikke oppgrader til ESP32-kjerne 3.x eller nyere LVGL uten å teste grundig. API-ene er endret.
Krever også Python 3 med `pip install pyserial pillow cryptography` for verktøyene, og `gh` (GitHub CLI)
innlogget for publisering.

## 2. Publisere en ny versjon (OTA)

1. Gjør endringen. Øk `#define FW_VERSION` i `paulsens_vaermelding.ino` (heltall, alltid +1).
2. Skriv en linje i `CHANGELOG.md`.
3. **Test på én enhet med kabel:** `.\last_opp.ps1 COM5`. Se at den starter, henter vær og at serielloggen
   (115200 baud) viser `OTA: denne versjonen vN, nyeste vN-1` etter ca. 2 minutter.
4. `.\publiser.ps1 "Hva er nytt"`

`publiser.ps1` kompilerer, sjekker størrelsen, committer og pusher, og lager GitHub-release `vN` med:

- `firmware.bin` – programmet enhetene laster ned
- `version.txt` – versjonsnummeret enhetene sjekker
- `paulsens_vaermelding_komplett.bin` – hele flashminnet, for nye eller ødelagte enheter (se 4)

Til slutt sjekker skriptet at `releases/latest/download/version.txt` viser den nye versjonen.

### Når får enhetene den?

Enhetene sjekker **2 minutter etter oppstart**, **hver 3. time** og **kl. 03 hver natt**. I praksis har alle
enheter som står på, den nye versjonen innen 3 timer. De installerer og starter stille på nytt (skjermen blir
mørk et par sekunder). De starter ikke på nytt mens noen har innstillingene åpne.

### Sikkerhetsnett: automatisk tilbakerulling

ESP32 har to programplasser (`app0` og `app1`). En ny versjon skrives til den ledige plassen, og den gamle blir
liggende. Den nye versjonen er **på prøve** til den har klart en OTA-sjekk mot GitHub (ca. 2 minutter etter
oppstart). Det beviser at den kan oppdatere seg selv.

- Krasjer den nye versjonen, henger (vakthunden starter på nytt etter 2 min) eller mister strømmen før den er
  godkjent, starter ESP32 **den forrige versjonen** igjen.
- Den forrige versjonen husker at nyere versjon feilet (`otaBad` i flash), og prøver den ikke igjen før om
  **7 dager**. Publiser en rettet versjon med høyere nummer, så hentes den med en gang.
- Serielloggen viser `OTA: vN er ny og venter på godkjenning`, `OTA: vN er godkjent` eller
  `OTA: vN virket ikke og ble rullet tilbake til vM`.

Det sikkerhetsnettet **ikke** fanger: en versjon som starter og når GitHub, men viser feil eller har en logisk
feil. Da må en ny versjon publiseres. Derfor: test alltid med kabel først (punkt 3).

### Hvis noe går galt

| Problem | Løsning |
|---|---|
| Publiserte en dårlig versjon | Rett feilen, øk `FW_VERSION`, publiser igjen. Gå aldri ned i nummer: enhetene installerer bare høyere tall. |
| Vil trekke tilbake siste versjon | Publiser forrige kode med **nytt, høyere** nummer. (Sletter du releasen, peker «latest» på forrige, men enheter som allerede har den nye, blir stående.) |
| `gh release create` feilet etter push | Kjør `gh release create vN release\firmware.bin release\version.txt release\paulsens_vaermelding_komplett.bin --latest` |
| «latest» viser gammel versjon | GitHub bruker opptil et par minutter. Sjekk `https://github.com/paulsenjanerik/paulsens-vaermelding/releases/latest/download/version.txt` |

### Viktig for at OTA skal virke i mange år

- **Repoet må hete `paulsenjanerik/paulsens-vaermelding` og være offentlig.** Adressen er bygd inn i alle
  enheter (`OTA_BASE_URL`). Gi det aldri nytt navn, flytt det ikke og gjør det ikke privat.
  (Må det likevel flyttes: lag først en versjon med ny adresse, publiser den, og vent til alle enheter har den.)
- **Releasene må ha filene `firmware.bin` og `version.txt`** med akkurat de navnene, og være merket «Latest».
- **Sertifikater:** nedlastingen sjekkes først mot 8 faste rotsertifikater (`ota_sertifikater.h`), og hvis det
  feiler, mot hele Mozilla-lista med 150 røtter (`ota_rotbundle.h`). Begge veiene er testet på enhet.
  Lag lista på nytt omtrent én gang i året og publiser en versjon, så den holder seg fersk:
  `python verktoy/lag_ota_sertifikater.py`
- **Partisjonsoppsettet må være Minimal SPIFFS** (`min_spiffs`, to programplasser à 1,9 MB). Skriptene bruker det.
  Programmet er nå ca. 1,62 MB (82 %). `publiser.ps1` stopper hvis det blir for stort.
- **Partisjonstabellen kan ikke endres over nett.** Skal den endres, må alle enheter flashes med kabel.

## 3. Laste opp med kabel

```powershell
.\last_opp.ps1 COM5          # beholder Wi-Fi og innstillinger
.\last_opp.ps1 COM5 -Slett   # tømmer flashminnet først (som ny)
```

Portnummeret ser du i Enhetsbehandling (USB-SERIAL CH340) eller med `Get-PnpDevice -PresentOnly | ? FriendlyName -match COM`.
Får du «Could not open COMx», er porten i bruk (lukk seriellmonitoren) eller har fått nytt nummer etter at kabelen
ble koblet ut og inn.

## 4. Flashe alle enhetene før de gis bort

1. Publiser versjonen du vil levere (punkt 2), så finnes `paulsens_vaermelding_komplett.bin` i releasen.
2. Koble til så mange enheter du har USB-porter til.
3. `.\flash_alle.ps1` laster ned den komplette fila fra siste release og flasher alle tilkoblede CYD-er.
   Flashminnet blir som nytt: Wi-Fi, sted og innstillinger slettes.
4. For hver enhet: slå på, se at «Koble til Wi-Fi» kommer. Sett gjerne opp sted og test hjemme. Det som lagres
   (Wi-Fi, sted, farger) blir med, så sett det opp hos mottakeren hvis Wi-Fi-nettet er et annet.
5. Sjekk at Innstillinger → «Laget av Jan Erik (vN)» viser riktig versjon.

**Uten PC-verktøy** (f.eks. hos noen andre): åpn <https://espressif.github.io/esptool-js/> i Chrome eller Edge,
koble til enheten, velg `paulsens_vaermelding_komplett.bin` fra siste release, adresse **0x0**, og trykk Program.

## 5. Skjermbilder og testverktøy

Et eget testbygg med utviklerverktøy (aldri i releasene) kan ta skjermbilder over USB og styre skjermen:

```powershell
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path build_dev `
  --build-property "compiler.cpp.extra_flags=-DDEV_TOOLS" -u -p COM5 .
python verktoy/skjermbilde.py COM5 "M 1; vent 2; S docs/skjermbilder/hoved_lys.png"
```

Kommandoer: `S` skjermbilde, `T x y` trykk, `P lat lon navn` sted, `M n` modus, `C n` fargetema, `N`/`n`
nattklokke, `A n` falskt farevarsel, `O` OTA-sjekk, `B` OTA-sjekk via sertifikatlista, `H` minne.
Se bunnen av `paulsens_vaermelding.ino`. Husk å laste opp vanlig bygg etterpå (`.\last_opp.ps1`).

Seriellogg uten å starte enheten på nytt: åpne porten med DTR og RTS av (115200 baud).
Krasj: `xtensa-esp32-elf-addr2line -pfiaC -e build\paulsens_vaermelding.ino.elf <adresser fra loggen>`.

## 6. Eksterne tjenester enhetene er avhengige av

| Tjeneste | Brukes til | Hvis den forsvinner eller endres |
|---|---|---|
| `api.met.no` locationforecast 2.0 | Værvarsel (hvert 10. min) | Open-Meteo tar over automatisk («via Open-Meteo»). Oppdater koden hvis MET lager 3.0. |
| `api.met.no` metalerts 2.0, nowcast 2.0 | Farevarsler, radarregn | Stripa/radarlinja vises ikke. Resten virker. |
| `api.open-meteo.com` | Reserve for værvarsel | Bare reserve. |
| `geocoding-api.open-meteo.com` | Stedssøk | Kan ikke bytte sted. Lagret sted virker videre. |
| `github.com` releases | Oppdateringer | Ingen nye versjoner før det virker igjen. |
| `pool.ntp.org`, `time.google.com` | Klokka | Uten klokke: ingen nattmodus, Auto-tema blir mørkt. |
| `xkcd.com`, `wsrv.nl` | Påskeegget | Viser «Fant ingen tegneserie». |

MET krever at User-Agent har kontaktinfo (`MET_USER_AGENT`). Endrer du e-postadresse, oppdater den.
MET sine vilkår: <https://api.met.no/doc/TermsOfService>. Enhetene spør sjelden nok (vær hvert 10. min med
`If-Modified-Since`, varsler hver 30. min, radar hvert 5. min bare mens skjermen er på).

## 7. Robusthet som er bygd inn

- **Vakthund:** henger programmet i over 2 minutter, starter det på nytt.
- **Stille omstart kl. 04** hver natt (ikke mens en ny versjon er på prøve).
- **Nett nede:** prøver igjen etter 1, 2, 4, 8 og deretter hvert 10. minutt. Viser siste varsel med «! data fra HH:MM».
- **Wi-Fi borte:** kobler til igjen av seg selv. Ved vanlig oppstart (strøm av/på) prøver den i ca. 1 minutt
  før oppsettsiden åpnes. Etter stille omstart åpnes den aldri (nettet kommer som regel tilbake).
- **Glemte innstillinger** lukkes etter 3 minutter, så oppdateringer og nattomstart ikke blokkeres.
- **Boot-sjekken etter oppdateringer** venter på første værmelding, men aldri mer enn 10 minutter, så enhetene
  kan oppdateres selv om værtjenestene skulle slutte å virke.

## 8. Årlig sjekkliste

- [ ] `python verktoy/lag_ota_sertifikater.py` og publiser en versjon (fersk sertifikatliste)
- [ ] Sjekk at MET ikke har varslet at `locationforecast/2.0`, `metalerts/2.0` eller `nowcast/2.0` skal slutte
- [ ] Sjekk at `gh auth status` virker og at repoet er offentlig
- [ ] Se på releases-sida at siste versjon har alle tre filene
