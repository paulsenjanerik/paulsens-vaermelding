# Paulsens værmelding

Værstasjon for ESP32 «Cheap Yellow Display» (CYD, 2,8" ILI9341 240x320 med XPT2046-berøring).
Laget av Jan Erik til familien Paulsen (jul 2026).

Viser vær fra **yr / MET Norway** (api.met.no) for valgt sted: temperatur (rød for pluss, blå for minus),
«føles som», vind med retning, værikon, og et 7-dagers varsel eller timevarsel (trykk på boksen for å bytte).

Utseende: terminal/neon med monospace-skrift, mørkt eller lyst tema (Auto: lyst mens sola er oppe).
Fargene ligger i `PAL_DARK` / `PAL_LIGHT`.

## Bruk

**Første oppstart / ny Wi-Fi**
1. Skjermen viser tre korte steg.
2. Koble telefonen til Wi-Fi-nettet **«Paulsens vaermelding»** (uten æ, så alle telefoner viser det riktig).
3. Velg hjemmenettet og skriv passord (kommer ingen side: gå til http://192.168.4.1).
4. Etter 5 minutter uten oppsett starter enheten på nytt og prøver igjen.

**Innstillinger** (trykk på skjermen):
- Lysstyrke
- Om natten: Vanlig lys / Dimmet / Skjerm av (standard, kl. 22–06). Et trykk gir fullt lys i 15 sekunder.
- Tema, sted (søk etter by), kalibrer berøring, nullstill Wi-Fi
- Nederst: «Laget av Jan Erik (vN)» og «Værdata: MET Norway». vN er programversjonen.

**Easter egg:** hold fingeren på værskjermen i 3 sekunder for en tilfeldig xkcd-stripe
(trykk for alt-teksten, trykk igjen for å gå tilbake).

## Oppdatering over nett (OTA)

Enhetene sjekker `version.txt` i siste release på
[GitHub](https://github.com/paulsenjanerik/paulsens-vaermelding/releases) kl. 03 hver natt og 2 minutter
etter oppstart. Er tallet høyere enn `FW_VERSION`, lastes `firmware.bin` ned og installeres, og enheten
starter stille på nytt.

**Publisere en ny versjon:**
1. Øk `FW_VERSION` i `paulsens_vaermelding.ino`
2. `.\publiser.ps1 "Hva er nytt"` (kompilerer, committer, pusher og lager GitHub-release)

Nedlastingen sjekkes mot rotsertifikatene i `ota_sertifikater.h` (lages med `python lag_ota_sertifikater.py`),
og ESP32 sjekker SHA-256 for programmet før det tas i bruk. Feiler noe, kjører den gamle versjonen videre.

## Robusthet

- **Henting i bakgrunnen:** vær, stedssøk og oppdateringer hentes i en egen FreeRTOS-oppgave (`net_task`),
  så skjermen svarer på trykk mens den venter på nettet.
- **Vakthund:** henger hovedløkka eller nettverksoppgaven i over 2 minutter, starter enheten på nytt.
- **Daglig omstart** kl. 04 (stille: skjermen holdes mørk til klokka er kjent, og Wi-Fi-oppsettsiden åpnes ikke).
- **Reserve:** svarer ikke MET, hentes data fra Open-Meteo («via Open-Meteo» vises). Feiler begge, vises
  forrige varsel; etter 30 min står «! data fra HH:MM». Nye forsøk etter 1, 2, 4, 8, deretter hvert 10. min.

## Bygge og laste opp

- Arduino IDE / arduino-cli, ESP32-kjerne **esp32:esp32 2.0.17**
- Kortet: «ESP32 Dev Module», **Partition Scheme: Minimal SPIFFS (1.9MB APP with OTA)**.
  Huge APP har ikke plass til to programmer, og da virker ikke OTA. Programmet er ca. 1,7 MB av 1,9 MB.
- Biblioteker: lvgl 9.2.2, TFT_eSPI 2.5.43, XPT2046_Touchscreen 1.4, WiFiManager 2.0.17, ArduinoJson 7.4.1
- TFT_eSPI må være satt opp for CYD (`ILI9341_2_DRIVER`) i `libraries/TFT_eSPI/User_Setup.h`.
- `wm_strings_no.h` må også kopieres til `libraries/WiFiManager/` (`build_opt.h` peker på den).

Med USB-kabel (ny enhet): `.\last_opp.ps1 COM5`. Får du «Could not open COM5», kobler du kabelen ut og inn igjen.

## Filer

| Fil | Innhold |
|---|---|
| `paulsens_vaermelding.ino` | Hele programmet |
| `tekster.h` | Alle tekster på skjermen (kun norsk) |
| `ota_sertifikater.h` | Rotsertifikater for OTA (generert) |
| `publiser.ps1` / `last_opp.ps1` | Publiser ny versjon / last opp med kabel |
| `lv_font_*.c`, `lag_font.py` | Fonter og værikoner (lages med Pillow) |
| `wm_strings_no.h`, `build_opt.h` | Norsk Wi-Fi-oppsettside |
| `extract_unicode_chars.py` | Viser hvilke spesialtegn tekstene bruker |

## Tekniske detaljer

- **Værdata:** `api.met.no/weatherapi/locationforecast/2.0/complete`, hvert 10. minutt, med `If-Modified-Since`.
  MET krever User-Agent med kontaktinfo (`MET_USER_AGENT`).
- **Stedssøk:** Open-Meteo geocoding (`language=nb`). **Tid:** NTP med norsk tidssone.
- Pinner: berøring IRQ 36, MOSI 32, MISO 39, CLK 25, CS 33. Bakgrunnslys på pinne 21.

## Lisens / kilder

Værdata fra MET Norway (CC BY 4.0), med Open-Meteo (CC BY 4.0) som reserve. Stedsdata fra Open-Meteo.
