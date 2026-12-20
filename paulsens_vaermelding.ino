// Paulsens værmelding – ESP32 + 240x320 TFT med berøring.
// Værdata: MET Norway / yr (api.met.no, CC BY 4.0). Stedssøk: Open-Meteo geocoding.

#include <Arduino.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <math.h>
#include <lvgl.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>
#include <Update.h>
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_jpg_decode.h"  // JPEG-dekoder fra ESP32-kjernen (esp32-camera), brukes til xkcd
#include "esp_ota_ops.h"
#include "tekster.h"
#include "ota_sertifikater.h"
#include "ota_rotbundle.h"
#ifdef DEV_TOOLS  // testbygg med skjermbilder over seriell (se nederst i fila)
#include "display/lv_display_private.h"
static void dev_install(lv_display_t *disp);
static bool dev_touch_read(lv_indev_data_t *data);
static void dev_poll();
#endif

// ---------- Versjon og oppdatering over nett (OTA) ----------
// Øk FW_VERSION før hver publisering (publiser.ps1 leser tallet herfra).
// Enhetene sjekker version.txt i siste GitHub-release og installerer firmware.bin hvis tallet er høyere.
// NB: Krever partisjonsoppsettet «Minimal SPIFFS» (min_spiffs), som har plass til to programmer.
#define FW_VERSION 12
#define OTA_BASE_URL "https://github.com/paulsenjanerik/paulsens-vaermelding/releases/latest/download/"
#define OTA_CHECK_HOUR 3              // daglig sjekk etter ny versjon (lokal tid)
#define OTA_BOOT_CHECK_MS 120000UL    // og én gang 2 min etter oppstart
#define OTA_INTERVAL_MS (3UL * 3600UL * 1000UL)  // og deretter hver 3. time
#define OTA_BOOT_CHECK_MAX_MS 600000UL  // boot-sjekken venter på første værmelding, men aldri lenger enn 10 min
#define OTA_BAD_RETRY_S (7L * 86400L)   // en versjon som ble rullet tilbake, prøves igjen først etter en uke
// Sikkerhetsnett: en ny versjon må bevise at den kan nå GitHub (sjekke etter oppdateringer) før den
// godkjennes. Krasjer den eller starter på nytt før det, går ESP32 automatisk tilbake til forrige versjon.
#define SETTINGS_TIMEOUT_MS 180000UL    // innstillinger lukkes av seg selv etter 3 min uten trykk
#define DAILY_RESTART_HOUR 4          // stille omstart hver natt for å holde enheten frisk
#define DAILY_RESTART_MIN_UPTIME_MS (6UL * 3600UL * 1000UL)
#define WDT_TIMEOUT_S 120             // vakthund: starter på nytt hvis programmet henger lenger enn dette

// ---------- Maskinvare ----------
#define XPT2046_IRQ 36   // T_IRQ
#define XPT2046_MOSI 32  // T_DIN
#define XPT2046_MISO 39  // T_OUT
#define XPT2046_CLK 25   // T_CLK
#define XPT2046_CS 33    // T_CS
#define LCD_BACKLIGHT_PIN 21
#define SCREEN_WIDTH 240
#define SCREEN_HEIGHT 320
#define DRAW_BUF_SIZE (SCREEN_WIDTH * SCREEN_HEIGHT / 10 * (LV_COLOR_DEPTH / 8))

// ---------- Standardverdier ----------
#define LATITUDE_DEFAULT "58.1467"
#define LONGITUDE_DEFAULT "7.9956"
#define LOCATION_DEFAULT "Kristiansand"
#define BRIGHTNESS_DEFAULT 120
#define BRIGHTNESS_MIN 10
#define NIGHT_START_DEFAULT 22
#define NIGHT_END_DEFAULT 6
// Om natten: vanlig lys, dimmet, skjerm av eller nattklokke (svak klokke på svart)
enum NightLevel : uint8_t { NIGHT_NORMAL = 0, NIGHT_DIM = 1, NIGHT_OFF = 2, NIGHT_CLOCK = 3 };
#define NIGHT_LEVEL_COUNT 4
#define NIGHT_LEVEL_DEFAULT NIGHT_CLOCK
#define NIGHT_DIM_BRIGHTNESS 4
#define NIGHT_CLOCK_BRIGHTNESS 6
#define TOUCH_X0_DEFAULT 200
#define TOUCH_X1_DEFAULT 3700
#define TOUCH_Y0_DEFAULT 240
#define TOUCH_Y1_DEFAULT 3800

// Norsk tid med automatisk sommertid
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"

#define UPDATE_INTERVAL_MS 600000UL   // 10 min ved suksess
#define RETRY_INTERVAL_MS 60000UL     // 1 min etter feil
#define WIFI_PORTAL_TIMEOUT_S 300     // Wi-Fi-portalen ved oppstart gir opp etter 5 min
#define HTTP_TIMEOUT_MS 15000
#define NIGHT_WAKE_MS 15000
#define STALE_MS 1800000UL            // varsle «gamle data» når siste vellykkede henting er over 30 min gammel
#define ALERTS_INTERVAL_MS (30UL * 60UL * 1000UL)   // farevarsler fra MET
#define NOWCAST_INTERVAL_MS (5UL * 60UL * 1000UL)   // nedbør fra radar (bare mens skjermen er på)
#define NOWCAST_MAX_AGE_S (20 * 60)                 // eldre radarvarsel vises ikke
#define TICKER_MS 4000UL                            // infolinja bytter innhold så ofte


// MET krever at User-Agent identifiserer appen og har kontaktinfo (e-post eller nettside).
// Se https://api.met.no/doc/TermsOfService
#define MET_USER_AGENT "PaulsensVaermelding/2.0 (kontakt: paulsenjanerik@gmail.com)"
#define APP_USER_AGENT "PaulsensVaermelding/2.0"

LV_FONT_DECLARE(lv_font_montserrat_latin_12);
LV_FONT_DECLARE(lv_font_montserrat_latin_14);
LV_FONT_DECLARE(lv_font_montserrat_latin_16);
LV_FONT_DECLARE(lv_font_mono_11);
LV_FONT_DECLARE(lv_font_mono_14);
LV_FONT_DECLARE(lv_font_mono_bold_16);
#define FONT_12 (&lv_font_montserrat_latin_12)
#define FONT_14 (&lv_font_montserrat_latin_14)
#define FONT_16 (&lv_font_montserrat_latin_16)
#define FONT_MONO_11 (&lv_font_mono_11)       // Meslo LG Mono (terminalfont)
#define FONT_MONO_14 (&lv_font_mono_14)
#define FONT_MONO_B16 (&lv_font_mono_bold_16)
LV_FONT_DECLARE(lv_font_mono_bold_40);
LV_FONT_DECLARE(lv_font_wx_84);
LV_FONT_DECLARE(lv_font_wx_22);
#define FONT_MONO_B40 (&lv_font_mono_bold_40)  // bare tall, minus og °
#define FONT_WX_BIG (&lv_font_wx_84)           // værikoner (Weather Icons fra Meslo Nerd Font)
#define FONT_WX_SMALL (&lv_font_wx_22)

// Fargetema: mørk (neon på nesten svart) eller lys (mørk tekst på lyst), byttes i innstillinger.
// Farger på værikonene (indeks i Palette::wx)
enum WxColor : uint8_t { WC_SUN, WC_MOON, WC_CLOUD, WC_RAIN, WC_SLEET, WC_SNOW, WC_THUNDER, WC_COUNT };

struct Palette {
  bool dark;
  uint32_t bg, panel, accent, accent2, clock, text, soft, dim, line, button;
  uint32_t temp_plus, temp_minus;  // varm rød og isblå; 0° bruker tekstfargen
  uint32_t temp_mild, temp_cold;   // ytterpunkter i gradienten: mildt (rett over 0) og streng kulde
  uint32_t wx[WC_COUNT];
};

static const Palette PAL_DARK = {
  true,
  0x000000,  // bg: helt svart gir mest kontrast
  0x080a14,  // panel (varselboksen)
  0x00ffff,  // accent: neon cyan (sted, ramme)
  0xff36d9,  // accent2: magenta (strek, overskrift over boksen)
  0xffe600,  // klokke
  0xffffff,  // tekst
  0xd6e4ff,  // sekundær tekst
  0x8aa0c0,  // dempet (hint)
  0x2a3a5a,  // linjer
  0x007a91,  // knapper i innstillinger
  0xff5a4a,  // plussgrader: varm rød
  0x4dd2ff,  // minusgrader: isblå
  0xffc247,  // mildt: gul-oransje
  0xb388ff,  // streng kulde: lilla
  { 0xffd000, 0xf0f4ff, 0xe6ecf5, 0x33ccff, 0x99ddff, 0xffffff, 0xff36d9 },
};

static const Palette PAL_LIGHT = {
  false,
  0xffffff,  // bg
  0xf1f4f9,  // panel
  0x005f70,  // accent: mørk petrol
  0xb0006a,  // accent2: mørk magenta
  0x5a3000,  // klokke: mørk rav
  0x000000,  // tekst
  0x22324a,  // sekundær tekst
  0x46546a,  // dempet
  0xc0cad8,  // linjer
  0x006a80,  // knapper
  0xc62828,  // plussgrader: mørk rød
  0x0050a8,  // minusgrader: mørk blå
  0xc27400,  // mildt: mørk rav
  0x5b2db0,  // streng kulde: mørk lilla
  { 0xc27400, 0x334155, 0x334155, 0x0058b0, 0x1f6fb5, 0x2a4f8f, 0xb0006a },
};

// Fargetemaer fra kjente webpaletter, hver med mørk og lys variant. Rekkefølgen = TXT_SCHEME_OPTIONS.
// Felt: dark, bg, panel, accent, accent2, clock, text, soft, dim, line, button, plus, minus, mild, cold, wx{sol, måne, sky, regn, sludd, snø, torden}
static const Palette PAL_CATPPUCCIN_DARK = {  // Catppuccin Mocha
  true, 0x1e1e2e, 0x181825, 0x89dceb, 0xf5c2e7, 0xf9e2af, 0xcdd6f4, 0xbac2de, 0x7f849c, 0x45475a, 0x4a5bb0,
  0xf38ba8, 0x89b4fa, 0xfab387, 0xcba6f7,
  { 0xf9e2af, 0xcdd6f4, 0xa6adc8, 0x74c7ec, 0x94e2d5, 0xf2f4ff, 0xf5c2e7 },
};
static const Palette PAL_CATPPUCCIN_LIGHT = {  // Catppuccin Latte
  false, 0xeff1f5, 0xe6e9ef, 0x04a5e5, 0xea76cb, 0x8839ef, 0x4c4f69, 0x5c5f77, 0x6c6f85, 0xccd0da, 0x1e66f5,
  0xd20f39, 0x1e66f5, 0xdf8e1d, 0x7287fd,
  { 0xdf8e1d, 0x5c5f77, 0x6c6f85, 0x1e66f5, 0x179299, 0x7287fd, 0x8839ef },
};
static const Palette PAL_NORD_DARK = {  // Nord
  true, 0x2e3440, 0x3b4252, 0x88c0d0, 0xb48ead, 0xebcb8b, 0xeceff4, 0xd8dee9, 0x8d99ad, 0x4c566a, 0x5e81ac,
  0xbf616a, 0x81a1c1, 0xd08770, 0xb48ead,
  { 0xebcb8b, 0xe5e9f0, 0xd8dee9, 0x81a1c1, 0x8fbcbb, 0xeceff4, 0xb48ead },
};
static const Palette PAL_NORD_LIGHT = {
  false, 0xeceff4, 0xe5e9f0, 0x5e81ac, 0x9a6a94, 0x9a5b2e, 0x2e3440, 0x3b4252, 0x56627a, 0xd8dee9, 0x5e81ac,
  0xbf616a, 0x5e81ac, 0xc0703f, 0x7b5a99,
  { 0xc08a2b, 0x4c566a, 0x4c566a, 0x5e81ac, 0x4f8a8b, 0x81a1c1, 0x9a6a94 },
};
static const Palette PAL_TOKYO_DARK = {  // Tokyo Night
  true, 0x1a1b26, 0x16161e, 0x7dcfff, 0xbb9af7, 0xe0af68, 0xc0caf5, 0xa9b1d6, 0x565f89, 0x292e42, 0x3d59a1,
  0xf7768e, 0x7aa2f7, 0xff9e64, 0xbb9af7,
  { 0xe0af68, 0xc0caf5, 0xa9b1d6, 0x7aa2f7, 0x73daca, 0xe0e6ff, 0xbb9af7 },
};
static const Palette PAL_TOKYO_LIGHT = {  // Tokyo Night Day
  false, 0xe1e2e7, 0xd5d6db, 0x007197, 0x9854f1, 0x8c6c3e, 0x3760bf, 0x4c5a8f, 0x6172b0, 0xc4c8da, 0x2e7de9,
  0xf52a65, 0x2e7de9, 0xb15c00, 0x9854f1,
  { 0xb15c00, 0x4c5a8f, 0x6172b0, 0x2e7de9, 0x007197, 0x5a7fd6, 0x9854f1 },
};
static const Palette PAL_GRUVBOX_DARK = {  // Gruvbox
  true, 0x282828, 0x1d2021, 0x8ec07c, 0xd3869b, 0xfabd2f, 0xebdbb2, 0xd5c4a1, 0x928374, 0x3c3836, 0x6b7f5a,
  0xfb4934, 0x83a598, 0xfe8019, 0xd3869b,
  { 0xfabd2f, 0xebdbb2, 0xbdae93, 0x83a598, 0x8ec07c, 0xfbf1c7, 0xd3869b },
};
// Lys Gruvbox, tilpasset skjermen: den trekker lyse og dempede farger mot blågrått, så her brukes
// mørkere og mer mettede farger og varmere bakgrunn. Boksen er bare et hint mørkere enn bakgrunnen (sand ble brunskitten, blå for sterk).
static const Palette PAL_GRUVBOX_LIGHT = {
  false, 0xfff6e0, 0xf7ecd6, 0x0a5fa8, 0xc2185b, 0xd65d0e, 0x1d2021, 0x3c3836, 0x665c54, 0xc9b88f, 0x076678,
  0xcc241d, 0x0a5fa8, 0xd65d0e, 0x7b2fa8,
  { 0xf0a000, 0x665c54, 0x5b7f86, 0x1f6fb5, 0x3d8f5a, 0x458588, 0xc2185b },
};
static const Palette PAL_SOLAR_DARK = {  // Solarized
  true, 0x002b36, 0x073642, 0x2aa198, 0xd33682, 0xb58900, 0xeee8d5, 0x93a1a1, 0x657b83, 0x0f4a59, 0x268bd2,
  0xdc322f, 0x268bd2, 0xcb4b16, 0x6c71c4,
  { 0xb58900, 0xeee8d5, 0x93a1a1, 0x268bd2, 0x2aa198, 0xfdf6e3, 0xd33682 },
};
static const Palette PAL_SOLAR_LIGHT = {
  false, 0xfdf6e3, 0xeee8d5, 0x1f7f77, 0xd33682, 0x9a7300, 0x073642, 0x586e75, 0x657b83, 0xd6cfb9, 0x268bd2,
  0xdc322f, 0x268bd2, 0xcb4b16, 0x6c71c4,
  { 0xb58900, 0x586e75, 0x657b83, 0x268bd2, 0x2aa198, 0x6c71c4, 0xd33682 },
};

struct Scheme {
  const Palette *dark, *light;
};
static const Scheme SCHEMES[] = {
  { &PAL_GRUVBOX_DARK, &PAL_GRUVBOX_LIGHT },  // Gruvbox (standard, først i lista)
  { &PAL_CATPPUCCIN_DARK, &PAL_CATPPUCCIN_LIGHT },
  { &PAL_NORD_DARK, &PAL_NORD_LIGHT },
  { &PAL_TOKYO_DARK, &PAL_TOKYO_LIGHT },
  { &PAL_SOLAR_DARK, &PAL_SOLAR_LIGHT },
  { &PAL_DARK, &PAL_LIGHT },  // Cyberpunk
};
#define SCHEME_COUNT (int)(sizeof(SCHEMES) / sizeof(SCHEMES[0]))

static const Palette *pal = &PAL_GRUVBOX_DARK;

#define CP_BG (pal->bg)
#define CP_PANEL (pal->panel)
#define CP_CYAN (pal->accent)
#define CP_MAGENTA (pal->accent2)
#define CP_YELLOW (pal->clock)
#define CP_TEXT (pal->text)
#define CP_SOFT (pal->soft)
#define CP_DIM (pal->dim)
#define CP_LINE (pal->line)
#define CP_BUTTON (pal->button)
#define WXC_CLOUD (pal->wx[WC_CLOUD])

// Valg i innstillinger
enum ThemeMode : uint8_t { THEME_DARK = 0, THEME_LIGHT = 1, THEME_AUTO = 2 };
#define THEME_DEFAULT THEME_AUTO

SPIClass touchscreenSPI = SPIClass(VSPI);
XPT2046_Touchscreen touchscreen(XPT2046_CS, XPT2046_IRQ);
uint32_t draw_buf[DRAW_BUF_SIZE / 4];

// ---------- Innstillinger ----------
static Preferences prefs;
static uint8_t night_level = NIGHT_LEVEL_DEFAULT;
static uint8_t theme_mode = THEME_DEFAULT;
static uint8_t color_scheme = 0;  // indeks i SCHEMES (0 = Gruvbox, standard)
static uint8_t night_start_hour = NIGHT_START_DEFAULT;
static uint8_t night_end_hour = NIGHT_END_DEFAULT;
static uint32_t brightness = BRIGHTNESS_DEFAULT;
static char latitude[16] = LATITUDE_DEFAULT;
static char longitude[16] = LONGITUDE_DEFAULT;
static String location = String(LOCATION_DEFAULT);
static int touch_x0 = TOUCH_X0_DEFAULT, touch_x1 = TOUCH_X1_DEFAULT;
static int touch_y0 = TOUCH_Y0_DEFAULT, touch_y1 = TOUCH_Y1_DEFAULT;

// ---------- Tilstand ----------
static bool night_mode_active = false;
static bool temp_screen_wakeup_active = false;
static lv_timer_t *temp_screen_wakeup_timer = nullptr;
static bool calibration_requested = false;
static bool calibrating = false;
static uint32_t next_fetch_ms = 0;
static bool force_fetch = false;
static String met_last_modified;    // brukes bare av nettverksoppgaven
static int last_rendered_hour = -1;

// Stille omstart (daglig eller etter oppdatering): skjermen holdes mørk til klokka er kjent,
// og Wi-Fi-oppsettsiden åpnes ikke. Verdien overlever omstart (RTC-minne), men ikke strømbrudd.
#define QUIET_BOOT_MAGIC 0x51E7B007UL
RTC_NOINIT_ATTR static uint32_t quiet_boot_magic;
static bool quiet_hold = false;
static bool wdt_on = false;


// Easter egg: hold fingeren på skjermen i 3 sekunder for en tilfeldig xkcd
#define XKCD_HOLD_MS 3000
#define XKCD_HOLD_SLOP_PX 25           // så mye fingeren kan flytte seg uten at holdet starter på nytt
#define XKCD_TITLE_H 22                // tittellinje over bildet
#define XKCD_IMG_W SCREEN_WIDTH
#define XKCD_IMG_H (SCREEN_HEIGHT - XKCD_TITLE_H)
#define XKCD_MAX_JPG 120000            // største bilde vi laster ned (byte)
#define XKCD_SHOW_MS 180000UL          // går tilbake av seg selv etter 3 min
// Skjermen er liten: velg striper som ikke må krympes mer enn til halv størrelse (ca. halvparten av alle).
// Finnes ingen slik etter XKCD_TRIES forsøk, vises den som krympes minst av dem vi så på.
#define XKCD_MIN_SCALE 0.5f
#define XKCD_TRIES 6
static bool xkcd_requested = false;
static bool xkcd_showing = false;
static int xkcd_latest = 0;            // nyeste stripenummer, hentes første gang
static uint32_t xkcd_runs = 0;         // antall visninger siden oppstart (for minneloggen)

// Hvor dataene kom fra, og hvor lenge hentingen har feilet
enum DataSource : uint8_t { SRC_NONE, SRC_MET, SRC_OPEN_METEO };
static DataSource data_source = SRC_NONE;
static uint8_t fail_streak = 0;     // antall feilede hentinger på rad
static uint32_t last_ok_ms = 0;     // millis() ved siste vellykkede henting

