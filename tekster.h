#ifndef TEKSTER_H
#define TEKSTER_H

// Alle tekster som vises på skjermen (kun norsk).
// NB: Fontene inneholder bare ASCII, Latin-1 (°æøåÆØÅ «» osv.) og tankestrek.
// Kjør verktoy/extract_unicode_chars.py på denne fila og paulsens_vaermelding.ino hvis du legger til nye spesialtegn.

#define APP_NAME "Paulsens værmelding"
#define CAPTIVE_SSID "Paulsens vaermelding"  // Wi-Fi-nettet ved oppsett (bare ASCII: æ vises feil på noen telefoner)

#define TXT_TEMP_PLACEHOLDER   "--°"
#define TXT_FEELS_LIKE         "Føles som"
#define TXT_SEVEN_DAY          "// 7 DAGER"
#define TXT_HOURLY             "// TIMER"  // kort, så den ikke går inn i NEDBØR til høyre
#define TXT_FETCHING           "Henter vær..."
#define TXT_NO_CONTACT         "Ingen kontakt"
#define TXT_STATUS_RETRY       "prøver igjen..."
#define TXT_STATUS_FALLBACK    "via Open-Meteo"     // yr svarte ikke, reservekilden brukes
#define TXT_STATUS_OLD         "! data fra %02d:%02d"
#define TXT_STATUS_OLD_NOTIME  "! gamle data"
#define TXT_COL_DAY           "DAG"      // høyeste temperatur kl. 06-18
#define TXT_COL_NIGHT          "NATT"     // laveste temperatur kl. 18-06
#define TXT_COL_PRECIP         "NEDBØR"
#define TXT_COL_TEMP           "TEMP"
#define TXT_WIND               "Vind"
#define TXT_WIND_CALM          "Vindstille"
#define TXT_TODAY             "I dag"
#define TXT_NOW                "Nå"

// Infolinja under «Føles som» (bytter hvert 4. sekund)
#define TXT_SUN                "Sol %02d:%02d–%02d:%02d"
#define TXT_POLAR_NIGHT        "Mørketid"
#define TXT_MIDNIGHT_SUN       "Midnattssol"
#define TXT_UV                 "UV-indeks %d"
#define TXT_PRECIP_IN          "%s om %d min"   // «Regn om 20 min»
#define TXT_PRECIP_RAIN        "Regn"
#define TXT_PRECIP_SLEET       "Sludd"
#define TXT_PRECIP_SNOW        "Snø"
#define TXT_DRY_IN             "Tørt om %d min"
#define TXT_ICE                "Glatt føre!"

// Farevarsel fra MET (stripe over varselboksen)
#define TXT_ALERT_YELLOW       "Gult"
#define TXT_ALERT_ORANGE       "Oransje"
#define TXT_ALERT_RED          "Rødt"
#define TXT_ALERT_NOW          "%s farevarsel: %s"
#define TXT_ALERT_AT           "%s farevarsel kl. %02d: %s"
#define TXT_ALERT_TOMORROW     "%s farevarsel i morgen: %s"

#define TXT_SETTINGS_TITLE     APP_NAME
#define TXT_BRIGHTNESS         "Lysstyrke:"
#define TXT_NIGHT_MODE         "Om natten:"
#define TXT_NIGHT_OPTIONS      "Vanlig lys\nDimmet\nSkjerm av\nNattklokke"  // rekkefølge = NightLevel
#define TXT_NIGHT_FROM         "Fra kl."
#define TXT_NIGHT_TO           "til"
#define TXT_THEME              "Modus:"
#define TXT_THEME_OPTIONS      "Mørk\nLys\nAuto (sol)"
#define TXT_SCHEME             "Farger:"
#define TXT_SCHEME_OPTIONS     "Gruvbox\nCatppuccin\nNord\nTokyo Night\nSolarized\nCyberpunk"  // rekkefølge = SCHEMES
#define TXT_LOCATION           "Sted:"
#define TXT_BTN_LOCATION       "Endre sted"
#define TXT_BTN_RESET_WIFI     "Nullstill Wi-Fi"
#define TXT_BTN_CALIBRATE      "Kalibrer berøring"
#define TXT_CLOSE              "Lukk"
#define TXT_MADE_BY            "Laget av Jan Erik"
#define TXT_DATA_CREDIT        "Værdata: MET Norway"

// «Om» (trykk på «Laget av Jan Erik» i innstillinger)
#define TXT_ABOUT_TITLE        "Om"
#define TXT_ABOUT_FMT \
  "Paulsens værmelding v%d\n\n" \
  "Wi-Fi: %s\n" \
  "Signal: %s (%d dBm)\n" \
  "IP-adresse: %s\n" \
  "Påslått: %u d %u t %u min\n" \
  "Siste værdata: %s\n" \
  "Ledig minne: %u KB\n\n" \
  "Værdata: MET Norway (CC BY 4.0)"
#define TXT_ABOUT_GOOD         "godt"
#define TXT_ABOUT_OK           "middels"
#define TXT_ABOUT_WEAK         "svakt"
#define TXT_ABOUT_NO_WIFI      "ikke tilkoblet"
#define TXT_ABOUT_NEVER        "ingen ennå"
#define TXT_ABOUT_MIN_AGO      "for %u min siden"

#define TXT_CHANGE_LOCATION    "Endre sted"
#define TXT_CITY               "By:"
#define TXT_CITY_PLACEHOLDER   "f.eks. Oslo"
#define TXT_SEARCH_RESULTS     "Søkeresultater"
#define TXT_NO_RESULTS         "Ingen treff"
#define TXT_SEARCHING          "Søker..."
#define TXT_SAVE               "Lagre"
#define TXT_CANCEL             "Avbryt"

#define TXT_RESET              "Nullstill"
#define TXT_RESET_CONFIRM \
  "Er du sikker på at du vil\n" \
  "nullstille Wi-Fi-\n" \
  "innstillingene?\n\n" \
  "Du må koble til nettet\n" \
  "\"" CAPTIVE_SSID "\"\n" \
  "på nytt med telefon\n" \
  "eller nettleser for å\n" \
  "sette opp Wi-Fi igjen."

// Wi-Fi-oppsett (vises første gang, eller når hjemmenettet ikke finnes)
#define TXT_WIFI_TITLE "Koble til Wi-Fi"
#define TXT_WIFI_STEPS \
  "1. Gå til Wi-Fi på mobilen\n" \
  "2. Velg " CAPTIVE_SSID "\n" \
  "3. Velg hjemmenettet og\n" \
  "    skriv passordet"
#define TXT_WIFI_HINT "Ingen side? Gå til 192.168.4.1"

#define TXT_CONNECTING         "> Kobler til Wi-Fi_"

#define TXT_CALIBRATE_HELP    "Trykk midt på\nden røde prikken"
#define TXT_CALIBRATE_DONE     "Kalibrering lagret"
#define TXT_CALIBRATE_ABORTED  "Kalibrering avbrutt"

// Easter egg: hold fingeren på værskjermen i 3 sekunder for en tilfeldig xkcd-stripe
#define TXT_XKCD_LOADING       "> henter xkcd_"
#define TXT_XKCD_FAILED        "Fant ingen tegneserie nå.\nPrøv igjen senere."
#define TXT_XKCD_BACK          "Trykk for å gå tilbake"


static const char *const TXT_WEEKDAYS[7] = { "Søn", "Man", "Tir", "Ons", "Tor", "Fre", "Lør" };

#endif
