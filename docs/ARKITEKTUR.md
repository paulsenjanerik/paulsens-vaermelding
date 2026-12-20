# Arkitektur

Hele programmet ligger i `paulsens_vaermelding.ino` (ca. 3200 linjer), med tekster i `tekster.h`.
Prioritet: **robusthet og enkelhet foran nye funksjoner.** Enhetene står hos andre uten vedlikehold.

## Regler

- **Kun norsk** på skjermen. Alle tekster i `tekster.h`.
- Fontene har ASCII, Latin-1 (æøåÆØÅ, «», °) og tankestrek. Nye tegn krever nye fonter (`verktoy/lag_font.py`).
  `lv_font_mono_bold_40` (stor temperatur og nattklokke) har bare sifre, minus, C og °, ikke kolon.
- «Laget av Jan Erik» står i innstillingene. Strømpriser er fjernet med vilje (familien har Norgespris).
- MET krever User-Agent med kontaktinfo (`MET_USER_AGENT`) og kreditering («Værdata: MET Norway»).

## Oppgaver og tråder

```
Kjerne 1, prioritet 1 (deler tiden)
 ┌──────────────── loop() ─────────────────┐        ┌──────── net_task ────────┐
 │ LVGL (lv_timer_handler), berøring       │ job_q  │ JOB_WEATHER  MET → Open-Meteo │
 │ process_net_results()  ◄────────────────┼────────┤ JOB_GEOCODE  Open-Meteo     │
 │ fetch_weather(), request_extras(),      ├───────►│ JOB_ALERTS   MetAlerts      │
 │ request_ota()                           │result_q│ JOB_NOWCAST  nowcast        │
 │ update_clock() hvert sekund (LVGL-timer)│        │ JOB_OTA      GitHub         │
 └─────────────────────────────────────────┘        └──────────────────────────────┘
```

- **Bare hovedløkka kaller `lv_*`.** Nettverksoppgaven skriver i egne buffere (`steps_new`, `places_new`,
  `alert_new`, `nowcast_new`); hovedløkka kopierer når svaret kommer i `result_q`.
- `location_gen` øker når stedet byttes. Svar for et gammelt sted kastes.
- `net_mutex`: én TLS-forbindelse om gangen (hver tar 40–50 KB). xkcd-påskeegget tar den også.
- **Vakthund** (`esp_task_wdt`, 120 s) for begge. Lange ventesløyfer i hovedtråden kaller `feed_wdt()`;
  nettverksoppgaven kaller `esp_task_wdt_reset()`.

## Data

| Kilde | Funksjon | Hvor ofte | Merknad |
|---|---|---|---|
| MET locationforecast/2.0/complete | `fetch_met`, `parse_met_response` | 10 min | Leses ett tidssteg om gangen fra strømmen med filter (få hundre byte RAM). `If-Modified-Since` → 304. |
| Open-Meteo forecast | `fetch_open_meteo` | Når MET feiler | Timeverdier i 8 døgn, WMO-koder → `WxKind`. |
| MET metalerts/2.0 | `fetch_alerts` | 30 min | Alvorligste landvarsel nå eller innen 24 t. |
| MET nowcast/2.0 | `fetch_nowcast` | 5 min, bare skjerm på | 422 = utenfor dekning → spør ikke mer for stedet. |
| Open-Meteo geocoding | `geocode_query` | Ved søk | `language=nb`. |
| GitHub releases | `job_ota` | Se OTA | |

`ForecastStep` (temp, føles som, vind, retning, symbol 1 t / 6 t, nedbør, min/maks 6 t, UV) lagres i `steps[200]`.
`render_weather()` finner gjeldende time (`cur_start`) og regner ut 7-dagersvarselet: dag = høyeste kl. 06–18,
natt = laveste kl. 18–06, symbol = 6-timersperioden nærmest kl. 12.

## Skjerm

- `create_ui()` bygger hovedskjermen; `rebuild_ui()` bygger den på nytt ved temabytte.
- Tema: `PAL_*`-paletter samlet i `SCHEMES` (mørk + lys). `wanted_palette()` velger etter `theme_mode`
  (Mørk/Lys/Auto etter `sun_times()`). Rekkefølgen i `TXT_SCHEME_OPTIONS` må være lik `SCHEMES`.
  Den lyse Gruvbox-paletten er justert for skjermen (den trekker blasse farger mot blågrått).
