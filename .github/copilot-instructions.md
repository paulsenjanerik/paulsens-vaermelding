# Handover: Paulsens værmelding (for GitHub Copilot)

Værstasjon for ESP32 «Cheap Yellow Display» (CYD, 240x320 ILI9341 + XPT2046-berøring).
Eieren (Jan Erik) lager flere enheter som julegave til familien (jul 2026). Enhetene skal stå hjemme
hos andre uten vedlikehold. **Robusthet og enkelhet går foran nye funksjoner.**

## Regler for prosjektet
- **Kun norsk** på skjermen. Ikke legg til flere språk. Alle tekster ligger i `tekster.h`.
- Fontene har bare ASCII + Latin-1 (æøåÆØÅ, «», °). Nye spesialtegn krever nye fonter (`lag_font.py`).
- «Laget av Jan Erik» skal stå i innstillingene (ikke på oppstartskjermen).
- Værdata fra yr/MET (api.met.no) med Open-Meteo som reserve. `MET_USER_AGENT` må ha kontaktinfo.
- Brukeren skriver norsk; svar på norsk.

## Bygg og opplasting
- ESP32-kjerne **esp32:esp32 2.0.17**, lvgl 9.2.2, TFT_eSPI 2.5.43, XPT2046_Touchscreen 1.4,
  WiFiManager 2.0.17, ArduinoJson 7.4.1.
- **Partisjon: `min_spiffs`** (FQBN `esp32:esp32:esp32:PartitionScheme=min_spiffs`). Ikke `huge_app`:
  den har ikke OTA. Programmet er ca. 1,55 MB av 1,9 MB (79 %), så hold øye med størrelsen.
- arduino-cli: `%LOCALAPPDATA%\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`
- Med kabel: `.\last_opp.ps1 COM5`. Seriellogg 115200 baud.
- `wm_strings_no.h` må også ligge i `libraries/WiFiManager/` (`build_opt.h` peker på den).

## Publisere ny versjon (OTA)
1. Øk `#define FW_VERSION` i `paulsens_vaermelding.ino` (nå: 11).
2. `.\publiser.ps1 "Hva er nytt"`. Skriptet kompilerer, committer, pusher og lager GitHub-release `vN`
   med `firmware.bin` + `version.txt`.
Enhetene sjekker `https://github.com/paulsenjanerik/paulsens-vaermelding/releases/latest/download/version.txt`
kl. 03 og 2 min etter oppstart, installerer hvis tallet er høyere, og starter stille på nytt.
Testet ende til ende v1 → v2 den 2026-12-06.

## Arkitektur (paulsens_vaermelding.ino)
- **Hovedløkka** (`loop`, kjerne 1): LVGL, berøring, `process_net_results()`. Bare hovedløkka får kalle `lv_*`.
- **Nettverksoppgaven** `net_task` (FreeRTOS, kjerne 1, prioritet 1, 16 KB stabel): jobber via `job_q`
  (`JOB_WEATHER`, `JOB_GEOCODE`, `JOB_OTA`, `JOB_ALERTS`, `JOB_NOWCAST`), svar via `result_q`.
  Skriver i `steps_new` / `places_new` / `alert_new` / `nowcast_new`.
  Hovedløkka kopierer til `steps` / `places`. `location_gen` gjør at svar for et gammelt sted kastes.
  `net_mutex` sørger for én TLS-forbindelse om gangen (xkcd-easter-egget tar den også).
- **Vakthund**: `esp_task_wdt` 120 s for hovedløkka og nettverksoppgaven. Lange ventesløyfer i hovedtråden
  må kalle `feed_wdt()`; i nettverksoppgaven brukes `esp_task_wdt_reset()`.
- **Stille omstart** (`quiet_restart`): `RTC_NOINIT`-flagg gjør at neste oppstart holder skjermen mørk
  til klokka er kjent og ikke åpner Wi-Fi-portalen. Brukes kl. 04 hver natt og etter OTA.
