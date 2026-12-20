# Setter opp byggemiljøet på en ny PC: riktig ESP32-kjerne, riktige bibliotekversjoner og oppsettfilene
# som må ligge inne i bibliotekene. Kjør én gang:  .\oppsett\installer.ps1
#
# Versjonene er låst med vilje. Nyere ESP32-kjerne (3.x) og LVGL (9.3+) er IKKE testet.
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
. "$root\verktoy\felles.ps1"

& $Cli config init --overwrite *> $null
& $Cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
& $Cli core update-index
& $Cli core install esp32:esp32@2.0.17
foreach ($lib in @("lvgl@9.2.2", "TFT_eSPI@2.5.43", "XPT2046_Touchscreen@1.4", "WiFiManager@2.0.17", "ArduinoJson@7.4.1")) {
  & $Cli lib install $lib
  if ($LASTEXITCODE -ne 0) { throw "Kunne ikke installere $lib" }
}

# Bibliotekmappa (vanligvis Dokumenter\Arduino\libraries)
$userDir = (& $Cli config get directories.user).Trim()
$libs = Join-Path $userDir "libraries"
Copy-Item "$PSScriptRoot\lv_conf.h"              "$libs\lvgl\src\lv_conf.h" -Force
Copy-Item "$PSScriptRoot\TFT_eSPI_User_Setup.h"  "$libs\TFT_eSPI\User_Setup.h" -Force
Copy-Item "$PSScriptRoot\wm_strings_no.h"        "$libs\WiFiManager\wm_strings_no.h" -Force
Write-Host "Ferdig. Test med:  .\last_opp.ps1 COM5"