// ---------- Værdata fra MET ----------
enum WxKind : uint8_t {
  WX_NONE = 0, WX_CLEAR, WX_FAIR, WX_PARTLY_CLOUDY, WX_CLOUDY, WX_FOG,
  WX_DRIZZLE, WX_SHOWERS, WX_RAIN, WX_HEAVY_RAIN,
  WX_SLEET, WX_HEAVY_SLEET, WX_LIGHT_SNOW, WX_SNOW, WX_HEAVY_SNOW,
  WX_THUNDER, WX_STRONG_THUNDER, WX_BLOWING_SNOW, WX_BLIZZARD,
  WX_COUNT
};

struct Symbol {
  uint8_t kind;   // WxKind
  bool night;
};

struct ForecastStep {
  time_t t;            // UTC
  float temp;          // °C
  float feels;         // °C «føles som» fra MET, NAN = ukjent
  float wind;          // m/s
  float wind_dir;      // grader, retningen vinden kommer FRA, NAN = ukjent
  Symbol sym1;         // neste time
  float precip1;       // mm neste time, NAN = ukjent
  Symbol sym6;         // neste 6 timer
  float tmin6, tmax6;  // °C neste 6 timer, NAN = ukjent
  float uv;            // UV-indeks ved klar himmel, NAN = ukjent
};

#define MAX_STEPS 200
static ForecastStep steps[MAX_STEPS];
static int step_count = 0;

// ---------- Stedssøk ----------
struct Place {
  char label[72];
  double lat, lon;
};
#define MAX_PLACES 10
static Place places[MAX_PLACES];
static int place_count = 0;
static char dd_opts[MAX_PLACES * 73 + 1];

// ---------- Nettverksoppgave ----------
// All henting av vær, stedssøk og oppdateringer skjer i en egen FreeRTOS-oppgave, så skjermen
// svarer på trykk mens den venter på nettet. Oppgaven skriver i egne buffere (steps_new,
// places_new); hovedløkka kopierer resultatet over når det kommer. LVGL brukes bare fra hovedløkka.
enum JobType : uint8_t { JOB_WEATHER, JOB_GEOCODE, JOB_OTA, JOB_ALERTS, JOB_NOWCAST };
enum JobResult : uint8_t { JR_FAILED, JR_NEW, JR_UNCHANGED };
struct NetJob {
  JobType type;
  uint32_t gen;         // stedsgenerasjon: svar for et gammelt sted kastes
  double lat, lon;
  bool allow_304;       // tillat «uendret» fra MET (bare når vi har MET-data for samme sted)
  char query[64];       // stedssøk
};
struct NetResult {
  JobType type;
  uint32_t gen;
  JobResult res;
  DataSource src;
  int count;
};
static QueueHandle_t job_q, result_q;
static SemaphoreHandle_t net_mutex;  // én nettforbindelse om gangen (TLS bruker mye minne); xkcd tar den også
static ForecastStep steps_new[MAX_STEPS];
static Place places_new[MAX_PLACES];
static bool fetch_in_flight = false, geocode_in_flight = false, ota_in_flight = false;
static uint32_t location_gen = 0;
static char pending_query[64] = "";   // nytt søk skrevet mens forrige pågikk
static int32_t ota_checked_day = -1;  // dagnummer for siste nattlige sjekk
static bool ota_boot_checked = false;
static uint32_t ota_last_check_ms = 0;
static bool ota_pending_verify = false;  // denne versjonen er ny og ikke godkjent ennå (se ota_boot_bookkeeping)
static int ota_bad_version = 0;          // versjon som ble rullet tilbake (hoppes over en stund)
static int32_t ota_bad_at = 0;           // når den ble rullet tilbake (UTC, 0 = ukjent)
static volatile bool ota_force_bundle = false;  // bare for testing: bruk sertifikatlista i stedet for de faste røttene

// Farevarsel fra MET (MetAlerts) for stedet: det alvorligste som gjelder nå eller innen et døgn
struct AlertInfo {
  uint8_t level;        // 0 = ingen, 1 = gult, 2 = oransje, 3 = rødt
  char name[40];        // «Snø», «Kraftige vindkast» ...
  time_t start, end;    // UTC
};
static AlertInfo alert = {}, alert_new = {};
static bool alerts_in_flight = false;
static uint32_t next_alerts_ms = 0;

// Nedbør neste ca. 2 timer fra radar (MET nowcast), 5-minutterssteg. Bare Norge og nærområder.
#define NOWCAST_MAX 30
struct Nowcast {
  int n;
  time_t t[NOWCAST_MAX];
  float rate[NOWCAST_MAX];  // mm/t
  float temp;               // °C nå
  time_t fetched;           // UTC, 0 = ingen data
};
static Nowcast nowcast = {}, nowcast_new = {};
static bool nowcast_in_flight = false;
static uint32_t next_nowcast_ms = 0;
static uint32_t nowcast_off_gen = UINT32_MAX;  // stedsgenerasjon uten radardekning (spør ikke igjen)

// Infolinja (se update_ticker)
static int cur_start = 0;  // tidssteget som gjelder nå (settes av render_weather)
enum TickerKind : uint8_t { TK_WIND, TK_SUN, TK_UV, TK_RAIN, TK_ICE, TK_COUNT };
static uint8_t ticker_kind = TK_WIND;
static uint32_t ticker_ms = 0;

// ---------- UI ----------
static lv_obj_t *main_scr;
static lv_obj_t *lbl_place;
static lv_obj_t *lbl_clock;
static lv_obj_t *img_today_icon;
static lv_obj_t *lbl_today_temp;
static lv_obj_t *lbl_today_feels_like;
static lv_obj_t *lbl_today_feels_val;   // tallet etter «Føles som», farget etter pluss/minus
static lv_obj_t *lbl_forecast;
static lv_obj_t *lbl_status = nullptr;  // liten linje under «føles som»: reservekilde / gamle data / ingen kontakt
static lv_obj_t *lbl_ticker = nullptr;  // infolinje på samme plass: vind, sol, UV, radarregn, glatt føre (når statuslinja er tom)
static lv_obj_t *alert_bar = nullptr;   // farevarsel-stripe over varselboksen
static lv_obj_t *lbl_alert = nullptr;
static lv_obj_t *lbl_col_a, *lbl_col_b;  // kolonneoverskrifter over varselboksen (DAG/NATT eller NEDBØR/TEMP)
static lv_obj_t *box_daily;
static lv_obj_t *box_hourly;
static lv_obj_t *lbl_daily_day[7];
static lv_obj_t *lbl_daily_night[7];
static lv_obj_t *lbl_daily_dayt[7];
static lv_obj_t *img_daily[7];
static lv_obj_t *lbl_hourly[7];
static lv_obj_t *lbl_hourly_precip[7];
static lv_obj_t *lbl_hourly_temp[7];
static lv_obj_t *img_hourly[7];

static lv_obj_t *settings_win = nullptr;
static lv_obj_t *location_win = nullptr;
static lv_obj_t *lbl_loc = nullptr;
static lv_obj_t *loc_ta;
static lv_obj_t *results_dd;
static lv_obj_t *btn_save_loc;
static lv_obj_t *kb = nullptr;
static lv_obj_t *night_level_dd;
static lv_obj_t *night_start_dd;
static lv_obj_t *night_end_dd;
static lv_obj_t *theme_dd;
static lv_obj_t *scheme_dd;
static lv_obj_t *btn_close_obj;

// Nattklokke: eget lag over alt annet
static lv_obj_t *night_clock = nullptr;
static lv_obj_t *lbl_nc_hh, *lbl_nc_mm, *lbl_nc_temp;

// ---------- Værikoner ----------
// Ikonene er tegn i fontene lv_font_wx_*. Nye ikoner må også legges inn der (se lag_font.py --cps=...).
struct WxGlyph {
  const char *day, *night;
  WxColor day_color, night_color;
};

// Indeksert med WxKind
static const WxGlyph WX_GLYPHS[WX_COUNT] = {
  /* WX_NONE           */ { "\uE33D", "\uE33D", WC_CLOUD, WC_CLOUD },
  /* WX_CLEAR          */ { "\uE30D", "\uE32B", WC_SUN, WC_MOON },
  /* WX_FAIR           */ { "\uE30C", "\uE379", WC_SUN, WC_MOON },
  /* WX_PARTLY_CLOUDY  */ { "\uE302", "\uE37E", WC_CLOUD, WC_CLOUD },
  /* WX_CLOUDY         */ { "\uE312", "\uE312", WC_CLOUD, WC_CLOUD },
  /* WX_FOG            */ { "\uE313", "\uE313", WC_CLOUD, WC_CLOUD },
  /* WX_DRIZZLE        */ { "\uE319", "\uE319", WC_RAIN, WC_RAIN },
  /* WX_SHOWERS        */ { "\uE309", "\uE334", WC_RAIN, WC_RAIN },
  /* WX_RAIN           */ { "\uE318", "\uE318", WC_RAIN, WC_RAIN },
  /* WX_HEAVY_RAIN     */ { "\uE317", "\uE317", WC_RAIN, WC_RAIN },
  /* WX_SLEET          */ { "\uE3AD", "\uE3AD", WC_SLEET, WC_SLEET },
  /* WX_HEAVY_SLEET    */ { "\uE314", "\uE314", WC_SLEET, WC_SLEET },
  /* WX_LIGHT_SNOW     */ { "\uE35E", "\uE35E", WC_SNOW, WC_SNOW },
  /* WX_SNOW           */ { "\uE31A", "\uE31A", WC_SNOW, WC_SNOW },
  /* WX_HEAVY_SNOW     */ { "\uE36F", "\uE36F", WC_SNOW, WC_SNOW },
  /* WX_THUNDER        */ { "\uE30F", "\uE32A", WC_THUNDER, WC_THUNDER },
  /* WX_STRONG_THUNDER */ { "\uE315", "\uE315", WC_THUNDER, WC_THUNDER },
  /* WX_BLOWING_SNOW   */ { "\uE37A", "\uE37A", WC_SNOW, WC_SNOW },
  /* WX_BLIZZARD       */ { "\uE37A", "\uE37A", WC_SNOW, WC_SNOW },
};

static void set_wx_icon(lv_obj_t *lbl, Symbol s, bool force_day = false) {
  const WxGlyph &g = WX_GLYPHS[s.kind < WX_COUNT ? s.kind : (uint8_t)WX_NONE];
  bool night = s.night && !force_day;
  lv_label_set_text_static(lbl, night ? g.night : g.day);
  lv_obj_set_style_text_color(lbl, lv_color_hex(pal->wx[night ? g.night_color : g.day_color]), 0);
}

// Oversetter yr sin symbol_code (f.eks. "lightrainshowers_day") til WxKind.
static Symbol parse_symbol(const char *code) {
  Symbol s = { WX_NONE, false };
  if (!code || !*code) return s;

  char base[48];
  strlcpy(base, code, sizeof(base));
  char *us = strchr(base, '_');
  if (us) {
    s.night = (strcmp(us + 1, "night") == 0);  // "day" og "polartwilight" regnes som dag
    *us = '\0';
  }

  bool heavy = strncmp(base, "heavy", 5) == 0;
  bool light = strncmp(base, "light", 5) == 0;

  if (strstr(base, "thunder"))           s.kind = heavy ? WX_STRONG_THUNDER : WX_THUNDER;
  else if (!strcmp(base, "clearsky"))    s.kind = WX_CLEAR;
  else if (!strcmp(base, "fair"))        s.kind = WX_FAIR;
  else if (!strcmp(base, "partlycloudy")) s.kind = WX_PARTLY_CLOUDY;
  else if (!strcmp(base, "cloudy"))      s.kind = WX_CLOUDY;
  else if (!strcmp(base, "fog"))         s.kind = WX_FOG;
  else if (strstr(base, "sleet"))        s.kind = heavy ? WX_HEAVY_SLEET : WX_SLEET;
  else if (strstr(base, "snow"))         s.kind = heavy ? WX_HEAVY_SNOW : (light ? WX_LIGHT_SNOW : WX_SNOW);
  else if (strstr(base, "rainshowers"))  s.kind = heavy ? WX_HEAVY_RAIN : WX_SHOWERS;
  else if (strstr(base, "rain"))         s.kind = heavy ? WX_HEAVY_RAIN : (light ? WX_DRIZZLE : WX_RAIN);
  return s;
}

// ---------- Hjelpefunksjoner ----------
static uint32_t lvgl_tick_cb() { return millis(); }
// Strømmen til JSON-lesing. WiFiClient(Secure)::setTimeout (sekunder) setter ikke Stream sitt eget
// tidsavbrudd, som ArduinoJson bruker og som står på 1 s. Stopper svaret opp i over 1 s, ville
// lesingen ellers blitt avbrutt («IncompleteInput»).
static Stream &json_stream(HTTPClient &http) {
  Stream &s = http.getStream();
  s.setTimeout(HTTP_TIMEOUT_MS);
  return s;
}

// Vakthunden mates fra løkker som venter lenge i hovedtråden
static void feed_wdt() {
  if (wdt_on) esp_task_wdt_reset();
}

static void set_backlight(uint32_t v) {
  static int32_t last = -1;
  if ((int32_t)v == last) return;
  last = v;
  analogWrite(LCD_BACKLIGHT_PIN, v);
}

// Dager siden 1970-01-01 for en kalenderdato (Howard Hinnant sin algoritme)
static int32_t days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int32_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

// "2026-11-19T12:00:00Z" -> UTC epoch
static time_t parse_iso_utc(const char *s) {
  if (!s || strlen(s) < 19) return 0;
  int y = atoi(s), mo = atoi(s + 5), d = atoi(s + 8);
  int h = atoi(s + 11), mi = atoi(s + 14), se = atoi(s + 17);
  return (time_t)days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se;
}

static bool time_is_valid() { return time(nullptr) > 1700000000; }

// Lokal dato som dagnummer (for å sammenligne dager)
static int32_t local_day_number(time_t t) {
  struct tm lt;
  localtime_r(&t, &lt);
  return days_from_civil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
}

static void format_temp(char *buf, size_t len, float c, bool with_unit = true) {
  int v = (int)lroundf(c);
  if (with_unit) snprintf(buf, len, "%d°C", v);
  else snprintf(buf, len, "%d°", v);
}

// Gradert temperaturfarge: lilla (streng kulde) - blå (minus), vanlig tekst ved 0°, gul-oransje (mildt) - rød (varmt)
static uint32_t temp_color(float c) {
  int v = (int)lroundf(c);
  if (v == 0) return pal->text;
  if (v < 0) return lv_color_to_u32(lv_color_mix(lv_color_hex(pal->temp_cold), lv_color_hex(pal->temp_minus), (uint8_t)(min(-v, 15) * 255 / 15)));
  return lv_color_to_u32(lv_color_mix(lv_color_hex(pal->temp_plus), lv_color_hex(pal->temp_mild), (uint8_t)(min(v, 25) * 255 / 25)));
}

// Skriver temperaturen i labelen og farger den
static void set_temp_label(lv_obj_t *lbl, float c, bool with_unit = true) {
  char buf[12];
  format_temp(buf, sizeof(buf), c, with_unit);
  lv_label_set_text(lbl, buf);
  lv_obj_set_style_text_color(lbl, lv_color_hex(temp_color(c)), 0);
}

// Reserve for «føles som» hvis MET ikke sender apparent_air_temperature: vindavkjøling
static float feels_like(float temp_c, float wind_ms) {
  float v_kmh = wind_ms * 3.6f;
  if (temp_c > 10.0f || v_kmh < 4.8f) return temp_c;
  float p = powf(v_kmh, 0.16f);
  return 13.12f + 0.6215f * temp_c - 11.37f * p + 0.3965f * temp_c * p;
}

static void save_prefs() {
  prefs.putUChar("nightMode", night_level);  // ny nøkkel i v11, så alle går over til nattklokke
  prefs.putUChar("nightStart", night_start_hour);
  prefs.putUChar("nightEnd", night_end_hour);
  prefs.putUInt("brightness", brightness);
  prefs.putUChar("theme", theme_mode);
  prefs.putUChar("colors", color_scheme);  // ny nøkkel i v10 (rekkefølgen endret; gamle «scheme» ignoreres)
}

static void load_prefs() {
  prefs.begin("weather", false);
  prefs.getString("latitude", LATITUDE_DEFAULT).toCharArray(latitude, sizeof(latitude));
  prefs.getString("longitude", LONGITUDE_DEFAULT).toCharArray(longitude, sizeof(longitude));
  location = prefs.getString("location", LOCATION_DEFAULT);
  night_level = prefs.getUChar("nightMode", NIGHT_LEVEL_DEFAULT) % NIGHT_LEVEL_COUNT;
  night_start_hour = prefs.getUChar("nightStart", NIGHT_START_DEFAULT) % 24;
  night_end_hour = prefs.getUChar("nightEnd", NIGHT_END_DEFAULT) % 24;
  brightness = constrain(prefs.getUInt("brightness", BRIGHTNESS_DEFAULT), BRIGHTNESS_MIN, 255);
  theme_mode = prefs.getUChar("theme", THEME_DEFAULT) % 3;
  color_scheme = prefs.getUChar("colors", 0) % SCHEME_COUNT;
  touch_x0 = prefs.getInt("calX0", TOUCH_X0_DEFAULT);
  touch_x1 = prefs.getInt("calX1", TOUCH_X1_DEFAULT);
  touch_y0 = prefs.getInt("calY0", TOUCH_Y0_DEFAULT);
  touch_y1 = prefs.getInt("calY1", TOUCH_Y1_DEFAULT);
}

// Forward-deklarasjoner
void create_ui();
void create_settings_window();
void create_location_dialog();
void fetch_weather();
void render_weather();
void check_for_night_mode();
void run_touch_calibration();
void run_xkcd();
String urlencode(const char *str);
static void update_status();
static bool request_ota();
static void render_alert();
static void update_ticker(bool advance);
static void update_night_clock();
static void show_night_clock(bool on);

static void quiet_restart(const char *why) {
  Serial.printf("Stille omstart: %s\n", why);
  quiet_boot_magic = QUIET_BOOT_MAGIC;
  Serial.flush();
  delay(100);
  esp_restart();
}

// ---------- Klokke og nattmodus ----------
static void update_clock(lv_timer_t *timer) {
  check_for_night_mode();
  update_theme();
  update_status();
  render_alert();
  if (millis() - ticker_ms >= TICKER_MS) update_ticker(true);
  // Innstillinger som er glemt åpne, lukkes (ellers venter omstart etter oppdatering og nattlig omstart for alltid)
  if (settings_win && lv_display_get_inactive_time(NULL) > SETTINGS_TIMEOUT_MS) close_settings();
  if (!time_is_valid()) return;
  update_night_clock();
  if (ota_bad_version && !ota_bad_at) {  // tilbakerullingen skjedde før klokka var kjent: tidsstempel nå
    ota_bad_at = (int32_t)time(nullptr);
    prefs.putInt("otaBadAt", ota_bad_at);
  }

  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
  lv_label_set_text(lbl_clock, buf);

  // Ny time: flytt timevarselet videre uten ny nedlasting
  if (lt.tm_hour != last_rendered_hour && step_count > 0) render_weather();

  // Nattlig sjekk etter ny programvare
  int32_t today = local_day_number(now);
  if (lt.tm_hour == OTA_CHECK_HOUR && ota_checked_day != today && request_ota()) ota_checked_day = today;

  // Stille omstart hver natt (ikke mens noen bruker skjermen, og ikke rett etter oppstart)
  // (heller ikke mens en ny versjon venter på godkjenning: omstart da ville rullet den tilbake)
  if (lt.tm_hour == DAILY_RESTART_HOUR && millis() > DAILY_RESTART_MIN_UPTIME_MS && !ota_in_flight && !ota_pending_verify &&
      !temp_screen_wakeup_active && !settings_win && !calibrating && !xkcd_showing) {
    quiet_restart("daglig omstart");
  }
}

bool night_mode_should_be_active() {
  if (night_level == NIGHT_NORMAL || !time_is_valid()) return false;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  int h = lt.tm_hour;
  if (night_start_hour == night_end_hour) return false;
  if (night_start_hour > night_end_hour) return h >= night_start_hour || h < night_end_hour;
  return h >= night_start_hour && h < night_end_hour;
}