- Tema (pref-nøkkel `colors`, 0 = Gruvbox): palettene `PAL_*` samles i `SCHEMES` (mørk + lys per palett); `color_scheme` og `theme_mode` (Mørk/Lys/Auto
  følger `sun_times`) velger `wanted_palette()`. Temperaturer farges med `temp_color()` (gradient).
- Nattmodus (pref-nøkkel `nightMode`, standard Nattklokke): `night_level` = Vanlig / Dimmet (`NIGHT_DIM_BRIGHTNESS` = 4) / Skjerm av / Nattklokke
  (`NIGHT_CLOCK_BRIGHTNESS` = 6, eget objekt på `lv_layer_top()`).
- Infolinja `lbl_ticker` (`update_ticker`, `TickerKind`): vind, sol, UV, radarregn, glatt føre. Farevarsel-stripa
  `alert_bar` (`render_alert`) skjuler overskriften over varselboksen mens et varsel gjelder.
- Strømpriser er fjernet med vilje (familien har Norgespris). Ikke legg dem inn igjen.

## Feller vi har gått i (ikke gjør dem igjen)
- **Kjør ikke nettverksoppgaven på kjerne 0.** Da ble TLS-lesingen sultet ut av Wi-Fi-oppgavene, og
  MET-svaret stoppet midt i.
- **Les ikke MET-svaret som ett stort JsonDocument** (ca. 60 KB). `parse_met_response` leser ett tidssteg
  om gangen fra strømmen. LVGL bruker vanlig `malloc`, så går minnet tomt, krasjer tegningen.
- **Bruk `json_stream(http)`**, ikke `http.getStream()`, når ArduinoJson skal lese. `WiFiClientSecure::setTimeout`
  (sekunder) setter ikke `Stream::_timeout` (1 s), og da gir et lite opphold «IncompleteInput».
- Arduino lager funksjonsprototyper foran den første funksjonen i fila. Typer (`ForecastStep`, `NetJob` osv.)
  må deklareres før den første funksjonsdefinisjonen.
- `lv_font_mono_bold_40.c` har `fallback = NULL`. `lag_font.py` kan legge inn en reservefont igjen; da kommer
  Montserrat 42 (ca. 140 KB) tilbake i programmet. Fonten har bare sifre, minus, C og °.
- OTA-sertifikater: `ota_sertifikater.h` lages med `python lag_ota_sertifikater.py`. Bytter GitHub
  sertifikatleverandør, må fila lages på nytt, ellers slutter OTA å virke.

## Åpne oppgaver
1. Justere `NIGHT_DIM_BRIGHTNESS` og `NIGHT_CLOCK_BRIGHTNESS` når de er sett i mørket.
2. Sjekke alle seks paletter (særlig lyse varianter) for kontrast på enheten.
3. Flashe de nye enhetene med kabel (`.\last_opp.ps1 COMx`, se README). Deretter tar OTA over.
4. Slette gamle mappa `Documents/Arduino/weather` (utdatert; sikkerhetskopi i `weather_backup_2026-12-06`).

Gjort 2026-12-06: UI-fiks (kun bynavn i topp, nedbørkolonne, innstillinger uten overlapp), fargetemaer
(`SCHEMES`, pref-nøkkel `scheme`), OTA v2 → v3 testet på enhet. Skjermen er sjekket visuelt på hoved- og innstillingsskjermen; stedssøk er ikke testet.

## Arbeidsmåte
- Kompiler etter hver endring. Last opp og les serielloggen når det er mulig (PowerShell `System.IO.Ports.SerialPort`).
- Krasj: dekod med `xtensa-esp32-elf-addr2line.exe -pfiaC -e build/paulsens_vaermelding.ino.elf <adresser>`.
- Ikke publiser en release uten at den er testet på enheten med kabel først: en feil kan nå alle enhetene.