- Infolinja `lbl_ticker` (`update_ticker`, `TickerKind`): vind, sol, UV, radarregn, glatt føre.
- Farevarsel-stripa `alert_bar` (`render_alert`) dekker overskriften over boksen.
- Nattklokka ligger på `lv_layer_top()` over alt annet.
- Innstillinger: `create_settings_window()`; stedssøk `create_location_dialog()` med norsk tastatur
  (`KB_MAP_LOWER/UPPER`). Innstillinger lukkes etter `SETTINGS_TIMEOUT_MS` uten trykk.

## Innstillinger i flash (Preferences, navnerom `weather`)

| Nøkkel | Innhold |
|---|---|
| `latitude`, `longitude`, `location` | Sted |
| `nightMode`, `nightStart`, `nightEnd` | Nattmodus (standard Nattklokke 22–06) |
| `brightness`, `theme`, `colors` | Lys, modus (standard Auto), fargetema (0 = Gruvbox) |
| `calX0` … `calY1` | Berøringskalibrering |
| `otaTry`, `otaBad`, `otaBadAt` | OTA-tilbakerulling (se under) |

Endrer du betydningen av en verdi, bytt nøkkelnavn (slik `scheme` → `colors` og `night` → `nightMode`),
ellers beholder enhetene gamle verdier.

## Oppdatering over nett (OTA)

1. `request_ota()` legger `JOB_OTA` i køa: 2 min etter oppstart (etter første værmelding, maks 10 min),
   hver 3. time og kl. 03.
2. `job_ota()` henter `version.txt`. Er tallet høyere enn `FW_VERSION` (og ikke en versjon som nylig ble rullet
   tilbake), hentes `firmware.bin` i biter på 2 KB inn i `Update`.
3. TLS: `ota_get()` prøver de faste røttene (`OTA_ROOT_CAS`), og ved TLS-feil hele Mozilla-lista (`OTA_ROOT_BUNDLE`).
4. `Update.end()` sjekker bildet (SHA-256) og setter ny oppstartspartisjon. Hovedløkka lagrer `otaTry` og
   gjør `quiet_restart()` når ingen bruker innstillingene.
5. **Prøvetid:** `verifyRollbackLater()` returnerer `true`, så Arduino-kjernen godkjenner ikke den nye versjonen
   automatisk. `ota_mark_valid()` kalles først når en OTA-sjekk har nådd GitHub. Starter enheten på nytt før det,
   ruller bootloaderen tilbake. `ota_boot_bookkeeping()` oppdager det (`otaTry` > `FW_VERSION`) og setter `otaBad`.

## Stille omstart

`quiet_restart()` setter et `RTC_NOINIT`-flagg. Neste oppstart holder skjermen mørk til klokka er kjent og åpner
ikke Wi-Fi-portalen. Brukes kl. 04 og etter OTA.

## Minne og plass

- Flash: ca. 1,62 MB av 1,9 MB (82 %). Sertifikatlista tar 68 KB, fontene mest av resten.
- RAM: ca. 150 KB ledig i ro, laveste målt ca. 60–70 KB (under TLS). LVGL bruker vanlig `malloc`.
- Største blokk er ofte ca. 50 KB. xkcd-bildet (opptil ~50 KB) sjekker både største blokk og totalt ledig.

## Feller vi har gått i (ikke gjør dem igjen)

- **Kjør ikke nettverksoppgaven på kjerne 0.** TLS-lesingen ble sultet ut av Wi-Fi-oppgavene.
- **Les ikke MET-svaret som ett stort JsonDocument** (ca. 60 KB): Wi-Fi gikk tom for buffere og tegningen krasjet.
- **Bruk `json_stream(http)`**, ikke `http.getStream()`: `WiFiClientSecure::setTimeout` setter ikke
  `Stream::_timeout` (1 s), og et lite opphold gir «IncompleteInput».
- Arduino lager funksjonsprototyper foran første funksjon. Typer må deklareres før første funksjonsdefinisjon.
- `lv_font_mono_bold_40.c` har `fallback = NULL`. Med Montserrat 42 som reserve kom 140 KB tilbake i programmet.
- C++ krever cast for `lv_buttonmatrix_ctrl_t` i tastaturkartene (`KB_KEY`, `KB_FN`, `KB_CHK`).
- Nye pref-standarder slår ikke inn på enheter som har lagret en verdi: bytt nøkkelnavn.