// ---------- Lys/mørk etter sola ----------
// Soloppgang og solnedgang for i dag (UTC), beregnet lokalt (forenklet NOAA-metode, nøyaktig til et par minutter).
// Returnerer 1 = vanlig dag, 0 = sola står ikke opp (mørketid), 2 = sola går ikke ned (midnattssol).
static int sun_times(time_t now, double lat, double lon, time_t &rise, time_t &set) {
  const double D2R = M_PI / 180.0;
  double jd = now / 86400.0 + 2440587.5;
  double n = round(jd - 2451545.0009 + lon / 360.0);
  double jstar = 2451545.0009 - lon / 360.0 + n;
  double M = fmod(357.5291 + 0.98560028 * (jstar - 2451545.0), 360.0);
  double C = 1.9148 * sin(M * D2R) + 0.02 * sin(2 * M * D2R) + 0.0003 * sin(3 * M * D2R);
  double lam = fmod(M + C + 180.0 + 102.9372, 360.0);
  double jtransit = jstar + 0.0053 * sin(M * D2R) - 0.0069 * sin(2 * lam * D2R);
  double sin_d = sin(lam * D2R) * sin(23.4397 * D2R);
  double cos_d = cos(asin(sin_d));
  double cos_w = (sin(-0.833 * D2R) - sin(lat * D2R) * sin_d) / (cos(lat * D2R) * cos_d);
  if (cos_w > 1) return 0;
  if (cos_w < -1) return 2;
  double w = acos(cos_w) / D2R;
  rise = (time_t)((jtransit - w / 360.0 - 2440587.5) * 86400.0);
  set = (time_t)((jtransit + w / 360.0 - 2440587.5) * 86400.0);
  return 1;
}

static bool sun_is_up() {
  if (!time_is_valid()) return false;  // ukjent tid: mørk
  time_t now = time(nullptr), rise, set;
  int r = sun_times(now, atof(latitude), atof(longitude), rise, set);
  if (r != 1) return r == 2;
  return now >= rise && now < set;
}

static const Palette *wanted_palette() {
  const Scheme &s = SCHEMES[color_scheme];
  if (theme_mode == THEME_LIGHT) return s.light;
  if (theme_mode == THEME_DARK) return s.dark;
  return sun_is_up() ? s.light : s.dark;
}

static void apply_lvgl_theme() {
  lv_display_t *disp = lv_display_get_default();
  lv_display_set_theme(disp, lv_theme_default_init(disp, lv_color_hex(CP_BUTTON), lv_color_hex(CP_MAGENTA), pal->dark, FONT_14));
}

void rebuild_ui();

// Bytt tema hvis det trengs (kalles hvert sekund og når innstillinger lukkes)
static void update_theme() {
  const Palette *want = wanted_palette();
  if (want == pal || settings_win || calibrating || xkcd_showing) return;
  pal = want;
  apply_lvgl_theme();
  rebuild_ui();
}

static void show_night_clock(bool on);

void activate_night_mode() {
  set_backlight(night_level == NIGHT_DIM ? NIGHT_DIM_BRIGHTNESS : (night_level == NIGHT_CLOCK ? NIGHT_CLOCK_BRIGHTNESS : 0));
  show_night_clock(night_level == NIGHT_CLOCK);
  night_mode_active = true;
}

void deactivate_night_mode() {
  show_night_clock(false);
  set_backlight(brightness);
  night_mode_active = false;
}

void check_for_night_mode() {
  bool night_time = night_mode_should_be_active();
  if (quiet_hold) {
    // Etter stille omstart: hold skjermen mørk til klokka er kjent (maks 2 min), sett så riktig lys
    if (!time_is_valid() && millis() < 120000UL) return;
    quiet_hold = false;
    if (!night_time) deactivate_night_mode();
  }
  // Kalles hvert sekund, så et endret natt-valg (dimmet/av) tas i bruk med en gang
  if (night_time && !temp_screen_wakeup_active) {
    activate_night_mode();
  } else if (!night_time && night_mode_active) {
    deactivate_night_mode();
  }
}

void handle_temp_screen_wakeup_timeout(lv_timer_t *timer) {
  temp_screen_wakeup_active = false;
  temp_screen_wakeup_timer = nullptr;  // engangstimer, slettes automatisk av LVGL
  if (night_mode_should_be_active()) activate_night_mode();
}

// ---------- Berøring ----------
void touchscreen_read(lv_indev_t *indev, lv_indev_data_t *data) {
#ifdef DEV_TOOLS
  if (dev_touch_read(data)) return;
#endif
  if (calibrating || xkcd_showing || !(touchscreen.tirqTouched() && touchscreen.touched())) {
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }

  TS_Point p = touchscreen.getPoint();
  int x = constrain(map(p.x, touch_x0, touch_x1, 0, SCREEN_WIDTH - 1), 0, SCREEN_WIDTH - 1);
  int y = constrain(map(p.y, touch_y0, touch_y1, 0, SCREEN_HEIGHT - 1), 0, SCREEN_HEIGHT - 1);

  if (night_mode_active) {
    // Vekk skjermen i 15 sekunder
    show_night_clock(false);
    set_backlight(brightness);
    if (temp_screen_wakeup_timer) {
      lv_timer_reset(temp_screen_wakeup_timer);
    } else {
      temp_screen_wakeup_timer = lv_timer_create(handle_temp_screen_wakeup_timeout, NIGHT_WAKE_MS, NULL);
      lv_timer_set_repeat_count(temp_screen_wakeup_timer, 1);
    }
    if (!temp_screen_wakeup_active) {
      // Selve oppvekkings-trykket sendes ikke videre til UI
      temp_screen_wakeup_active = true;
      data->state = LV_INDEV_STATE_RELEASED;
      return;
    }
  }

  // Easter egg: holdes fingeren i ro i 3 sekunder på værskjermen, vises en xkcd.
  // Korte avbrudd (< 150 ms) i berøringen regnes som samme hold.
  static uint32_t hold_start_ms = 0, last_touch_ms = 0;
  static int hold_x = 0, hold_y = 0;
  static bool hold_fired = false;
  uint32_t now = millis();
  bool moved = abs(x - hold_x) > XKCD_HOLD_SLOP_PX || abs(y - hold_y) > XKCD_HOLD_SLOP_PX;
  if (now - last_touch_ms > 150) hold_fired = false;  // nytt trykk
  if (now - last_touch_ms > 150 || moved) {
    hold_start_ms = now;
    hold_x = x;
    hold_y = y;
  }
  last_touch_ms = now;
  if (hold_fired) {  // resten av holdet etter at xkcd er startet ignoreres
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }
  if (now - hold_start_ms >= XKCD_HOLD_MS && !settings_win && !location_win) {
    hold_fired = true;
    xkcd_requested = true;      // kjøres fra loop()
    lv_indev_reset(indev, NULL);  // så slippet ikke blir et vanlig trykk (som ville åpnet innstillinger)
    data->state = LV_INDEV_STATE_RELEASED;
    return;
  }

  data->state = LV_INDEV_STATE_PRESSED;
  data->point.x = x;
  data->point.y = y;
}

// ---------- Oppstart ----------
void flush_wifi_splashscreen(uint32_t ms = 200) {
  uint32_t start = millis();
  while (millis() - start < ms) {
    feed_wdt();
    lv_timer_handler();
    delay(5);
  }
}

void wifi_splash_screen() {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_clean(scr);
  lv_obj_set_style_bg_color(scr, lv_color_hex(CP_BG), 0);
  lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_NONE, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // Tittel, strek, tre korte steg og et tips nederst
  lv_obj_t *title = make_label(scr, FONT_16, CP_CYAN, TXT_WIFI_TITLE);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

  lv_obj_t *line = lv_obj_create(scr);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, 160, 2);
  lv_obj_set_style_bg_color(line, lv_color_hex(CP_MAGENTA), 0);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  lv_obj_align_to(line, title, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);

  lv_obj_t *steps_lbl = make_label(scr, FONT_14, CP_TEXT, TXT_WIFI_STEPS);
  lv_obj_set_style_text_line_space(steps_lbl, 6, 0);
  lv_obj_align(steps_lbl, LV_ALIGN_TOP_LEFT, 16, 76);

  lv_obj_t *hint = make_label(scr, FONT_12, CP_DIM, TXT_WIFI_HINT);
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);
}

void apModeCallback(WiFiManager *mgr) {
  wifi_splash_screen();
  flush_wifi_splashscreen();
}

void setup() {
  Serial.begin(115200);
  delay(100);

  pinMode(LCD_BACKLIGHT_PIN, OUTPUT);
  lv_init();
  lv_tick_set_cb(lvgl_tick_cb);

  touchscreenSPI.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
  touchscreen.begin(touchscreenSPI);
  touchscreen.setRotation(0);

  lv_display_t *disp = lv_tft_espi_create(SCREEN_WIDTH, SCREEN_HEIGHT, draw_buf, sizeof(draw_buf));
#ifdef DEV_TOOLS
  dev_install(disp);
#else
  (void)disp;
#endif
  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touchscreen_read);

  load_prefs();
  ota_boot_bookkeeping();
  pal =(theme_mode == THEME_LIGHT) ? SCHEMES[color_scheme].light : SCHEMES[color_scheme].dark;  // Auto avgjøres når klokka er kjent
  apply_lvgl_theme();

  // Stille omstart (daglig/oppdatering): mørk skjerm til klokka er kjent, ingen oppsettside
  bool quiet_boot = quiet_boot_magic == QUIET_BOOT_MAGIC && esp_reset_reason() == ESP_RST_SW;
  quiet_boot_magic = 0;
  quiet_hold = quiet_boot;
  night_mode_active = quiet_boot;  // så et trykk vekker skjermen i stedet for å gå videre til menyen
  set_backlight(quiet_boot ? 0 : brightness);
  Serial.printf("%s v%d, oppstart (%s), årsak %d\n", APP_NAME, FW_VERSION, quiet_boot ? "stille" : "vanlig",
                (int)esp_reset_reason());

  // Wi-Fi: portalen åpnes bare når det ikke går å koble til, og gir opp etter en stund
  WiFi.setHostname("paulsens-vaermelding");
  WiFiManager wm;
  wm.setAPCallback(apModeCallback);
  wm.setConfigPortalTimeout(WIFI_PORTAL_TIMEOUT_S);
  // Enkel norsk oppsettside (tekstene ligger i wm_strings_no.h): bare én knapp
  wm.setTitle(APP_NAME);
  const char *menu[] = { "wifi" };
  wm.setMenu(menu, 1);
  wm.setScanDispPerc(false);
  wm.setShowInfoUpdate(false);
  wm.setShowInfoErase(false);
  if (quiet_boot) wm.setEnableConfigPortal(false);  // nettet kommer tilbake av seg selv; prøv igjen senere
  // Er nettet lagret, prøv flere ganger før oppsettsiden åpnes (ruteren kan bruke litt tid etter strømbrudd)
  if (wm.getWiFiIsSaved()) {
    wm.setConnectTimeout(15);
    wm.setConnectRetries(4);
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(CP_BG), 0);
    lv_obj_t *msg = make_label(scr, FONT_MONO_14, CP_CYAN, TXT_CONNECTING);
    lv_obj_center(msg);
    flush_wifi_splashscreen();
  }
  bool connected = wm.autoConnect(CAPTIVE_SSID);
  if (!connected && !wm.getWiFiIsSaved()) {
    // Ingen nett lagret ennå: start på nytt så portalen vises igjen
    Serial.println("Ingen Wi-Fi konfigurert, starter på nytt");
    esp_restart();
  }
  WiFi.setAutoReconnect(true);

  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");

  // Nettverksoppgaven kjører på kjerne 1 sammen med hovedløkka (samme prioritet, de deler tiden).
  // På kjerne 0 ble lesingen sultet ut av Wi-Fi-oppgavene, og MET-svaret stoppet opp midt i.
  job_q = xQueueCreate(6, sizeof(NetJob));
  result_q = xQueueCreate(6, sizeof(NetResult));
  net_mutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(net_task, "net", 16384, NULL, 1, NULL, 1);

  lv_obj_clean(lv_scr_act());
  create_ui();
  lv_timer_create(update_clock, 1000, NULL);
  force_fetch = true;

  // Vakthund for hovedløkka (og nettverksoppgaven, som melder seg på selv)
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(NULL);
  wdt_on = true;
}

void loop() {
  feed_wdt();
#ifdef DEV_TOOLS
  dev_poll();
#endif
  lv_timer_handler();
  process_net_results();

  if (calibration_requested) {
    calibration_requested = false;
    run_touch_calibration();
  }

  if (xkcd_requested) {
    xkcd_requested = false;
    run_xkcd();
  }

  if (!fetch_in_flight && (force_fetch || (int32_t)(millis() - next_fetch_ms) >= 0)) {
    force_fetch = false;
    fetch_weather();
  }
  // Boot-sjekk: etter første værmelding (så den kommer først), men uansett etter 10 min, så enhetene
  // kan oppdateres selv om værtjenestene skulle slutte å virke
  if (!ota_boot_checked && millis() > OTA_BOOT_CHECK_MS && (step_count > 0 || millis() > OTA_BOOT_CHECK_MAX_MS)) {
    ota_boot_checked = request_ota();
    ota_last_check_ms = millis();
  } else if (ota_boot_checked && !settings_win && millis() - ota_last_check_ms > OTA_INTERVAL_MS && request_ota()) {
    ota_last_check_ms = millis();  // i tillegg til nattsjekken: enheter som aldri slås av får nye versjoner innen noen timer
  }
  if (step_count > 0) request_extras();  // etter første værmelding, så den kommer først

  delay(5);
}

// ---------- Hovedskjerm ----------
static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_label_set_text(l, text);
  return l;
}

static lv_obj_t *make_forecast_box(lv_obj_t *scr, lv_event_cb_t cb) {
  lv_obj_t *box = lv_obj_create(scr);
  lv_obj_set_size(box, 220, 177);
  lv_obj_align(box, LV_ALIGN_TOP_LEFT, 10, 141);
  lv_obj_set_style_bg_color(box, lv_color_hex(CP_PANEL), 0);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(box, 0, 0);
  lv_obj_set_style_border_width(box, 1, 0);
  lv_obj_set_style_border_color(box, lv_color_hex(CP_CYAN), 0);
  lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
  lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_pad_all(box, 10, 0);
  lv_obj_set_style_pad_gap(box, 0, 0);
  lv_obj_add_event_cb(box, cb, LV_EVENT_CLICKED, NULL);
  return box;
}

// Trykk hvor som helst utenfor varselboksen åpner innstillinger
static void page_tap_cb(lv_event_t *e) { create_settings_window(); }

// DAG/NATT over døgnvarselet, NEDBØR/TEMP over timevarselet
static void set_column_headers(bool hourly) {
  lv_label_set_text_static(lbl_col_a, hourly ? TXT_COL_PRECIP : TXT_COL_DAY);
  lv_label_set_text_static(lbl_col_b, hourly ? TXT_COL_TEMP : TXT_COL_NIGHT);
  // Tallene er farget etter pluss/minus, så overskriftene er nøytrale (unntatt nedbør)
  lv_obj_set_style_text_color(lbl_col_a, lv_color_hex(hourly ? CP_CYAN : CP_SOFT), 0);
  lv_obj_set_style_text_color(lbl_col_b, lv_color_hex(CP_SOFT), 0);
  lv_obj_align(lbl_col_a, LV_ALIGN_TOP_RIGHT, hourly ? -80 : -78, 125);
  lv_obj_align(lbl_col_b, LV_ALIGN_TOP_RIGHT, -20, 125);
}

static void daily_cb(lv_event_t *e) {
  lv_obj_add_flag(box_daily, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(lbl_forecast, TXT_HOURLY);
  set_column_headers(true);
  lv_obj_clear_flag(box_hourly, LV_OBJ_FLAG_HIDDEN);
}

static void hourly_cb(lv_event_t *e) {
  lv_obj_add_flag(box_hourly, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(lbl_forecast, TXT_SEVEN_DAY);
  set_column_headers(false);
  lv_obj_clear_flag(box_daily, LV_OBJ_FLAG_HIDDEN);
}

// Toppstripe: tannhjul (viser at et trykk her gir innstillinger) og tittel til venstre,
// klokke til høyre, neonstrek under. Returnerer tittel-labelen.
static lv_obj_t *make_header(lv_obj_t *page, const char *title, lv_obj_t **clock_out) {
  lv_obj_t *gear = make_label(page, FONT_MONO_B16, CP_SOFT, LV_SYMBOL_SETTINGS);
  lv_obj_align(gear, LV_ALIGN_TOP_LEFT, 8, 4);

  lv_obj_t *t = make_label(page, FONT_MONO_B16, CP_CYAN, title);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_size(t, 150, 20);  // fast høyde, ellers brytes lang tekst i stedet for å kuttes med «...»
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 28, 3);

  *clock_out = make_label(page, FONT_MONO_B16, CP_YELLOW, "");
  lv_obj_align(*clock_out, LV_ALIGN_TOP_RIGHT, -8, 4);

  lv_obj_t *bar = lv_obj_create(page);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, SCREEN_WIDTH - 16, 1);
  lv_obj_set_style_bg_color(bar, lv_color_hex(CP_MAGENTA), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_align(bar, LV_ALIGN_TOP_LEFT, 8, 26);
  return t;
}


static void set_place_label() {
  char buf[96];
  String city = location;
  int comma = city.indexOf(',');
  if (comma > 0) city = city.substring(0, comma);  // «Kristiansand, Agder» -> «Kristiansand»
  snprintf(buf, sizeof(buf), "> %s", city.c_str());
  lv_label_set_text(lbl_place, buf);
}

void rebuild_ui() {
  hide_keyboard();
  lv_obj_clean(main_scr);  // sletter også tastaturet
  kb = nullptr;
  create_ui();
  if (step_count > 0) render_weather();
  last_rendered_hour = -1;
  update_clock(nullptr);
}

void create_ui() {
  main_scr = lv_scr_act();
  lv_obj_set_style_bg_color(main_scr, lv_color_hex(CP_BG), 0);
  lv_obj_set_style_bg_grad_dir(main_scr, LV_GRAD_DIR_NONE, 0);
  lv_obj_set_style_bg_opa(main_scr, LV_OPA_COVER, 0);

  // Hele skjermen er én side; et trykk utenfor varselboksen åpner innstillinger
  lv_obj_t *scr = lv_obj_create(main_scr);
  lv_obj_remove_style_all(scr);
  lv_obj_set_size(scr, SCREEN_WIDTH, SCREEN_HEIGHT);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(scr, page_tap_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_set_style_bg_color(scr, lv_color_hex(CP_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  // Toppstripe: tannhjul, "> sted" og klokke
  lbl_place = make_header(scr, "", &lbl_clock);
  set_place_label();

  // Stort værikon til venstre, temperatur og «føles som» til høyre
  img_today_icon = make_label(scr, FONT_WX_BIG, WXC_CLOUD, WX_GLYPHS[WX_NONE].day);
  lv_obj_set_width(img_today_icon, 116);
  lv_obj_set_style_text_align(img_today_icon, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(img_today_icon,   LV_ALIGN_TOP_LEFT, -7, 26);

  lbl_today_temp = make_label(scr, FONT_MONO_B40, CP_TEXT, TXT_TEMP_PLACEHOLDER);
  lv_obj_align(lbl_today_temp, LV_ALIGN_TOP_RIGHT, -16, 42);

  // «Føles som» + tallet i egen label (så tallet kan farges), lagt i en rad som holder seg høyrejustert
  lv_obj_t *feels_row = lv_obj_create(scr);
  lv_obj_remove_style_all(feels_row);
  lv_obj_set_size(feels_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(feels_row, LV_FLEX_FLOW_ROW);
  lv_obj_clear_flag(feels_row, LV_OBJ_FLAG_CLICKABLE);  // trykk går videre til siden
  lv_obj_align(feels_row, LV_ALIGN_TOP_RIGHT, -16, 84);
  lbl_today_feels_like = make_label(feels_row, FONT_MONO_14, CP_SOFT, TXT_FEELS_LIKE);
  lbl_today_feels_val = make_label(feels_row, FONT_MONO_14, CP_SOFT, "");

  lbl_status = make_label(scr, FONT_MONO_11, CP_DIM, "");
  lv_obj_align(lbl_status, LV_ALIGN_TOP_RIGHT, -16, 102);
  lbl_ticker = make_label(scr, FONT_MONO_14, CP_SOFT, "");
  lv_obj_align(lbl_ticker, LV_ALIGN_TOP_RIGHT, -16, 101);

  // Overskrift over varselboksen
  lbl_forecast = make_label(scr, FONT_MONO_14, CP_MAGENTA, TXT_SEVEN_DAY);
  lv_obj_align(lbl_forecast, LV_ALIGN_TOP_LEFT, 10, 125);
  // Kolonneoverskrifter rett over tallene i boksen (boksens innhold slutter 20 px fra høyre kant)
  lbl_col_a = make_label(scr, FONT_MONO_14, CP_TEXT, "");
  lbl_col_b = make_label(scr, FONT_MONO_14, CP_TEXT, "");
  set_column_headers(false);

  box_daily = make_forecast_box(scr, daily_cb);
  for (int i = 0; i < 7; i++) {
    int y = i * 23;
    lbl_daily_day[i] = make_label(box_daily, FONT_MONO_B16, CP_TEXT, "");
    lv_obj_align(lbl_daily_day[i], LV_ALIGN_TOP_LEFT, 0, y);
    img_daily[i] = make_label(box_daily, FONT_WX_SMALL, WXC_CLOUD, "");
    lv_obj_set_width(img_daily[i], 34);
    lv_obj_set_style_text_align(img_daily[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(img_daily[i], LV_ALIGN_TOP_LEFT, 54, y - 3);
    lbl_daily_dayt[i] = make_label(box_daily, FONT_MONO_B16, CP_TEXT, "");
    lv_obj_align(lbl_daily_dayt[i], LV_ALIGN_TOP_RIGHT, -58, y);
    lbl_daily_night[i] = make_label(box_daily, FONT_MONO_B16, CP_TEXT, "");
    lv_obj_align(lbl_daily_night[i], LV_ALIGN_TOP_RIGHT, 0, y);
  }

  box_hourly = make_forecast_box(scr, hourly_cb);
  for (int i = 0; i < 7; i++) {
    int y = i * 23;
    lbl_hourly[i] = make_label(box_hourly, FONT_MONO_B16, CP_TEXT, "");
    lv_obj_align(lbl_hourly[i], LV_ALIGN_TOP_LEFT, 0, y);
    img_hourly[i] = make_label(box_hourly, FONT_WX_SMALL, WXC_CLOUD, "");
    lv_obj_set_width(img_hourly[i], 34);
    lv_obj_set_style_text_align(img_hourly[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(img_hourly[i], LV_ALIGN_TOP_LEFT, 30, y - 3);
    lbl_hourly_precip[i] = make_label(box_hourly, FONT_MONO_14, CP_CYAN, "");
    lv_obj_align(lbl_hourly_precip[i], LV_ALIGN_TOP_RIGHT, -60, y + 2);
    lbl_hourly_temp[i] = make_label(box_hourly, FONT_MONO_B16, CP_TEXT, "");
    lv_obj_align(lbl_hourly_temp[i], LV_ALIGN_TOP_RIGHT, 0, y);
  }
  lv_obj_add_flag(box_hourly, LV_OBJ_FLAG_HIDDEN);

  // Farevarsel: farget stripe over overskriften til varselboksen (skjult når det ikke er noe varsel)
  alert_bar = lv_obj_create(scr);
  lv_obj_remove_style_all(alert_bar);
  lv_obj_set_size(alert_bar, 220, 18);
  lv_obj_align(alert_bar, LV_ALIGN_TOP_LEFT, 10, 121);
  lv_obj_set_style_bg_opa(alert_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(alert_bar, 5, 0);
  lv_obj_clear_flag(alert_bar, LV_OBJ_FLAG_CLICKABLE);
  lbl_alert = make_label(alert_bar, FONT_MONO_14, 0x000000, "");
  lv_label_set_long_mode(lbl_alert, LV_LABEL_LONG_DOT);
  lv_obj_set_width(lbl_alert, 210);
  lv_obj_align(lbl_alert, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_add_flag(alert_bar, LV_OBJ_FLAG_HIDDEN);
}

// ---------- Henting fra yr / MET Norway (kjøres i nettverksoppgaven) ----------
// Leser MET-svaret inn i out[]. Returnerer antall tidssteg (0 = feil).
// Tidsstegene leses ett og ett rett fra strømmen (i stedet for hele svaret som ett dokument),
// så minnebruken holder seg på noen hundre byte. Et stort dokument tok ca. 60 KB, og da gikk
// Wi-Fi tom for mottaksbuffere midt i nedlastingen.
static int parse_met_response(Stream &stream, ForecastStep *out) {
  if (!stream.find("\"timeseries\"") || !stream.find("[")) {
    Serial.println("MET-svaret mangler timeseries");
    return 0;
  }

  JsonDocument filter;  // filter for ett element i timeseries
  JsonObject f = filter.to<JsonObject>();
  f["time"] = true;
  JsonObject fd = f["data"].to<JsonObject>();
  JsonObject inst = fd["instant"]["details"].to<JsonObject>();
  inst["air_temperature"] = true;
  inst["apparent_air_temperature"] = true;
  inst["wind_speed"] = true;
  inst["wind_from_direction"] = true;
  inst["ultraviolet_index_clear_sky"] = true;
  fd["next_1_hours"]["summary"]["symbol_code"] = true;
  fd["next_1_hours"]["details"]["precipitation_amount"] = true;
  fd["next_6_hours"]["summary"]["symbol_code"] = true;
  fd["next_6_hours"]["details"]["air_temperature_min"] = true;
  fd["next_6_hours"]["details"]["air_temperature_max"] = true;

  JsonDocument doc;
  int n = 0;
  for (;;) {
    DeserializationError err = deserializeJson(doc, stream, DeserializationOption::Filter(filter));
    if (err) {
      Serial.printf("JSON-feil fra MET etter %d tidssteg: %s\n", n, err.c_str());
      return 0;  // ufullstendig svar: behold forrige varsel
    }
    esp_task_wdt_reset();
    JsonObject item = doc.as<JsonObject>();
    JsonObject data = item["data"];
    JsonObject det = data["instant"]["details"];
    if (n < MAX_STEPS && !det["air_temperature"].isNull()) {
      ForecastStep &s = out[n];
      s.t = parse_iso_utc(item["time"]);
      s.temp = det["air_temperature"].as<float>();
      s.feels = det["apparent_air_temperature"] | NAN;
      s.wind = det["wind_speed"] | 0.0f;
      s.wind_dir = det["wind_from_direction"] | NAN;
      s.uv = det["ultraviolet_index_clear_sky"] | NAN;
      s.sym1 = parse_symbol(data["next_1_hours"]["summary"]["symbol_code"]);
      s.precip1 = data["next_1_hours"]["details"]["precipitation_amount"] | NAN;
      s.sym6 = parse_symbol(data["next_6_hours"]["summary"]["symbol_code"]);
      s.tmin6 = data["next_6_hours"]["details"]["air_temperature_min"] | NAN;
      s.tmax6 = data["next_6_hours"]["details"]["air_temperature_max"] | NAN;
      n++;
    }
    // Komma: flere tidssteg. «]»: slutten av lista. Alt annet (eller tidsavbrudd) er et ødelagt svar.
    char c;
    do {
      if (stream.readBytes(&c, 1) != 1) c = 0;
    } while (c == ' ' || c == '\n' || c == '\r' || c == '\t');
    if (c == ']') break;
    if (c != ',') {
      Serial.printf("MET-svaret ble avbrutt etter %d tidssteg\n", n);
      return 0;
    }
  }
  Serial.printf("Leste %d tidssteg fra MET\n", n);
  return n;
}

// WMO-værkode (Open-Meteo) -> WxKind
static Symbol wmo_symbol(int code, bool is_day) {
  Symbol s = { WX_NONE, !is_day };
  switch (code) {
    case 0: s.kind = WX_CLEAR; break;
    case 1: s.kind = WX_FAIR; break;
    case 2: s.kind = WX_PARTLY_CLOUDY; break;
    case 3: s.kind = WX_CLOUDY; break;
    case 45: case 48: s.kind = WX_FOG; break;
    case 51: case 53: case 55: case 61: s.kind = WX_DRIZZLE; break;
    case 63: s.kind = WX_RAIN; break;
    case 65: case 82: s.kind = WX_HEAVY_RAIN; break;
    case 80: case 81: s.kind = WX_SHOWERS; break;
    case 56: case 57: case 66: s.kind = WX_SLEET; break;
    case 67: s.kind = WX_HEAVY_SLEET; break;
    case 71: case 77: case 85: s.kind = WX_LIGHT_SNOW; break;
    case 73: s.kind = WX_SNOW; break;
    case 75: case 86: s.kind = WX_HEAVY_SNOW; break;
    case 95: s.kind = WX_THUNDER; break;
    case 96: case 99: s.kind = WX_STRONG_THUNDER; break;
  }
  return s;
}

// Reserve når yr/MET ikke svarer: Open-Meteo (gratis, ingen nøkkel, CC BY 4.0). Timeverdier for 8 døgn.
// Returnerer antall tidssteg i out[] (0 = feil).
static int fetch_open_meteo(double lat, double lon, ForecastStep *out) {
  char url[320];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&hourly=temperature_2m,apparent_temperature,precipitation,weather_code,wind_speed_10m,"
           "wind_direction_10m,is_day&wind_speed_unit=ms&timeformat=unixtime&forecast_days=8",
           lat, lon);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(APP_USER_AGENT);
  if (!http.begin(client, url)) return 0;

  int n = 0;
  int code = http.GET();
  if (code == HTTP_CODE_OK) {
    JsonDocument filter;
    filter["hourly"] = true;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter));
    if (err) {
      Serial.printf("JSON-feil fra Open-Meteo: %s\n", err.c_str());
    } else {
      JsonObject h = doc["hourly"];
      JsonArray t = h["time"], temp = h["temperature_2m"], app = h["apparent_temperature"];
      JsonArray pr = h["precipitation"], wc = h["weather_code"], ws = h["wind_speed_10m"];
      JsonArray wd = h["wind_direction_10m"], day = h["is_day"];
      int total = t.size();
      for (int i = 0; i < total && n < MAX_STEPS; i++) {
        if (temp[i].isNull() || t[i].isNull()) continue;
        ForecastStep &st = out[n];
        st.t = (time_t)t[i].as<long>();
        st.temp = temp[i].as<float>();
        st.feels = app[i] | NAN;
        st.wind = ws[i] | 0.0f;
        st.wind_dir = wd[i] | NAN;
        st.sym1 = wmo_symbol(wc[i] | -1, (day[i] | 1) != 0);
        // Open-Meteo oppgir nedbør for timen FØR tidspunktet; neste time står derfor på neste indeks
        st.precip1 = (i + 1 < total) ? (pr[i + 1] | NAN) : NAN;
        st.sym6 = st.sym1;  // døgnvarselet velger timen nærmest kl. 12
        st.tmin6 = st.tmax6 = NAN;
        st.uv = NAN;
        n++;
      }
      Serial.printf("Leste %d tidssteg fra Open-Meteo (reserve)\n", n);
    }
  } else {
    Serial.printf("Open-Meteo-feil: HTTP %d\n", code);
  }
  http.end();
  return n;
}

// Henter fra yr / MET Norway inn i out[].
static JobResult fetch_met(double lat, double lon, bool allow_304, ForecastStep *out, int &count) {
  // MET godtar maks 4 desimaler på koordinatene
  char url[160];
  snprintf(url, sizeof(url),
           "https://api.met.no/weatherapi/locationforecast/2.0/complete?lat=%.4f&lon=%.4f", lat, lon);

  WiFiClientSecure client;
  client.setInsecure();  // ingen sertifikatsjekk (spar minne/flash); dataene er ikke hemmelige
  HTTPClient http;
  http.useHTTP10(true);  // unngå chunked-koding så JSON kan leses rett fra strømmen
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(MET_USER_AGENT);
  if (!http.begin(client, url)) return JR_FAILED;
  const char *header_keys[] = { "Last-Modified" };
  http.collectHeaders(header_keys, 1);
  if (allow_304 && met_last_modified.length() > 0) http.addHeader("If-Modified-Since", met_last_modified);

  JobResult res = JR_FAILED;
  int code = http.GET();
  if (code == HTTP_CODE_OK || code == 203) {
    count = parse_met_response(json_stream(http), out);
    if (count > 0) {
      met_last_modified = http.header("Last-Modified");
      res = JR_NEW;
    }
  } else if (code == HTTP_CODE_NOT_MODIFIED) {
    Serial.println("MET: ingen nye data (304)");
    res = JR_UNCHANGED;
  } else {
    Serial.printf("MET-feil: HTTP %d (%s)\n", code, url);
  }
  http.end();
  return res;
}

static void job_weather(const NetJob &job, NetResult &r) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi er nede, prøver å koble til igjen i bakgrunnen");
    WiFi.reconnect();
    return;
  }
  int n = 0;
  JobResult res = fetch_met(job.lat, job.lon, job.allow_304, steps_new, n);
  if (res != JR_FAILED) {
    r.res = res;
    r.src = SRC_MET;
    r.count = n;
    return;
  }
  esp_task_wdt_reset();
  n = fetch_open_meteo(job.lat, job.lon, steps_new);
  if (n > 0) {
    met_last_modified = "";  // neste MET-svar må være fullt, ikke «304 uendret»
    r.res = JR_NEW;
    r.src = SRC_OPEN_METEO;
    r.count = n;
  }
}

// ---------- Stedssøk (kjøres i nettverksoppgaven) ----------
static int geocode_query(const char *q, Place *out) {
  int count = 0;
  String url = String("https://geocoding-api.open-meteo.com/v1/search?count=") + MAX_PLACES +
               "&language=nb&format=json&name=" + urlencode(q);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(APP_USER_AGENT);
  if (http.begin(client, url) && http.GET() == HTTP_CODE_OK) {
    JsonDocument filter;
    JsonObject f = filter["results"][0].to<JsonObject>();
    f["name"] = true;
    f["admin1"] = true;
    f["country_code"] = true;
    f["latitude"] = true;
    f["longitude"] = true;

    JsonDocument doc;
    if (!deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter))) {
      for (JsonObject item : doc["results"].as<JsonArray>()) {
        if (count >= MAX_PLACES) break;
        Place &p = out[count];
        const char *name = item["name"] | "";
        const char *admin = item["admin1"] | "";
        const char *cc = item["country_code"] | "";
        if (*admin && strcmp(cc, "NO") != 0) snprintf(p.label, sizeof(p.label), "%s, %s, %s", name, admin, cc);
        else if (*admin) snprintf(p.label, sizeof(p.label), "%s, %s", name, admin);
        else snprintf(p.label, sizeof(p.label), "%s", name);
        // Linjeskift i navnet ville ødelagt nedtrekkslista
        for (char *c = p.label; *c; c++) if (*c == '\n') *c = ' ';
        p.lat = item["latitude"] | 0.0;
        p.lon = item["longitude"] | 0.0;
        count++;
      }
      Serial.printf("Stedssøk: %d treff\n", count);
    } else {
      Serial.println("Kunne ikke tolke stedssøket");
    }
  } else {
    Serial.println("Stedssøk feilet: " + url);
  }
  http.end();
  return count;
}

// ---------- Farevarsler og radarvarsel fra MET (kjøres i nettverksoppgaven) ----------
// Felles oppsett for små MET-svar som leses i ett stykke (med filter, så bare noen få felt lagres)
static int met_get(HTTPClient &http, WiFiClientSecure &client, const char *url) {
  client.setInsecure();
  http.useHTTP10(true);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(MET_USER_AGENT);
  if (!http.begin(client, url)) return -1;
  return http.GET();
}

// Farevarsler (MetAlerts) for punktet. Velger det alvorligste landvarselet som gjelder nå eller
// starter innen et døgn; ved likt nivå det som starter først. level = 0 betyr ingen varsler.
static bool fetch_alerts(double lat, double lon, AlertInfo &out) {
  char url[128];
  snprintf(url, sizeof(url), "https://api.met.no/weatherapi/metalerts/2.0/current.json?lat=%.4f&lon=%.4f", lat, lon);
  WiFiClientSecure client;
  HTTPClient http;
  int code = met_get(http, client, url);
  bool ok = false;
  out = {};
  if (code == HTTP_CODE_OK) {
    JsonDocument filter;
    JsonObject f = filter["features"][0].to<JsonObject>();
    f["properties"]["eventAwarenessName"] = true;
    f["properties"]["riskMatrixColor"] = true;
    f["properties"]["geographicDomain"] = true;
    f["when"]["interval"] = true;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter));
    if (err) {
      Serial.printf("JSON-feil fra MetAlerts: %s\n", err.c_str());
    } else {
      ok = true;
      time_t now = time(nullptr);
      for (JsonObject ft : doc["features"].as<JsonArray>()) {
        JsonObject pr = ft["properties"];
        if (strcmp(pr["geographicDomain"] | "land", "land") != 0) continue;  // kuling til sjøs o.l.
        const char *color = pr["riskMatrixColor"] | "";
        uint8_t level = !strcmp(color, "Red") ? 3 : !strcmp(color, "Orange") ? 2 : !strcmp(color, "Yellow") ? 1 : 0;
        time_t start = parse_iso_utc(ft["when"]["interval"][0] | "");
        time_t end = parse_iso_utc(ft["when"]["interval"][1] | "");
        if (!level || !end || end <= now || start > now + 24 * 3600) continue;
        if (level > out.level || (level == out.level && start < out.start)) {
          out.level = level;
          out.start = start;
          out.end = end;
          strlcpy(out.name, pr["eventAwarenessName"] | "", sizeof(out.name));
        }
      }
      Serial.printf("Farevarsler: nivå %d %s\n", out.level, out.name);
    }
  } else {
    Serial.printf("MetAlerts-feil: HTTP %d\n", code);
  }
  http.end();
  return ok;
}

// Nedbør fra radar. JR_UNCHANGED betyr at stedet ikke har radardekning (spør ikke igjen for dette stedet).
static JobResult fetch_nowcast(double lat, double lon, Nowcast &out) {
  char url[128];
  snprintf(url, sizeof(url), "https://api.met.no/weatherapi/nowcast/2.0/complete?lat=%.4f&lon=%.4f", lat, lon);
  WiFiClientSecure client;
  HTTPClient http;
  int code = met_get(http, client, url);
  JobResult res = JR_FAILED;
  if (code == HTTP_CODE_OK || code == 203) {
    JsonDocument filter;
    filter["properties"]["meta"]["radar_coverage"] = true;
    JsonObject ts = filter["properties"]["timeseries"][0].to<JsonObject>();
    ts["time"] = true;
    ts["data"]["instant"]["details"]["precipitation_rate"] = true;
    ts["data"]["instant"]["details"]["air_temperature"] = true;
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter));
    if (err) {
      Serial.printf("JSON-feil fra nowcast: %s\n", err.c_str());
    } else if (strcmp(doc["properties"]["meta"]["radar_coverage"] | "", "ok") != 0) {
      Serial.println("Nowcast: radaren dekker ikke stedet nå");
      out = {};
      out.fetched = time(nullptr);  // ingen melding, men ikke en feil
      res = JR_NEW;
    } else {
      out = {};
      out.temp = NAN;
      for (JsonObject it : doc["properties"]["timeseries"].as<JsonArray>()) {
        if (out.n >= NOWCAST_MAX) break;
        JsonObject det = it["data"]["instant"]["details"];
        if (out.n == 0) out.temp = det["air_temperature"] | NAN;
        out.t[out.n] = parse_iso_utc(it["time"] | "");
        out.rate[out.n] = det["precipitation_rate"] | 0.0f;
        out.n++;
      }
      out.fetched = time(nullptr);
      res = out.n > 0 ? JR_NEW : JR_FAILED;
    }
  } else if (code == 422) {
    Serial.println("Nowcast: stedet er utenfor dekningsområdet");
    res = JR_UNCHANGED;
  } else {
    Serial.printf("Nowcast-feil: HTTP %d\n", code);
  }
  http.end();
  return res;
}

// ---------- Oppdatering over nett (kjøres i nettverksoppgaven) ----------
// GitHub sender videre til release-assets.githubusercontent.com; begge sjekkes mot rotsertifikatene i
// ota_sertifikater.h, så ingen kan lure inn falsk programvare. Update sjekker i tillegg bildets SHA-256.
// Feiler TLS-sjekken (f.eks. fordi GitHub har byttet sertifikatleverandør om noen år), prøves det på nytt
// med hele Mozilla-lista over rotsertifikater (ota_rotbundle.h), så oppdateringene ikke stopper opp.
static bool ota_get_once(HTTPClient &http, WiFiClientSecure &client, const char *url, bool bundle, int &code) {
  if (bundle) client.setCACertBundle(OTA_ROOT_BUNDLE);
  else client.setCACert(OTA_ROOT_CAS);
  http.useHTTP10(true);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(APP_USER_AGENT);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  code = -1;
  if (!http.begin(client, url)) return false;
  code = http.GET();
  if (code == HTTP_CODE_OK) return true;
  Serial.printf("OTA: HTTP %d (%s, %s)\n", code, url, bundle ? "sertifikatliste" : "faste røtter");
  http.end();
  return false;
}

// Kalleren lager http/client på nytt for andre forsøk, derfor to par
static bool ota_get(HTTPClient &http, WiFiClientSecure &client, HTTPClient &http2, WiFiClientSecure &client2,
                    const char *url, HTTPClient *&used) {
  int code;
  used = &http;
  if (!ota_force_bundle && ota_get_once(http, client, url, false, code)) return true;
  if (!ota_force_bundle && code > 0) return false;  // serveren svarte (f.eks. 404): ikke et sertifikatproblem
  esp_task_wdt_reset();
  used = &http2;
  return ota_get_once(http2, client2, url, true, code);
}

static JobResult job_ota(int &remote) {
  remote = 0;
  if (WiFi.status() != WL_CONNECTED) return JR_FAILED;

  {
    WiFiClientSecure client, client2;
    HTTPClient http, http2, *h;
    if (!ota_get(http, client, http2, client2, OTA_BASE_URL "version.txt", h)) return JR_FAILED;
    remote = h->getString().toInt();
    h->end();
  }
  if (remote <= 0) return JR_FAILED;  // ikke et versjonsnummer: noe er galt med releasen
  Serial.printf("OTA: denne versjonen v%d, nyeste v%d\n", FW_VERSION, remote);
  if (remote <= FW_VERSION) return JR_UNCHANGED;
  if (remote == ota_bad_version && (!ota_bad_at || !time_is_valid() || time(nullptr) - ota_bad_at < OTA_BAD_RETRY_S)) {
    Serial.printf("OTA: v%d ble rullet tilbake tidligere, venter med å prøve igjen\n", remote);
    return JR_UNCHANGED;
  }
  esp_task_wdt_reset();

  WiFiClientSecure client_a, client_b;
  HTTPClient http_a, http_b, *hp;
  if (!ota_get(http_a, client_a, http_b, client_b, OTA_BASE_URL "firmware.bin", hp)) return JR_FAILED;
  HTTPClient &http = *hp;
  int size = http.getSize();
  if (size <= 0 || !Update.begin(size, U_FLASH)) {
    Serial.printf("OTA: kan ikke starte (%d byte): %s\n", size, Update.errorString());
    http.end();
    return JR_FAILED;
  }
  static uint8_t buf[2048];
  WiFiClient *s = http.getStreamPtr();
  int got = 0;
  uint32_t last = millis();
  while (got < size && millis() - last < HTTP_TIMEOUT_MS) {
    esp_task_wdt_reset();
    int avail = s->available();
    if (avail > 0) {
      int r = s->read(buf, min(avail, (int)sizeof(buf)));
      if (r > 0) {
        if (Update.write(buf, r) != (size_t)r) break;
        got += r;
        last = millis();
      }
    } else if (!s->connected()) {
      break;
    } else {
      delay(5);
    }
  }
  http.end();
  if (got != size) {
    Serial.printf("OTA: avbrutt etter %d av %d byte (%s)\n", got, size, Update.errorString());
    Update.abort();
    return JR_FAILED;
  }
  if (!Update.end()) {
    Serial.printf("OTA: feil ved fullføring: %s\n", Update.errorString());
    return JR_FAILED;
  }
  Serial.printf("OTA: v%d installert\n", remote);
  return JR_NEW;
}

// ---------- Nettverksoppgaven ----------
static void net_task(void *) {
  esp_task_wdt_add(NULL);
  NetJob job;
  for (;;) {
    esp_task_wdt_reset();
    if (xQueueReceive(job_q, &job, pdMS_TO_TICKS(5000)) != pdTRUE) continue;
    while (xSemaphoreTake(net_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) esp_task_wdt_reset();
    NetResult r = { job.type, job.gen, JR_FAILED, SRC_NONE, 0 };
    switch (job.type) {
      case JOB_WEATHER:
        job_weather(job, r);
        break;
      case JOB_GEOCODE:
        r.count = WiFi.status() == WL_CONNECTED ? geocode_query(job.query, places_new) : 0;
        r.res = r.count > 0 ? JR_NEW : JR_FAILED;
        break;
      case JOB_OTA:
        r.res = job_ota(r.count);  // count = nyeste versjon på GitHub
        break;
      case JOB_ALERTS:
        r.res = WiFi.status() == WL_CONNECTED && fetch_alerts(job.lat, job.lon, alert_new) ? JR_NEW : JR_FAILED;
        break;
      case JOB_NOWCAST:
        r.res = WiFi.status() == WL_CONNECTED ? fetch_nowcast(job.lat, job.lon, nowcast_new) : JR_FAILED;
        break;
    }
    xSemaphoreGive(net_mutex);
    esp_task_wdt_reset();
    xQueueSend(result_q, &r, portMAX_DELAY);  // maks fem jobber samtidig, køa har plass til seks
  }
}

// ---------- Jobber og svar (hovedløkka) ----------
static bool post_job(const NetJob &job) { return xQueueSend(job_q, &job, 0) == pdTRUE; }

void fetch_weather() {
  if (step_count == 0 && lbl_today_feels_like) {
    lv_label_set_text(lbl_today_feels_like, TXT_FETCHING);
    lv_label_set_text(lbl_today_feels_val, "");
  }
  NetJob job = {};
  job.type = JOB_WEATHER;
  job.gen = location_gen;
  job.lat = atof(latitude);
  job.lon = atof(longitude);
  job.allow_304 = step_count > 0 && data_source == SRC_MET;
  if (post_job(job)) fetch_in_flight = true;
  else next_fetch_ms = millis() + RETRY_INTERVAL_MS;
}

static void apply_weather_result(const NetResult &r) {
  if (r.gen != location_gen) {  // stedet ble byttet mens vi hentet: hent for det nye stedet
    force_fetch = true;
    return;
  }
  if (r.res != JR_FAILED) {
    if (r.res == JR_NEW) {
      memcpy(steps, steps_new, r.count * sizeof(ForecastStep));
      step_count = r.count;
    }
    data_source = r.src;
    fail_streak = 0;
    last_ok_ms = millis();
    next_fetch_ms = millis() + UPDATE_INTERVAL_MS;  // prøver alltid MET først neste gang
  } else {
    // Vent 1, 2, 4, 8, så 10 min mellom forsøkene, så vi ikke maser på tjenestene
    if (fail_streak < 255) fail_streak++;
    uint32_t wait = RETRY_INTERVAL_MS << min((int)fail_streak - 1, 3);
    next_fetch_ms = millis() + (wait < UPDATE_INTERVAL_MS ? wait : UPDATE_INTERVAL_MS);
  }
  render_weather();
  update_status();
}

static void start_geocode(const char *q) {
  if (geocode_in_flight) {  // søk på nytt når det forrige er ferdig
    strlcpy(pending_query, q, sizeof(pending_query));
    return;
  }
  NetJob job = {};
  job.type = JOB_GEOCODE;
  strlcpy(job.query, q, sizeof(job.query));
  if (!post_job(job)) return;
  geocode_in_flight = true;
  if (location_win) {
    lv_dropdown_set_options(results_dd, TXT_SEARCHING);
    lv_obj_clear_flag(results_dd, LV_OBJ_FLAG_CLICKABLE);
    set_save_button_enabled(false);
  }
}

static bool request_ota() {
  if (ota_in_flight || WiFi.status() != WL_CONNECTED) return false;
  NetJob job = {};
  job.type = JOB_OTA;
  if (!post_job(job)) return false;
  ota_in_flight = true;
  return true;
}

// Farevarsler hver halvtime, radarvarsel hvert 5. minutt mens skjermen er på
static void request_extras() {
  if (WiFi.status() != WL_CONNECTED || !time_is_valid()) return;
  if (!alerts_in_flight && (int32_t)(millis() - next_alerts_ms) >= 0) {
    NetJob job = {};
    job.type = JOB_ALERTS;
    job.gen = location_gen;
    job.lat = atof(latitude);
    job.lon = atof(longitude);
    if (post_job(job)) alerts_in_flight = true;
    next_alerts_ms = millis() + ALERTS_INTERVAL_MS;
  }
  bool screen_on = !night_mode_active || temp_screen_wakeup_active;
  if (!nowcast_in_flight && screen_on && nowcast_off_gen != location_gen &&
      (int32_t)(millis() - next_nowcast_ms) >= 0) {
    NetJob job = {};
    job.type = JOB_NOWCAST;
    job.gen = location_gen;
    job.lat = atof(latitude);
    job.lon = atof(longitude);
    if (post_job(job)) nowcast_in_flight = true;
    next_nowcast_ms = millis() + NOWCAST_INTERVAL_MS;
  }
}

static void render_alert();
static void update_ticker(bool advance);

static bool restart_pending = false;

// ---------- Sikkerhetsnett for oppdateringer (tilbakerulling) ----------
// Arduino-kjernen godkjenner ellers hver nye versjon med en gang den starter. Her venter vi til den har
// nådd GitHub; krasjer den eller starter den på nytt før det, starter ESP32 forrige versjon i stedet.
extern "C" bool verifyRollbackLater() { return true; }

static void ota_mark_valid() {
  if (!ota_pending_verify) return;
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
    ota_pending_verify = false;
    prefs.remove("otaTry");
    Serial.printf("OTA: v%d er godkjent\n", FW_VERSION);
  }
}

// Kalles ved oppstart: finn ut om vi er en ny versjon som venter på godkjenning, eller om forrige
// forsøk på å oppdatere ble rullet tilbake (da huskes versjonen, så den ikke lastes ned igjen med en gang).
static void ota_boot_bookkeeping() {
  esp_ota_img_states_t st;
  const esp_partition_t *running = esp_ota_get_running_partition();
  ota_pending_verify = running && esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  int tried = prefs.getInt("otaTry", 0);
  if (tried > FW_VERSION) {
    Serial.printf("OTA: v%d virket ikke og ble rullet tilbake til v%d\n", tried, FW_VERSION);
    prefs.putInt("otaBad", tried);
    prefs.putInt("otaBadAt", time_is_valid() ? (int32_t)time(nullptr) : 0);
    prefs.remove("otaTry");
  } else if (tried && !ota_pending_verify) {
    prefs.remove("otaTry");  // installert med kabel e.l.
  }
  ota_bad_version = prefs.getInt("otaBad", 0);
  ota_bad_at = prefs.getInt("otaBadAt", 0);
  Serial.printf("OTA: kjører fra %s\n", running ? running->label : "?");
  if (ota_pending_verify) Serial.printf("OTA: v%d er ny og venter på godkjenning\n", FW_VERSION);
}

static void process_net_results() {
  NetResult r;
  while (xQueueReceive(result_q, &r, 0) == pdTRUE) {
    switch (r.type) {
      case JOB_WEATHER:
        fetch_in_flight = false;
        apply_weather_result(r);
        break;
      case JOB_GEOCODE:
        geocode_in_flight = false;
        if (pending_query[0]) {  // et nyere søk venter; dette svaret er utdatert
          char q[sizeof(pending_query)];
          strlcpy(q, pending_query, sizeof(q));
          pending_query[0] = '\0';
          start_geocode(q);
        } else {
          place_count = r.count;
          memcpy(places, places_new, r.count * sizeof(Place));
          populate_results_dropdown();
        }
        break;
      case JOB_OTA:
        ota_in_flight = false;
        // Sjekken nådde GitHub: denne versjonen kan altså oppdatere seg selv, og godkjennes
        if (r.res != JR_FAILED) ota_mark_valid();
        if (r.res == JR_NEW) {
          prefs.putInt("otaTry", r.count);  // så neste oppstart ser om den nye versjonen ble rullet tilbake
          restart_pending = true;
        }
        break;
      case JOB_ALERTS:
        alerts_in_flight = false;
        if (r.gen != location_gen) next_alerts_ms = millis();  // nytt sted: hent på nytt
        else if (r.res == JR_NEW) alert = alert_new;
        else next_alerts_ms = millis() + RETRY_INTERVAL_MS * 5;  // feil: prøv igjen om 5 min
        render_alert();
        break;
      case JOB_NOWCAST:
        nowcast_in_flight = false;
        if (r.gen != location_gen) next_nowcast_ms = millis();
        else if (r.res == JR_NEW) memcpy(&nowcast, &nowcast_new, sizeof(nowcast));
        else if (r.res == JR_UNCHANGED) nowcast_off_gen = r.gen;
        break;
    }
  }
  // Ny versjon installert: start på nytt når ingen holder på med innstillinger o.l.
  if (restart_pending && !settings_win && !calibrating && !xkcd_showing) quiet_restart("ny versjon installert");
}

// Statuslinja: tom når alt er normalt (da vises vinden på samme plass)
static void update_status() {
  if (!lbl_status) return;
  char buf[40] = "";
  uint32_t color = CP_DIM;
  if (step_count == 0) {
    if (fail_streak > 0) {
      lv_label_set_text(lbl_today_feels_like, TXT_NO_CONTACT);
      strlcpy(buf, TXT_STATUS_RETRY, sizeof(buf));
      color = CP_MAGENTA;
    }
  } else if (fail_streak > 0 && millis() - last_ok_ms > STALE_MS) {
    if (time_is_valid()) {
      time_t t = time(nullptr) - (time_t)((millis() - last_ok_ms) / 1000);
      struct tm lt;
      localtime_r(&t, &lt);
      snprintf(buf, sizeof(buf), TXT_STATUS_OLD, lt.tm_hour, lt.tm_min);
    } else {
      strlcpy(buf, TXT_STATUS_OLD_NOTIME, sizeof(buf));
    }
    color = CP_MAGENTA;
  } else if (data_source == SRC_OPEN_METEO) {
    strlcpy(buf, TXT_STATUS_FALLBACK, sizeof(buf));
  }
  if (strcmp(lv_label_get_text(lbl_status), buf) != 0) {
    lv_label_set_text(lbl_status, buf);
    lv_obj_set_style_text_color(lbl_status, lv_color_hex(color), 0);
  }
  if (lbl_ticker) {
    if (buf[0]) lv_obj_add_flag(lbl_ticker, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(lbl_ticker, LV_OBJ_FLAG_HIDDEN);
  }
}

// ---------- Infolinja ----------
// Bytter hvert 4. sekund mellom det som er aktuelt: vind (alltid), sol, UV, regn fra radar og glatt føre.

// Glatt føre: nedbør rundt null grader, eller nedbør i plussgrader som fryser til, de neste 12 timene
static bool slippery_ahead() {
  bool wet_warm = false;
  for (int i = cur_start; i < step_count && i < cur_start + 12; i++) {
    const ForecastStep &s = steps[i];
    bool wet = !isnan(s.precip1) && s.precip1 >= 0.1f;
    if (wet && s.temp >= -3.0f && s.temp <= 1.0f) return true;
    if (wet && s.temp > 1.0f) wet_warm = true;
    if (wet_warm && s.temp <= -0.5f) return true;
  }
  return false;
}

// «Regn om 20 min» / «Tørt om 15 min» fra radarvarselet. false når det ikke er noe å melde.
static bool nowcast_message(char *buf, size_t len) {
  const float WET = 0.1f;  // mm/t
  if (!nowcast.fetched || nowcast.n == 0 || !time_is_valid()) return false;
  time_t now = time(nullptr);
  if (now - nowcast.fetched > NOWCAST_MAX_AGE_S) return false;
  int i0 = 0;
  while (i0 < nowcast.n - 1 && nowcast.t[i0] + 300 <= now) i0++;
  float temp = !isnan(nowcast.temp) ? nowcast.temp : (step_count ? steps[cur_start].temp : 5.0f);
  const char *word = temp <= 0.0f ? TXT_PRECIP_SNOW : (temp <= 1.5f ? TXT_PRECIP_SLEET : TXT_PRECIP_RAIN);
  bool wet_now = nowcast.rate[i0] >= WET;
  for (int j = i0 + 1; j < nowcast.n; j++) {
    bool wet = nowcast.rate[j] >= WET;
    // Opphold må vare minst to steg (10 min) for å meldes
    if (wet_now && !wet && (j + 1 >= nowcast.n || nowcast.rate[j + 1] < WET)) {
      snprintf(buf, len, TXT_DRY_IN, max(5, (int)((nowcast.t[j] - now) / 60 + 4) / 5 * 5));
      return true;
    }
    if (!wet_now && wet) {
      snprintf(buf, len, TXT_PRECIP_IN, word, max(5, (int)((nowcast.t[j] - now) / 60 + 4) / 5 * 5));
      return true;
    }
  }
  return false;
}

static bool ticker_text(uint8_t kind, char *buf, size_t len, uint32_t &color) {
  if (step_count == 0) return false;
  const ForecastStep &cur = steps[cur_start];
  switch (kind) {
    case TK_WIND: {  // «Vind 4 m/s SV». Kuling (fra 11 m/s) markeres med varselfargen.
      static const char *const DIRS[8] = { "N", "NØ", "Ø", "SØ", "S", "SV", "V", "NV" };
      int v = (int)lroundf(cur.wind);
      if (v < 1) strlcpy(buf, TXT_WIND_CALM, len);
      else if (isnan(cur.wind_dir)) snprintf(buf, len, "%s %d m/s", TXT_WIND, v);
      else snprintf(buf, len, "%s %d m/s %s", TXT_WIND, v, DIRS[(int)lroundf(cur.wind_dir / 45.0f) & 7]);
      color = v >= 11 ? CP_MAGENTA : (v >= 6 ? CP_YELLOW : CP_SOFT);
      return true;
    }
    case TK_SUN: {
      if (!time_is_valid()) return false;
      time_t now = time(nullptr), rise, set;
      int r = sun_times(now, atof(latitude), atof(longitude), rise, set);
      if (r == 0) strlcpy(buf, TXT_POLAR_NIGHT, len);
      else if (r == 2) strlcpy(buf, TXT_MIDNIGHT_SUN, len);
      else {
        struct tm a, b;
        localtime_r(&rise, &a);
        localtime_r(&set, &b);
        snprintf(buf, len, TXT_SUN, a.tm_hour, a.tm_min, b.tm_hour, b.tm_min);
      }
      color = pal->wx[WC_SUN];
      return true;
    }
    case TK_UV: {  // bare når det er verdt å tenke på solkrem (3 eller mer)
      if (isnan(cur.uv) || lroundf(cur.uv) < 3) return false;
      int v = (int)lroundf(cur.uv);
      snprintf(buf, len, TXT_UV, v);
      color = v >= 6 ? CP_MAGENTA : CP_YELLOW;
      return true;
    }
    case TK_RAIN:
      color = CP_CYAN;
      return nowcast_message(buf, len);
    case TK_ICE:
      if (!slippery_ahead()) return false;
      strlcpy(buf, TXT_ICE, len);
      color = pal->temp_minus;
      return true;
  }
  return false;
}

// advance = gå videre til neste aktuelle linje; ellers oppdateres den som vises
static void update_ticker(bool advance) {
  if (!lbl_ticker) return;
  char buf[40] = "";
  uint32_t color = CP_SOFT;
  bool found = false;
  for (int i = advance ? 1 : 0; i <= TK_COUNT && !found; i++) {
    uint8_t k = (ticker_kind + i) % TK_COUNT;
    if (ticker_text(k, buf, sizeof(buf), color)) {
      ticker_kind = k;
      found = true;
    }
  }
  if (!found) buf[0] = '\0';
  if (strcmp(lv_label_get_text(lbl_ticker), buf) != 0) lv_label_set_text(lbl_ticker, buf);
  lv_obj_set_style_text_color(lbl_ticker, lv_color_hex(color), 0);
  ticker_ms = millis();
}

// ---------- Farevarsel ----------
// Stripa erstatter overskriften over varselboksen så lenge varselet gjelder
static void render_alert() {
  if (!alert_bar) return;
  char buf[96] = "";
  time_t now = time(nullptr);
  bool show = alert.level > 0 && time_is_valid() && now < alert.end;
  if (show) {
    static const char *const LEVELS[4] = { "", TXT_ALERT_YELLOW, TXT_ALERT_ORANGE, TXT_ALERT_RED };
    if (alert.start <= now) {
      snprintf(buf, sizeof(buf), TXT_ALERT_NOW, LEVELS[alert.level], alert.name);
    } else if (local_day_number(alert.start) == local_day_number(now)) {
      struct tm lt;
      localtime_r(&alert.start, &lt);
      snprintf(buf, sizeof(buf), TXT_ALERT_AT, LEVELS[alert.level], lt.tm_hour, alert.name);
    } else {
      snprintf(buf, sizeof(buf), TXT_ALERT_TOMORROW, LEVELS[alert.level], alert.name);
    }
  }
  bool was_shown = !lv_obj_has_flag(alert_bar, LV_OBJ_FLAG_HIDDEN);
  if (show == was_shown && strcmp(lv_label_get_text(lbl_alert), buf) == 0) return;
  lv_label_set_text(lbl_alert, buf);
  // Fast farge etter nivå (som hos yr), uavhengig av fargetema
  static const uint32_t BG[4] = { 0, 0xffd400, 0xff8c00, 0xd50000 };
  lv_obj_set_style_bg_color(alert_bar, lv_color_hex(BG[alert.level & 3]), 0);
  lv_obj_set_style_text_color(lbl_alert, lv_color_hex(alert.level == 3 ? 0xffffff : 0x000000), 0);
  lv_obj_t *covered[3] = { lbl_forecast, lbl_col_a, lbl_col_b };
  for (lv_obj_t *o : covered) {
    if (show) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
  if (show) lv_obj_clear_flag(alert_bar, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(alert_bar, LV_OBJ_FLAG_HIDDEN);
}

// ---------- Nattklokke ----------
// Stor, svak klokke og temperaturen på svart bakgrunn, i eget lag over alt annet
#define NIGHT_CLOCK_COLOR 0xffb347
#define NIGHT_TEMP_COLOR 0xa07a40
static void update_night_clock() {
  if (!night_clock || lv_obj_has_flag(night_clock, LV_OBJ_FLAG_HIDDEN) || !time_is_valid()) return;
  time_t now = time(nullptr);
  struct tm lt;
  localtime_r(&now, &lt);
  char buf[12];
  snprintf(buf, sizeof(buf), "%02d", lt.tm_hour);
  lv_label_set_text(lbl_nc_hh, buf);
  snprintf(buf, sizeof(buf), "%02d", lt.tm_min);
  lv_label_set_text(lbl_nc_mm, buf);
  if (step_count > 0) format_temp(buf, sizeof(buf), steps[cur_start].temp);
  else buf[0] = '\0';
  lv_label_set_text(lbl_nc_temp, buf);
}

static void show_night_clock(bool on) {
  if (on && !night_clock) {
    night_clock = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(night_clock);
    lv_obj_set_size(night_clock, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_set_style_bg_color(night_clock, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(night_clock, LV_OPA_COVER, 0);
    lv_obj_clear_flag(night_clock, LV_OBJ_FLAG_CLICKABLE);
    // Den store fonten har ikke kolon: timer og minutter i hver sin label, to prikker imellom
    lbl_nc_hh = make_label(night_clock, FONT_MONO_B40, NIGHT_CLOCK_COLOR, "");
    lv_obj_align(lbl_nc_hh, LV_ALIGN_RIGHT_MID, -(SCREEN_WIDTH / 2 + 8), -20);
    lbl_nc_mm = make_label(night_clock, FONT_MONO_B40, NIGHT_CLOCK_COLOR, "");
    lv_obj_align(lbl_nc_mm, LV_ALIGN_LEFT_MID, SCREEN_WIDTH / 2 + 8, -20);
    for (int i = 0; i < 2; i++) {
      lv_obj_t *dot = lv_obj_create(night_clock);
      lv_obj_remove_style_all(dot);
      lv_obj_set_size(dot, 5, 5);
      lv_obj_set_style_bg_color(dot, lv_color_hex(NIGHT_CLOCK_COLOR), 0);
      lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
      lv_obj_align(dot, LV_ALIGN_CENTER, 0, i == 0 ? -27 : -13);
    }
    lbl_nc_temp = make_label(night_clock, FONT_MONO_B16, NIGHT_TEMP_COLOR, "");
    lv_obj_align(lbl_nc_temp, LV_ALIGN_CENTER, 0, 24);
  }
  if (!night_clock) return;
  bool shown = !lv_obj_has_flag(night_clock, LV_OBJ_FLAG_HIDDEN);
  if (on && !shown) lv_obj_clear_flag(night_clock, LV_OBJ_FLAG_HIDDEN);
  if (!on && shown) lv_obj_add_flag(night_clock, LV_OBJ_FLAG_HIDDEN);
  if (on) update_night_clock();
}

void render_weather() {
  if (step_count == 0) return;

  time_t now = time(nullptr);
  bool have_time = time_is_valid();

  // Første tidssteg som gjelder nå (gjeldende time)
  int start = 0;
  if (have_time) {
    while (start < step_count - 1 && steps[start].t + 3600 <= now) start++;
    struct tm lt;
    localtime_r(&now, &lt);
    last_rendered_hour = lt.tm_hour;
  }

  // --- Nå ---
  const ForecastStep &cur = steps[start];
  Symbol sym_now = cur.sym1.kind != WX_NONE ? cur.sym1 : cur.sym6;
  bool snowy = sym_now.kind == WX_SNOW || sym_now.kind == WX_HEAVY_SNOW || sym_now.kind == WX_LIGHT_SNOW;
  if (snowy && cur.wind >= 15.0f && sym_now.kind == WX_HEAVY_SNOW) sym_now.kind = WX_BLIZZARD;
  else if (snowy && cur.wind >= 10.0f) sym_now.kind = WX_BLOWING_SNOW;

  char buf[40];
  set_temp_label(lbl_today_temp, cur.temp, false);
  lv_label_set_text(lbl_today_feels_like, TXT_FEELS_LIKE " ");
  set_temp_label(lbl_today_feels_val, isnan(cur.feels) ? feels_like(cur.temp, cur.wind) : cur.feels);
  cur_start = start;
  update_ticker(false);
  set_wx_icon(img_today_icon, sym_now);

  // --- Timevarsel ---
  for (int i = 0; i < 7; i++) {
    int idx = start + i;
    if (idx >= step_count) {
      lv_label_set_text(lbl_hourly[i], "");
      lv_label_set_text(lbl_hourly_precip[i], "");
      lv_label_set_text(lbl_hourly_temp[i], "");
      lv_obj_add_flag(img_hourly[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    const ForecastStep &s = steps[idx];
    if (i == 0) {
      lv_label_set_text(lbl_hourly[i], TXT_NOW);
      lv_obj_set_style_text_color(lbl_hourly[i], lv_color_hex(CP_CYAN), 0);
    } else {
      struct tm lt;
      localtime_r(&s.t, &lt);
      snprintf(buf, sizeof(buf), "%02d", lt.tm_hour);
      lv_label_set_text(lbl_hourly[i], buf);
      lv_obj_set_style_text_color(lbl_hourly[i], lv_color_hex(CP_TEXT), 0);
    }
    lv_obj_clear_flag(img_hourly[i], LV_OBJ_FLAG_HIDDEN);
    set_wx_icon(img_hourly[i], s.sym1.kind != WX_NONE ? s.sym1 : s.sym6);

    if (!isnan(s.precip1) && s.precip1 >= 0.05f) {
      int tenths = (int)lroundf(s.precip1 * 10.0f);
      snprintf(buf, sizeof(buf), "%d,%d mm", tenths / 10, tenths % 10);
      lv_label_set_text(lbl_hourly_precip[i], buf);
      lv_obj_set_style_text_color(lbl_hourly_precip[i], lv_color_hex(s.precip1 >= 2.0f ? CP_MAGENTA : CP_CYAN), 0);
    } else {
      lv_label_set_text(lbl_hourly_precip[i], "-");
      lv_obj_set_style_text_color(lbl_hourly_precip[i], lv_color_hex(CP_DIM), 0);
    }
    set_temp_label(lbl_hourly_temp[i], s.temp);
  }

  // --- 7-dagersvarsel ---
  int32_t today = have_time ? local_day_number(now) : local_day_number(steps[0].t);
  for (int d = 0; d < 7; d++) {
    int32_t day = today + d;
    // Dag = høyeste temperatur kl. 06-18. Natt = laveste fra kl. 18 til kl. 06 neste morgen.
    // 6-timersverdiene (min/maks) brukes når perioden i hovedsak ligger innenfor.
    float tday = -INFINITY, tnight = INFINITY;
    bool any = false;
    Symbol sym = { WX_NONE, false };
    int best_dist = 99;

    for (int i = (d == 0 ? start : 0); i < step_count; i++) {
      const ForecastStep &s = steps[i];
      int32_t sd = local_day_number(s.t);
      if (sd < day) continue;
      if (sd > day + 1) break;
      struct tm lt;
      localtime_r(&s.t, &lt);
      int h = lt.tm_hour;
      if (sd == day) {
        any = true;
        if (h >= 6 && h < 18) tday = fmaxf(tday, s.temp);
        else if (h >= 18) tnight = fminf(tnight, s.temp);
        if (h >= 5 && h <= 13 && !isnan(s.tmax6)) tday = fmaxf(tday, s.tmax6);
        if (h >= 17 && !isnan(s.tmin6)) tnight = fminf(tnight, s.tmin6);
        // Dagens symbol: 6-timersperioden som starter nærmest kl. 12
        if (s.sym6.kind != WX_NONE) {
          int dist = abs(h - 12);
          if (dist < best_dist) {
            best_dist = dist;
            sym = s.sym6;
          }
        }
      } else if (h < 6) {  // natten etter, fram til kl. 06
        tnight = fminf(tnight, s.temp);
        if (h <= 1 && !isnan(s.tmin6)) tnight = fminf(tnight, s.tmin6);
      }
    }

    if (!any) {  // ingen data for denne dagen
      lv_label_set_text(lbl_daily_day[d], "");
      lv_label_set_text(lbl_daily_dayt[d], "");
      lv_label_set_text(lbl_daily_night[d], "");
      lv_obj_add_flag(img_daily[d], LV_OBJ_FLAG_HIDDEN);
      continue;
    }

    if (d == 0) {
      lv_label_set_text(lbl_daily_day[d], TXT_TODAY);
      if (sym.kind == WX_NONE) sym = sym_now;
    } else {
      time_t noon = (time_t)day * 86400 + 12 * 3600;
      struct tm lt;
      gmtime_r(&noon, &lt);
      lv_label_set_text(lbl_daily_day[d], TXT_WEEKDAYS[lt.tm_wday]);
      lv_obj_set_style_text_color(lbl_daily_day[d], lv_color_hex((lt.tm_wday == 0 || lt.tm_wday == 6) ? CP_MAGENTA : CP_TEXT), 0);
    }
    if (d == 0) lv_obj_set_style_text_color(lbl_daily_day[d], lv_color_hex(CP_CYAN), 0);
    // Er dagen allerede over (i kveld), eller mangler natten (siste dag), vises en strek
    lv_obj_t *cells[2] = { lbl_daily_dayt[d], lbl_daily_night[d] };
    float vals[2] = { tday, tnight };
    for (int k = 0; k < 2; k++) {
      if (isinf(vals[k])) {
        lv_label_set_text(cells[k], "-");
        lv_obj_set_style_text_color(cells[k], lv_color_hex(CP_DIM), 0);
      } else {
        set_temp_label(cells[k], vals[k]);
      }
    }
    lv_obj_clear_flag(img_daily[d], LV_OBJ_FLAG_HIDDEN);
    set_wx_icon(img_daily[d], sym, d > 0);
  }
  render_alert();
}

// ---------- Stedssøk ----------
String urlencode(const char *str) {
  String encoded;
  char buf[4];
  for (const char *p = str; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += (char)c;
    } else {
      snprintf(buf, sizeof(buf), "%%%02X", c);
      encoded += buf;
    }
  }
  return encoded;
}

static void set_save_button_enabled(bool enabled) {
  lv_palette_t c = enabled ? LV_PALETTE_GREEN : LV_PALETTE_GREY;
  lv_obj_set_style_bg_color(btn_save_loc, lv_palette_main(c), LV_PART_MAIN | LV_STATE_DEFAULT);
  lv_obj_set_style_bg_color(btn_save_loc, lv_palette_darken(c, 1), LV_PART_MAIN | LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btn_save_loc, LV_OPA_COVER, 0);
  if (enabled) lv_obj_add_flag(btn_save_loc, LV_OBJ_FLAG_CLICKABLE);
  else lv_obj_clear_flag(btn_save_loc, LV_OBJ_FLAG_CLICKABLE);
}

void populate_results_dropdown() {
  if (!location_win) return;
  dd_opts[0] = '\0';
  for (int i = 0; i < place_count; i++) {
    if (i > 0) strlcat(dd_opts, "\n", sizeof(dd_opts));
    strlcat(dd_opts, places[i].label, sizeof(dd_opts));
  }

  if (place_count > 0) {
    lv_dropdown_set_options_static(results_dd, dd_opts);
    lv_obj_add_flag(results_dd, LV_OBJ_FLAG_CLICKABLE);
  } else {
    lv_dropdown_set_options(results_dd, TXT_NO_RESULTS);
    lv_obj_clear_flag(results_dd, LV_OBJ_FLAG_CLICKABLE);
  }
  set_save_button_enabled(place_count > 0);
}

// Norsk tastatur til stedssøket (æ, ø, å). Knappene «ABC», «abc» og «1#» bytter modus
// (LVGL kjenner dem igjen på teksten). Tallmodus bruker LVGL sitt eget oppsett.
#define KB_KEY(w) ((lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_POPOVER | (w)))
#define KB_FN(w) ((lv_buttonmatrix_ctrl_t)(LV_KEYBOARD_CTRL_BUTTON_FLAGS | (w)))
#define KB_CHK(w) ((lv_buttonmatrix_ctrl_t)(LV_BUTTONMATRIX_CTRL_CHECKED | (w)))
static const char *const KB_MAP_LOWER[] = {
  "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "å", "\n",
  "a", "s", "d", "f", "g", "h", "j", "k", "l", "ø", "æ", "\n",
  "ABC", "z", "x", "c", "v", "b", "n", "m", "-", LV_SYMBOL_BACKSPACE, "\n",
  "1#", LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const char *const KB_MAP_UPPER[] = {
  "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "Å", "\n",
  "A", "S", "D", "F", "G", "H", "J", "K", "L", "Ø", "Æ", "\n",
  "abc", "Z", "X", "C", "V", "B", "N", "M", "-", LV_SYMBOL_BACKSPACE, "\n",
  "1#", LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t KB_CTRL[] = {
  KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1),
  KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1), KB_KEY(1),
  KB_FN(3), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_KEY(2), KB_CHK(3),
  KB_FN(2), KB_FN(2), KB_CHK(2), (lv_buttonmatrix_ctrl_t)6, KB_CHK(2), KB_FN(2)
};

static void hide_keyboard() {
  if (!kb) return;
  lv_keyboard_set_textarea(kb, nullptr);
  lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

static void close_location_dialog() {
  hide_keyboard();
  if (location_win) lv_obj_del(location_win);
  location_win = nullptr;
}

// Lagrer et nytt sted og henter vær for det
static void apply_location(const char *label, double lat, double lon) {
  snprintf(latitude, sizeof(latitude), "%.4f", lat);
  snprintf(longitude, sizeof(longitude), "%.4f", lon);
  location = label;
  prefs.putString("latitude", latitude);
  prefs.putString("longitude", longitude);
  prefs.putString("location", location);

  if (lbl_loc) lv_label_set_text(lbl_loc, location.c_str());
  set_place_label();

  // Nytt sted: nullstill gamle data og hent på nytt
  // (en henting som pågår for det gamle stedet kastes, se location_gen)
  location_gen++;
  step_count = 0;
  data_source = SRC_NONE;
  fail_streak = 0;
  lv_label_set_text(lbl_today_temp, TXT_TEMP_PLACEHOLDER);
  lv_obj_set_style_text_color(lbl_today_temp, lv_color_hex(CP_TEXT), 0);
  lv_label_set_text(lbl_today_feels_val, "");
  lv_label_set_text(lbl_ticker, "");
  set_wx_icon(img_today_icon, { WX_NONE, false });
  alert = {};
  nowcast = {};
  next_alerts_ms = next_nowcast_ms = millis();
  render_alert();
  force_fetch = true;
}

static void location_save_event_cb(lv_event_t *e) {
  uint16_t idx = lv_dropdown_get_selected(results_dd);
  if (idx >= place_count) return;
  apply_location(places[idx].label, places[idx].lat, places[idx].lon);
  close_location_dialog();
}

static void location_cancel_event_cb(lv_event_t *e) { close_location_dialog(); }

static void ta_event_cb(lv_event_t *e) {
  lv_obj_t *ta = (lv_obj_t *)lv_event_get_target(e);
  lv_keyboard_set_textarea(kb, ta);
  lv_obj_move_foreground(kb);
  lv_obj_clear_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

static void kb_event_cb(lv_event_t *e) {
  lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
  if (lv_event_get_code(e) == LV_EVENT_READY && location_win) {
    const char *q = lv_textarea_get_text(loc_ta);
    if (strlen(q) > 0) start_geocode(q);
  }
}

static void ta_defocus_cb(lv_event_t *e) {
  if (kb) lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
}

void create_location_dialog() {
  location_win = lv_win_create(lv_scr_act());
  lv_obj_t *title = lv_win_add_title(location_win, TXT_CHANGE_LOCATION);
  lv_obj_set_style_height(lv_win_get_header(location_win), 30, 0);
  lv_obj_set_style_text_font(title, FONT_16, 0);
  lv_obj_set_style_margin_left(title, 10, 0);
  lv_obj_set_size(location_win, 240, 320);
  lv_obj_center(location_win);

  lv_obj_t *cont = lv_win_get_content(location_win);

  lv_obj_t *lbl = lv_label_create(cont);
  lv_label_set_text(lbl, TXT_CITY);
  lv_obj_set_style_text_font(lbl, FONT_14, 0);
  lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, 5, 10);

  loc_ta = lv_textarea_create(cont);
  lv_textarea_set_one_line(loc_ta, true);
  lv_textarea_set_placeholder_text(loc_ta, TXT_CITY_PLACEHOLDER);
  lv_obj_set_width(loc_ta, 170);
  lv_obj_align_to(loc_ta, lbl, LV_ALIGN_OUT_RIGHT_MID, 5, 0);
  lv_obj_add_event_cb(loc_ta, ta_event_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(loc_ta, ta_defocus_cb, LV_EVENT_DEFOCUSED, NULL);

  lv_obj_t *lbl2 = lv_label_create(cont);
  lv_label_set_text(lbl2, TXT_SEARCH_RESULTS);
  lv_obj_set_style_text_font(lbl2, FONT_14, 0);
  lv_obj_align(lbl2, LV_ALIGN_TOP_LEFT, 5, 50);

  results_dd = lv_dropdown_create(cont);
  lv_obj_set_width(results_dd, 200);
  lv_obj_align(results_dd, LV_ALIGN_TOP_LEFT, 5, 70);
  lv_obj_set_style_text_font(results_dd, FONT_14, LV_PART_MAIN);
  lv_obj_set_style_text_font(lv_dropdown_get_list(results_dd), FONT_14, LV_PART_MAIN);
  lv_dropdown_set_options(results_dd, "");
  lv_obj_clear_flag(results_dd, LV_OBJ_FLAG_CLICKABLE);

  btn_save_loc = lv_btn_create(cont);
  lv_obj_set_size(btn_save_loc, 80, 40);
  lv_obj_align(btn_save_loc, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_add_event_cb(btn_save_loc, location_save_event_cb, LV_EVENT_CLICKED, NULL);
  set_save_button_enabled(false);
  lv_obj_t *lbl_save = lv_label_create(btn_save_loc);
  lv_label_set_text(lbl_save, TXT_SAVE);
  lv_obj_set_style_text_font(lbl_save, FONT_14, 0);
  lv_obj_center(lbl_save);

  lv_obj_t *btn_cancel = lv_btn_create(cont);
  lv_obj_set_size(btn_cancel, 80, 40);
  lv_obj_align_to(btn_cancel, btn_save_loc, LV_ALIGN_OUT_LEFT_MID, -5, 0);
  lv_obj_add_event_cb(btn_cancel, location_cancel_event_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *lbl_cancel = lv_label_create(btn_cancel);
  lv_label_set_text(lbl_cancel, TXT_CANCEL);
  lv_obj_set_style_text_font(lbl_cancel, FONT_14, 0);
  lv_obj_center(lbl_cancel);
}

// ---------- Innstillinger ----------
// Meldingsboks åpnet fra innstillinger («Om» / «Nullstill Wi-Fi»); lukkes sammen med dem
static lv_obj_t *open_mbox = nullptr;
static void track_mbox(lv_obj_t *mbox) {
  if (open_mbox) lv_obj_del(open_mbox);
  open_mbox = mbox;
  lv_obj_add_event_cb(mbox, [](lv_event_t *e) {
    if (lv_event_get_target(e) == open_mbox) open_mbox = nullptr;
  }, LV_EVENT_DELETE, NULL);
}

static void close_settings() {
  save_prefs();
  if (open_mbox) lv_obj_del(open_mbox);
  hide_keyboard();
  if (location_win) close_location_dialog();
  if (settings_win) lv_obj_del(settings_win);
  settings_win = nullptr;
  lbl_loc = nullptr;
  lv_async_call([](void *) { update_theme(); }, nullptr);  // nytt tema tas i bruk når vinduet er lukket
}

static void reset_confirm_yes_cb(lv_event_t *e) {
  Serial.println("Sletter Wi-Fi-innstillinger og starter på nytt");
  WiFiManager wm;
  wm.resetSettings();
  delay(100);
  esp_restart();
}

static void reset_confirm_no_cb(lv_event_t *e) {
  lv_obj_del((lv_obj_t *)lv_event_get_user_data(e));
}

static void reset_wifi_event_handler(lv_event_t *e) {
  lv_obj_t *mbox = lv_msgbox_create(lv_scr_act());
  track_mbox(mbox);
  lv_obj_t *title = lv_msgbox_add_title(mbox, TXT_RESET);
  lv_obj_set_style_margin_left(title, 10, 0);
  lv_obj_set_style_text_font(title, FONT_16, 0);

  lv_obj_t *text = lv_msgbox_add_text(mbox, TXT_RESET_CONFIRM);
  lv_obj_set_style_text_font(text, FONT_12, 0);
  lv_msgbox_add_close_button(mbox);

  lv_obj_t *btn_no = lv_msgbox_add_footer_button(mbox, TXT_CANCEL);
  lv_obj_set_style_text_font(btn_no, FONT_12, 0);
  lv_obj_t *btn_yes = lv_msgbox_add_footer_button(mbox, TXT_RESET);
  lv_obj_set_style_text_font(btn_yes, FONT_12, 0);
  lv_obj_set_style_bg_color(btn_yes, lv_palette_main(LV_PALETTE_RED), LV_PART_MAIN | LV_STATE_DEFAULT);
  lv_obj_set_style_bg_color(btn_yes, lv_palette_darken(LV_PALETTE_RED, 1), LV_PART_MAIN | LV_STATE_PRESSED);
  lv_obj_set_style_text_color(btn_yes, lv_color_white(), 0);

  lv_obj_set_width(mbox, 230);
  lv_obj_center(mbox);
  lv_obj_set_style_border_width(mbox, 2, 0);
  lv_obj_set_style_border_color(mbox, lv_color_black(), 0);
  lv_obj_set_style_radius(mbox, 4, 0);

  lv_obj_add_event_cb(btn_yes, reset_confirm_yes_cb, LV_EVENT_CLICKED, mbox);
  lv_obj_add_event_cb(btn_no, reset_confirm_no_cb, LV_EVENT_CLICKED, mbox);
}

// «Om»: det man trenger når noen skal hjelpe over telefon
static void about_event_cb(lv_event_t *e) {
  char last[32];
  if (!last_ok_ms) {
    strlcpy(last, TXT_ABOUT_NEVER, sizeof(last));
  } else if (time_is_valid()) {
    time_t t = time(nullptr) - (time_t)((millis() - last_ok_ms) / 1000);
    struct tm lt;
    localtime_r(&t, &lt);
    snprintf(last, sizeof(last), "kl. %02d:%02d (%s)", lt.tm_hour, lt.tm_min, data_source == SRC_OPEN_METEO ? "Open-Meteo" : "yr");
  } else {
    snprintf(last, sizeof(last), TXT_ABOUT_MIN_AGO, (unsigned)((millis() - last_ok_ms) / 60000));
  }
  int rssi = WiFi.RSSI();
  const char *signal = WiFi.status() != WL_CONNECTED ? TXT_ABOUT_NO_WIFI
                       : rssi >= -60 ? TXT_ABOUT_GOOD : (rssi >= -70 ? TXT_ABOUT_OK : TXT_ABOUT_WEAK);
  uint32_t up = millis() / 60000;  // minutter (millis() går rundt etter 49 dager, men enheten starter på nytt hver natt)
  char text[320];
  snprintf(text, sizeof(text), TXT_ABOUT_FMT, FW_VERSION, WiFi.SSID().c_str(), signal, rssi,
           WiFi.localIP().toString().c_str(), (unsigned)(up / 1440), (unsigned)(up / 60 % 24), (unsigned)(up % 60),
           last, (unsigned)(ESP.getFreeHeap() / 1024));

  lv_obj_t *mbox = lv_msgbox_create(lv_scr_act());
  track_mbox(mbox);
  lv_obj_t *title = lv_msgbox_add_title(mbox, TXT_ABOUT_TITLE);
  lv_obj_set_style_margin_left(title, 10, 0);
  lv_obj_set_style_text_font(title, FONT_16, 0);
  lv_obj_t *body = lv_msgbox_add_text(mbox, text);
  lv_obj_set_style_text_font(body, FONT_12, 0);
  lv_msgbox_add_close_button(mbox);
  lv_obj_set_width(mbox, 230);
  lv_obj_center(mbox);
}

static void change_location_event_cb(lv_event_t *e) {
  if (!location_win) create_location_dialog();
}

static void calibrate_event_cb(lv_event_t *e) {
  close_settings();
  calibration_requested = true;  // kjøres fra loop(), utenfor LVGL sin hendelseshåndtering
}

static void settings_event_handler(lv_event_t *e) {
  lv_obj_t *tgt = (lv_obj_t *)lv_event_get_target(e);

  if (tgt == night_level_dd) {
    night_level = lv_dropdown_get_selected(night_level_dd);
  } else if (tgt == night_start_dd) {
    night_start_hour = lv_dropdown_get_selected(night_start_dd);
  } else if (tgt == night_end_dd) {
    night_end_hour = lv_dropdown_get_selected(night_end_dd);
  } else if (tgt == theme_dd) {
    theme_mode = lv_dropdown_get_selected(theme_dd);
  } else if (tgt == scheme_dd) {
    color_scheme = lv_dropdown_get_selected(scheme_dd);
  } else if (tgt == btn_close_obj) {
    close_settings();
  }
}

static lv_obj_t *make_settings_button(lv_obj_t *parent, const char *text, int w, lv_event_cb_t cb) {
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_set_size(btn, w, 38);
  lv_obj_set_style_pad_all(btn, 2, 0);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *l = lv_label_create(btn);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, FONT_12, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, w - 4);
  lv_obj_center(l);
  return btn;
}

static lv_obj_t *make_hour_dropdown(lv_obj_t *parent, uint8_t selected) {
  static char hour_opts[24 * 3];
  if (!hour_opts[0]) {
    char *p = hour_opts;
    for (int h = 0; h < 24; h++) p += sprintf(p, h < 23 ? "%02d\n" : "%02d", h);
  }
  lv_obj_t *dd = lv_dropdown_create(parent);
  lv_dropdown_set_options_static(dd, hour_opts);
  lv_dropdown_set_selected(dd, selected);
  lv_obj_set_width(dd, 58);
  lv_obj_set_style_pad_ver(dd, 4, 0);
  lv_obj_set_style_text_font(dd, FONT_12, 0);
  lv_obj_set_style_text_font(lv_dropdown_get_list(dd), FONT_12, 0);
  lv_obj_add_event_cb(dd, settings_event_handler, LV_EVENT_VALUE_CHANGED, NULL);
  return dd;
}

void create_settings_window() {
  if (settings_win) return;

  settings_win = lv_win_create(lv_scr_act());
  lv_obj_set_style_height(lv_win_get_header(settings_win), 30, 0);
  lv_obj_t *title = lv_win_add_title(settings_win, TXT_SETTINGS_TITLE);
  lv_obj_set_style_text_font(title, FONT_16, 0);
  lv_obj_set_style_margin_left(title, 10, 0);
  lv_obj_set_size(settings_win, 240, 320);
  lv_obj_center(settings_win);

  lv_obj_t *cont = lv_win_get_content(settings_win);

  // Lysstyrke
  lv_obj_t *lbl_b = make_label(cont, FONT_12, CP_TEXT, TXT_BRIGHTNESS);
  lv_obj_align(lbl_b, LV_ALIGN_TOP_LEFT, 0, 5);
  lv_obj_t *slider = lv_slider_create(cont);
  lv_slider_set_range(slider, BRIGHTNESS_MIN, 255);
  lv_slider_set_value(slider, brightness, LV_ANIM_OFF);
  lv_obj_set_width(slider, 120);
  lv_obj_align_to(slider, lbl_b, LV_ALIGN_OUT_RIGHT_MID, 12, 0);
  lv_obj_add_event_cb(slider, [](lv_event_t *e) {
    brightness = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
    set_backlight(brightness);
  }, LV_EVENT_VALUE_CHANGED, NULL);

  // Om natten: vanlig lys / dimmet / skjerm av
  lv_obj_t *lbl_night = make_label(cont, FONT_12, CP_TEXT, TXT_NIGHT_MODE);
  lv_obj_align(lbl_night, LV_ALIGN_TOP_LEFT, 0, 34);
  night_level_dd = lv_dropdown_create(cont);
  lv_dropdown_set_options_static(night_level_dd, TXT_NIGHT_OPTIONS);
  lv_dropdown_set_selected(night_level_dd, night_level);
  lv_obj_set_width(night_level_dd, 135);
  lv_obj_set_style_pad_ver(night_level_dd, 4, 0);
  lv_obj_set_style_text_font(night_level_dd, FONT_12, 0);
  lv_obj_set_style_text_font(lv_dropdown_get_list(night_level_dd), FONT_12, 0);
  lv_obj_align(night_level_dd, LV_ALIGN_TOP_RIGHT, 0, 28);
  lv_obj_add_event_cb(night_level_dd, settings_event_handler, LV_EVENT_VALUE_CHANGED, NULL);

  lv_obj_t *lbl_from = make_label(cont, FONT_12, CP_TEXT, TXT_NIGHT_FROM);
  lv_obj_align(lbl_from, LV_ALIGN_TOP_LEFT, 0, 66);
  night_start_dd = make_hour_dropdown(cont, night_start_hour);
  lv_obj_align_to(night_start_dd, lbl_from, LV_ALIGN_OUT_RIGHT_MID, 6, 0);
  lv_obj_t *lbl_to = make_label(cont, FONT_12, CP_TEXT, TXT_NIGHT_TO);
  lv_obj_align_to(lbl_to, night_start_dd, LV_ALIGN_OUT_RIGHT_MID, 6, 0);
  night_end_dd = make_hour_dropdown(cont, night_end_hour);
  lv_obj_align_to(night_end_dd, lbl_to, LV_ALIGN_OUT_RIGHT_MID, 6, 0);

  // Tema: mørk / lys / auto (lys mens sola er oppe)
  lv_obj_t *lbl_theme = make_label(cont, FONT_12, CP_TEXT, TXT_THEME);
  lv_obj_align(lbl_theme, LV_ALIGN_TOP_LEFT, 0, 96);
  theme_dd = lv_dropdown_create(cont);
  lv_dropdown_set_options_static(theme_dd, TXT_THEME_OPTIONS);
  lv_dropdown_set_selected(theme_dd, theme_mode);
  lv_obj_set_width(theme_dd, 135);
  lv_obj_set_style_pad_ver(theme_dd, 4, 0);
  lv_obj_set_style_text_font(theme_dd, FONT_12, 0);
  lv_obj_set_style_text_font(lv_dropdown_get_list(theme_dd), FONT_12, 0);
  lv_obj_align(theme_dd, LV_ALIGN_TOP_RIGHT, 0, 90);
  lv_obj_add_event_cb(theme_dd, settings_event_handler, LV_EVENT_VALUE_CHANGED, NULL);

  lv_obj_t *lbl_scheme = make_label(cont, FONT_12, CP_TEXT, TXT_SCHEME);
  lv_obj_align(lbl_scheme, LV_ALIGN_TOP_LEFT, 0, 128);
  scheme_dd = lv_dropdown_create(cont);
  lv_dropdown_set_options_static(scheme_dd, TXT_SCHEME_OPTIONS);
  lv_dropdown_set_selected(scheme_dd, color_scheme);
  lv_obj_set_width(scheme_dd, 135);
  lv_obj_set_style_pad_ver(scheme_dd, 4, 0);
  lv_obj_set_style_text_font(scheme_dd, FONT_12, 0);
  lv_obj_set_style_text_font(lv_dropdown_get_list(scheme_dd), FONT_12, 0);
  lv_obj_align(scheme_dd, LV_ALIGN_TOP_RIGHT, 0, 122);
  lv_obj_add_event_cb(scheme_dd, settings_event_handler, LV_EVENT_VALUE_CHANGED, NULL);

  lv_obj_t *lbl_loc_l = make_label(cont, FONT_12, CP_TEXT, TXT_LOCATION);
  lv_obj_align(lbl_loc_l, LV_ALIGN_TOP_LEFT, 0, 162);
  lbl_loc = make_label(cont, FONT_12, CP_TEXT, location.c_str());
  lv_label_set_long_mode(lbl_loc, LV_LABEL_LONG_DOT);
  lv_obj_set_width(lbl_loc, 170);
  lv_obj_align_to(lbl_loc, lbl_loc_l, LV_ALIGN_OUT_RIGHT_MID, 5, 0);

  // Knapper
  lv_obj_t *btn_loc = make_settings_button(cont, TXT_BTN_LOCATION, 66, change_location_event_cb);
  lv_obj_align(btn_loc, LV_ALIGN_TOP_LEFT, 0, 182);

  lv_obj_t *btn_cal = make_settings_button(cont, TXT_BTN_CALIBRATE, 66, calibrate_event_cb);
  lv_obj_align_to(btn_cal, btn_loc, LV_ALIGN_OUT_RIGHT_MID, 6, 0);

  lv_obj_t *btn_reset = make_settings_button(cont, TXT_BTN_RESET_WIFI, 66, reset_wifi_event_handler);
  lv_obj_set_style_bg_color(btn_reset, lv_palette_main(LV_PALETTE_RED), LV_PART_MAIN | LV_STATE_DEFAULT);
  lv_obj_set_style_bg_color(btn_reset, lv_palette_darken(LV_PALETTE_RED, 1), LV_PART_MAIN | LV_STATE_PRESSED);
  lv_obj_align_to(btn_reset, btn_cal, LV_ALIGN_OUT_RIGHT_MID, 6, 0);

  // Signatur, kreditering av værdata (kreves av MET, CC BY 4.0), versjon og Lukk.
  // Teksten er understreket og kan trykkes på: viser «Om» (Wi-Fi, versjon, siste henting).
  char credits[80];
  snprintf(credits, sizeof(credits), "%s (v%d)\n%s", TXT_MADE_BY, FW_VERSION, TXT_DATA_CREDIT);
  lv_obj_t *lbl_made_by = make_label(cont, FONT_12, CP_SOFT, credits);
  lv_obj_set_style_text_decor(lbl_made_by, LV_TEXT_DECOR_UNDERLINE, 0);
  lv_obj_add_flag(lbl_made_by, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(lbl_made_by, 8);
  lv_obj_add_event_cb(lbl_made_by, about_event_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_align(lbl_made_by, LV_ALIGN_BOTTOM_LEFT, 0, 0);

  btn_close_obj = make_settings_button(cont, TXT_CLOSE, 60, settings_event_handler);
  lv_obj_align(btn_close_obj, LV_ALIGN_BOTTOM_RIGHT, 0, 0);

  // Skjult tastatur for stedssøk (gjenbrukes)
  if (!kb) {
    kb = lv_keyboard_create(lv_scr_act());
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, KB_MAP_LOWER, KB_CTRL);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, KB_MAP_UPPER, KB_CTRL);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_set_style_text_font(kb, FONT_14, LV_PART_ITEMS);  // har æøå, og symbolene via reservefonten
    lv_obj_add_flag(kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(kb, kb_event_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, kb_event_cb, LV_EVENT_CANCEL, NULL);
  }
}

// ---------- Kalibrering av berøring ----------
// Venter på et trykk og returnerer gjennomsnittlig råverdi. false ved tidsavbrudd.
static bool wait_for_raw_touch(int &rx, int &ry, uint32_t timeout_ms) {
  uint32_t start = millis();
  // Vent til skjermen er sluppet
  while (touchscreen.touched()) {
    feed_wdt();
    lv_timer_handler();
    delay(10);
  }
  while (!touchscreen.touched()) {
    if (millis() - start > timeout_ms) return false;
    feed_wdt();
    lv_timer_handler();
    delay(10);
  }
  long sx = 0, sy = 0;
  int n = 0;
  while (touchscreen.touched() && n < 200) {
    TS_Point p = touchscreen.getPoint();
    if (p.z > 200) {
      sx += p.x;
      sy += p.y;
      n++;
    }
    delay(5);
  }
  if (n < 5) return false;
  rx = sx / n;
  ry = sy / n;
  return true;
}

void run_touch_calibration() {
  calibrating = true;

  lv_obj_t *cal_scr = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(cal_scr, lv_color_hex(CP_BG), 0);
  lv_obj_t *help = make_label(cal_scr, FONT_16, CP_TEXT, TXT_CALIBRATE_HELP);
  lv_obj_set_style_text_align(help, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(help);

  lv_obj_t *dot = lv_obj_create(cal_scr);
  lv_obj_set_size(dot, 14, 14);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(dot, lv_palette_main(LV_PALETTE_RED), 0);
  lv_obj_set_style_border_width(dot, 0, 0);
  lv_scr_load(cal_scr);

  const int tx[2] = { 20, SCREEN_WIDTH - 20 };
  const int ty[2] = { 20, SCREEN_HEIGHT - 20 };
  int rx[2], ry[2];
  bool ok = true;
  for (int i = 0; i < 2 && ok; i++) {
    lv_obj_set_pos(dot, tx[i] - 7, ty[i] - 7);
    lv_timer_handler();
    ok = wait_for_raw_touch(rx[i], ry[i], 30000);
  }

  // Regn om fra de to punktene til råverdier for skjermkantene
  if (ok && abs(rx[1] - rx[0]) > 500 && abs(ry[1] - ry[0]) > 500) {
    float kx = (float)(rx[1] - rx[0]) / (tx[1] - tx[0]);
    float ky = (float)(ry[1] - ry[0]) / (ty[1] - ty[0]);
    touch_x0 = lroundf(rx[0] - kx * tx[0]);
    touch_x1 = lroundf(rx[0] + kx * (SCREEN_WIDTH - 1 - tx[0]));
    touch_y0 = lroundf(ry[0] - ky * ty[0]);
    touch_y1 = lroundf(ry[0] + ky * (SCREEN_HEIGHT - 1 - ty[0]));
    prefs.putInt("calX0", touch_x0);
    prefs.putInt("calX1", touch_x1);
    prefs.putInt("calY0", touch_y0);
    prefs.putInt("calY1", touch_y1);
    Serial.printf("Ny kalibrering: x %d..%d, y %d..%d\n", touch_x0, touch_x1, touch_y0, touch_y1);
    lv_label_set_text(help, TXT_CALIBRATE_DONE);
  } else {
    lv_label_set_text(help, TXT_CALIBRATE_ABORTED);
  }
  lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
  lv_obj_center(help);
  flush_wifi_splashscreen(1200);

  lv_scr_load(main_scr);
  lv_obj_del(cal_scr);
  calibrating = false;
}

// ---------- Easter egg: tilfeldig xkcd ----------
// Hold fingeren på værskjermen i 3 sekunder. Stripa hentes fra xkcd.com, og bildetjenesten wsrv.nl
// skalerer den ned til skjermen og gjør den om til JPEG, som ESP32-kjernen kan dekode uten mye minne.
// Trykk én gang for å lese alt-teksten, en gang til for å gå tilbake.

// LVGL sitt TFT_eSPI-objekt (første felt i driverdataene til lv_tft_espi i LVGL 9.2).
// Vi tegner bildet rett på skjermen med samme objekt, så det ikke trengs en stor bildebuffer.
static TFT_eSPI *lvgl_tft() {
  return *(TFT_eSPI **)lv_display_get_driver_data(lv_display_get_default());
}

// Henter info om én stripe (num = 0 gir den nyeste)
static bool xkcd_get_info(int num, int &out_num, String &title, String &alt, String &img) {
  char url[48];
  if (num > 0) snprintf(url, sizeof(url), "https://xkcd.com/%d/info.0.json", num);
  else strlcpy(url, "https://xkcd.com/info.0.json", sizeof(url));

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setUserAgent(APP_USER_AGENT);
  if (!http.begin(client, url)) return false;

  bool ok = false;
  int code = http.GET();
  if (code == HTTP_CODE_OK) {
    JsonDocument filter;
    filter["num"] = true;
    filter["safe_title"] = true;
    filter["alt"] = true;
    filter["img"] = true;
    JsonDocument doc;
    if (!deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter))) {
      out_num = doc["num"] | 0;
      title = (const char *)(doc["safe_title"] | "");
      alt = (const char *)(doc["alt"] | "");
      img = (const char *)(doc["img"] | "");
      ok = out_num > 0;
    }
  } else {
    Serial.printf("xkcd-feil: HTTP %d (%s)\n", code, url);
  }
  http.end();
  return ok;
}

static const char *const WSRV_HOSTS[] = { "https://wsrv.nl/", "https://images.weserv.nl/" };  // samme tjeneste, to adresser

static String xkcd_strip_scheme(const String &img) {
  if (img.startsWith("https://")) return img.substring(8);
  if (img.startsWith("http://")) return img.substring(7);
  return img;
}

// Originalstørrelsen på bildet (ca. 200 byte JSON fra bildetjenesten, uten å laste ned bildet)
static bool xkcd_get_size(const String &img, int &w, int &h) {
  String src = urlencode(xkcd_strip_scheme(img).c_str());
  for (const char *host : WSRV_HOSTS) {
    feed_wdt();
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setUserAgent(APP_USER_AGENT);
    if (!http.begin(client, String(host) + "?url=" + src + "&output=json")) continue;
    bool ok = false;
    int code = http.GET();
    if (code == HTTP_CODE_OK) {
      JsonDocument filter;
      filter["width"] = true;
      filter["height"] = true;
      JsonDocument doc;
      if (!deserializeJson(doc, json_stream(http), DeserializationOption::Filter(filter))) {
        w = doc["width"] | 0;
        h = doc["height"] | 0;
        ok = w > 0 && h > 0;
      }
    } else {
      Serial.printf("Bildetjeneste-feil (størrelse): HTTP %d (%s)\n", code, host);
    }
    http.end();
    if (ok) return true;
  }
  return false;
}

// Laster ned stripa som JPEG skalert til skjermen. Returnerer en malloc-buffer (frigjøres av kalleren).
static uint8_t *xkcd_get_jpg(const String &img, size_t &out_len) {
  String src = xkcd_strip_scheme(img);
  for (const char *host : WSRV_HOSTS) {
    feed_wdt();
    String url = String(host) + "?url=" + urlencode(src.c_str()) + "&w=" + XKCD_IMG_W + "&h=" + XKCD_IMG_H +
                 "&fit=inside&we&bg=white&output=jpg&q=85";
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setUserAgent(APP_USER_AGENT);
    if (!http.begin(client, url)) continue;

    uint8_t *buf = nullptr;
    size_t got = 0;
    int code = http.GET();
    if (code == HTTP_CODE_OK) {
      int size = http.getSize();  // -1 hvis ukjent
      size_t cap = size > 0 ? (size_t)size : XKCD_MAX_JPG;
      // Forbindelsen er allerede åpnet, så bufferen trenger bare plass i én blokk, og det må være
      // minst 40 KB ledig igjen totalt (til LVGL og resten). Å kreve 30 KB ekstra i samme blokk
      // var for strengt: største blokk er ofte rundt 49 KB selv med 150 KB ledig.
      if (cap <= XKCD_MAX_JPG && cap + 4096 < ESP.getMaxAllocHeap() && ESP.getFreeHeap() > cap + 40000)
        buf = (uint8_t *)malloc(cap);
      if (buf) {
        WiFiClient *s = http.getStreamPtr();
        uint32_t last = millis();
        while (got < cap && millis() - last < HTTP_TIMEOUT_MS) {
          feed_wdt();
          int avail = s->available();
          if (avail > 0) {
            int r = s->read(buf + got, min((size_t)avail, cap - got));
            if (r > 0) {
              got += r;
              last = millis();
            }
          } else if (!s->connected()) {
            break;
          } else {
            delay(2);
          }
        }
        if ((size > 0 && got != (size_t)size) || got < 100) {
          Serial.printf("xkcd-bilde ufullstendig: %u av %d byte\n", (unsigned)got, size);
          free(buf);
          buf = nullptr;
        }
      } else {
        Serial.printf("xkcd-bilde for stort (%d byte, ledig blokk %u)\n", size, (unsigned)ESP.getMaxAllocHeap());
      }
    } else {
      Serial.printf("Bildetjeneste-feil: HTTP %d (%s)\n", code, host);
    }
    http.end();
    if (buf) {
      out_len = got;
      return buf;
    }
  }
  return nullptr;
}

struct JpgDraw {
  const uint8_t *data;
  size_t len;
  int x0, y0;  // øverste venstre hjørne på skjermen
};

static size_t jpg_read_cb(void *arg, size_t index, uint8_t *buf, size_t len) {
  JpgDraw *d = (JpgDraw *)arg;
  if (index >= d->len) return 0;
  if (index + len > d->len) len = d->len - index;
  if (buf) memcpy(buf, d->data + index, len);  // buf = NULL betyr «hopp over»
  return len;
}

static bool jpg_write_cb(void *arg, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t *data) {
  JpgDraw *d = (JpgDraw *)arg;
  if (!data) {
    // Kalles uten data ved start (x = y = 0, w/h = bildestørrelsen) og ved slutt: sentrer bildet
    if (x == 0 && y == 0) {
      d->x0 = (XKCD_IMG_W - (int)w) / 2;
      d->y0 = XKCD_TITLE_H + (XKCD_IMG_H - (int)h) / 2;
    }
    return true;
  }
  static uint16_t px[16 * 16];  // én MCU-blokk, maks 16x16
  uint32_t n = (uint32_t)w * h;
  if (n > 16 * 16) return false;
  for (uint32_t i = 0; i < n; i++, data += 3) {  // RGB888 -> RGB565
    px[i] = ((data[0] & 0xF8) << 8) | ((data[1] & 0xFC) << 3) | (data[2] >> 3);
  }
  int sx = d->x0 + x, sy = d->y0 + y;
  if (sx < 0 || sy < 0 || sx + w > SCREEN_WIDTH || sy + h > SCREEN_HEIGHT) return true;  // utenfor skjermen
  TFT_eSPI *tft = lvgl_tft();
  tft->startWrite();
  tft->setAddrWindow(sx, sy, w, h);
  tft->pushColors(px, n, true);
  tft->endWrite();
  return true;
}

// Venter på et trykk (og på at det slippes). false ved tidsavbrudd.
static bool xkcd_wait_tap(uint32_t timeout_ms) {
  while (touchscreen.touched()) {  // slipp forrige trykk først
    feed_wdt();
    delay(10);
  }
  delay(50);
  uint32_t start = millis();
  while (!touchscreen.touched()) {
    if (millis() - start > timeout_ms) return false;
    feed_wdt();
    delay(10);
  }
  while (touchscreen.touched()) {
    feed_wdt();
    delay(10);
  }
  delay(50);  // så slippet ikke blir et nytt trykk på værskjermen
  return true;
}

// Tømmer skjermen og gir den ny bakgrunnsfarge
static void xkcd_clear(lv_obj_t *scr, uint32_t bg) {
  lv_obj_clean(scr);
  lv_obj_set_style_bg_color(scr, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_invalidate(scr);  // bildet er tegnet utenom LVGL, så alt må tegnes på nytt
}

static bool xkcd_has_image(const String &img) {
  String s = img;
  s.toLowerCase();
  return s.endsWith(".png") || s.endsWith(".jpg") || s.endsWith(".jpeg") || s.endsWith(".gif");
}

// Minnelogg før og etter hver visning: «ledig» og «største blokk» bør ligge stabilt over mange visninger
static void xkcd_log_heap(const char *when) {
  Serial.printf("xkcd #%u %s: ledig %u, største blokk %u, laveste siden oppstart %u\n", (unsigned)xkcd_runs, when,
                (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());
}

void run_xkcd() {
  xkcd_showing = true;
  xkcd_runs++;
  xkcd_log_heap("før");
  lv_obj_t *scr = lv_obj_create(NULL);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(scr, 0, 0);
  lv_obj_set_style_border_width(scr, 0, 0);
  xkcd_clear(scr, CP_BG);
  lv_obj_center(make_label(scr, FONT_MONO_14, CP_CYAN, TXT_XKCD_LOADING));
  lv_scr_load(scr);
  lv_refr_now(NULL);

  String title, alt, img;
  int num = 0;
  uint8_t *jpg = nullptr;
  size_t jpg_len = 0;
  // Vent til nettverksoppgaven er ferdig med det den holder på med (maks 20 s)
  bool have_net = false;
  for (uint32_t t0 = millis(); !have_net && millis() - t0 < 20000;) {
    feed_wdt();
    have_net = xSemaphoreTake(net_mutex, pdMS_TO_TICKS(200)) == pdTRUE;
  }
  if (have_net && WiFi.status() == WL_CONNECTED) {
    if (xkcd_latest == 0) xkcd_get_info(0, xkcd_latest, title, alt, img);
    // Finn en stripe som passer på den lille skjermen. Interaktive striper uten vanlig bilde hoppes over.
    float best_scale = 0;
    for (int tries = 0; tries < XKCD_TRIES && best_scale < XKCD_MIN_SCALE && xkcd_latest > 0; tries++) {
      feed_wdt();
      int pick = 1 + (int)(esp_random() % (uint32_t)xkcd_latest);
      if (pick == 404) pick = 405;  // nr. 404 finnes ikke (med vilje)
      String t, a, i;
      int n = 0, w = 0, h = 0;
      if (!xkcd_get_info(pick, n, t, a, i) || !xkcd_has_image(i) || !xkcd_get_size(i, w, h)) continue;
      float scale = fminf((float)XKCD_IMG_W / w, (float)XKCD_IMG_H / h);
      Serial.printf("xkcd %d: %dx%d, skala %.2f%s\n", n, w, h, scale, scale >= XKCD_MIN_SCALE ? " (passer)" : "");
      if (scale > best_scale) {
        best_scale = scale;
        num = n;
        title = t;
        alt = a;
        img = i;
      }
    }
    feed_wdt();
    if (best_scale > 0) jpg = xkcd_get_jpg(img, jpg_len);
  }
  if (have_net) xSemaphoreGive(net_mutex);

  bool shown = false;
  if (jpg) {
    // Hvit bakgrunn som på xkcd.com, tittel øverst, bildet under
    xkcd_clear(scr, 0xffffff);
    char buf[100];
    snprintf(buf, sizeof(buf), "xkcd %d: %s", num, title.c_str());
    lv_obj_t *t = make_label(scr, FONT_14, 0x000000, buf);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_width(t, SCREEN_WIDTH - 8);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 3);
    lv_refr_now(NULL);

    JpgDraw d = { jpg, jpg_len, 0, XKCD_TITLE_H };
    esp_err_t err = esp_jpg_decode(jpg_len, JPG_SCALE_NONE, jpg_read_cb, jpg_write_cb, &d);
    free(jpg);
    shown = (err == ESP_OK);
    if (!shown) Serial.printf("Kunne ikke dekode xkcd-bildet (feil %d)\n", (int)err);
  }

  if (shown) {
    // Trykk: vis alt-teksten. Trykk igjen: tilbake.
    if (xkcd_wait_tap(XKCD_SHOW_MS)) {
      xkcd_clear(scr, 0xffffff);
      char buf[100];
      snprintf(buf, sizeof(buf), "xkcd %d: %s", num, title.c_str());
      lv_obj_t *t = make_label(scr, FONT_16, 0x000000, buf);
      lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
      lv_obj_set_width(t, SCREEN_WIDTH - 16);
      lv_obj_align(t, LV_ALIGN_TOP_LEFT, 8, 8);
      lv_obj_update_layout(t);

      lv_obj_t *a = make_label(scr, alt.length() > 350 ? FONT_12 : FONT_14, 0x22324a, alt.c_str());
      lv_label_set_long_mode(a, LV_LABEL_LONG_DOT);
      lv_obj_set_width(a, SCREEN_WIDTH - 16);
      lv_obj_set_height(a, SCREEN_HEIGHT - 30 - 16 - lv_obj_get_height(t));
      lv_obj_align_to(a, t, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 10);

      lv_obj_t *back = make_label(scr, FONT_12, 0x5b6a80, TXT_XKCD_BACK);
      lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -6);
      lv_refr_now(NULL);
      xkcd_wait_tap(XKCD_SHOW_MS);
    }
  } else {
    xkcd_clear(scr, CP_BG);
    lv_obj_t *m = make_label(scr, FONT_16, CP_TEXT, TXT_XKCD_FAILED);
    lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(m);
    lv_refr_now(NULL);
    xkcd_wait_tap(5000);
  }

  lv_scr_load(main_scr);
  lv_obj_del(scr);
  lv_indev_reset(NULL, NULL);  // trykkene under visningen skal ikke gi klikk på værskjermen
  // Om natten: gi 15 nye sekunder med lys etter stripa. Ellers slukker skjermen med en gang man kommer
  // tilbake, fordi nedtellingen ble utløst mens stripa ble vist.
  if (temp_screen_wakeup_timer) lv_timer_reset(temp_screen_wakeup_timer);
  xkcd_showing = false;
  xkcd_log_heap("etter");
}

// ---------- Utviklerverktøy (bare i testbygg) ----------
// Kompileres bare med -DDEV_TOOLS (se verktoy/skjermbilde.py), aldri i releasene. Kommandoer over seriell:
//   S            skjermbilde: hele skjermen sendes som rå RGB565 («SKJERM x y b h» + data, så «SKJERM SLUTT»)
//   T x y        trykk på (x, y) i 120 ms           L x y        langt trykk (1 s)
//   P lat lon navn   bytt sted                     M n          modus 0 mørk / 1 lys / 2 auto
//   C n          fargetema (indeks i SCHEMES)       N / n        vis / skjul nattklokka
//   A n          falskt farevarsel nivå n (0 = fjern)   O        sjekk OTA nå   B   OTA med sertifikatlista
//   H            minnestatus
//   X            test av tilbakerulling: kopier programmet til den andre plassen og start den som «ny versjon»
//   K            krasj med vilje (for å teste at en ny versjon på prøve rulles tilbake)
#ifdef DEV_TOOLS
static void dev_fake_update() {
  const esp_partition_t *run = esp_ota_get_running_partition();
  const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
  esp_ota_handle_t h;
  if (!run || !next || esp_ota_begin(next, OTA_SIZE_UNKNOWN, &h) != ESP_OK) {
    Serial.println("X: kunne ikke starte");
    return;
  }
  static uint8_t buf[4096];
  for (uint32_t off = 0; off < run->size; off += sizeof(buf)) {
    feed_wdt();
    esp_partition_read(run, off, buf, sizeof(buf));
    if (esp_ota_write(h, buf, sizeof(buf)) != ESP_OK) {
      Serial.println("X: skrivefeil");
      return;
    }
  }
  if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(next) != ESP_OK) {
    Serial.println("X: kunne ikke fullføre");
    return;
  }
  prefs.putInt("otaTry", FW_VERSION);
  Serial.printf("X: kopiert %s -> %s, starter på nytt\n", run->label, next->label);
  quiet_restart("test av tilbakerulling");
}

static lv_display_flush_cb_t dev_orig_flush = nullptr;
static volatile bool dev_capturing = false;
static int dev_tx = 0, dev_ty = 0;
static uint32_t dev_touch_until = 0;

static void dev_flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  if (dev_capturing) {
    uint32_t w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    Serial.printf("\nSKJERM %d %d %u %u\n", (int)a->x1, (int)a->y1, (unsigned)w, (unsigned)h);
    Serial.write(px, w * h * 2);
  }
  dev_orig_flush(d, a, px);
}

static void dev_install(lv_display_t *disp) {
  dev_orig_flush = disp->flush_cb;
  lv_display_set_flush_cb(disp, dev_flush);
}

static bool dev_touch_read(lv_indev_data_t *data) {
  if ((int32_t)(millis() - dev_touch_until) >= 0) return false;
  data->state = LV_INDEV_STATE_PRESSED;
  data->point.x = dev_tx;
  data->point.y = dev_ty;
  return true;
}

static void dev_screenshot() {
  // Nettverksoppgaven skal ikke skrive til seriellporten midt i bildet
  while (xSemaphoreTake(net_mutex, pdMS_TO_TICKS(200)) != pdTRUE) feed_wdt();
  Serial.flush();
  dev_capturing = true;
  lv_obj_invalidate(lv_screen_active());
  lv_obj_invalidate(lv_layer_top());
  lv_refr_now(NULL);
  dev_capturing = false;
  Serial.print("\nSKJERM SLUTT\n");
  Serial.flush();
  xSemaphoreGive(net_mutex);
}

static void dev_poll() {
  static char line[96];
  static int len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (len < (int)sizeof(line) - 1) line[len++] = c;
      continue;
    }
    if (!len) continue;
    line[len] = 0;
    len = 0;
    char cmd = line[0];
    const char *arg = line + 1;
    while (*arg == ' ') arg++;
    switch (cmd) {
      case 'S': dev_screenshot(); break;
      case 'T': case 'L':
        if (sscanf(arg, "%d %d", &dev_tx, &dev_ty) == 2) dev_touch_until = millis() + (cmd == 'L' ? 1000 : 120);
        break;
      case 'P': {
        double la, lo;
        int n = 0;
        if (sscanf(arg, "%lf %lf %n", &la, &lo, &n) >= 2 && n > 0) apply_location(arg + n, la, lo);
        break;
      }
      case 'M': theme_mode = atoi(arg) % 3; save_prefs(); update_theme(); break;
      case 'C': color_scheme = atoi(arg) % SCHEME_COUNT; save_prefs(); update_theme(); break;
      case 'N': show_night_clock(true); break;
      case 'n': show_night_clock(false); break;
      case 'A': {
        int lv = atoi(arg) & 3;
        alert = {};
        if (lv) {
          alert.level = lv;
          strlcpy(alert.name, "Kraftige vindkast", sizeof(alert.name));
          alert.start = time(nullptr) - 60;
          alert.end = time(nullptr) + 3600;
        }
        render_alert();
        break;
      }
      case 'O': ota_force_bundle = false; request_ota(); break;
      case 'B': ota_force_bundle = true; request_ota(); break;
      case 'X': dev_fake_update(); break;
      case 'K': Serial.println("K: krasjer med vilje"); Serial.flush(); abort(); break;
      case 'H':
        Serial.printf("Minne: ledig %u, største blokk %u, laveste %u\n", (unsigned)ESP.getFreeHeap(),
                      (unsigned)ESP.getMaxAllocHeap(), (unsigned)ESP.getMinFreeHeap());
        break;
    }
    Serial.printf("OK %c\n", cmd);
  }
}
#endif
