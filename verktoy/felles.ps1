# Felles innstillinger og funksjoner for skriptene (publiser.ps1, last_opp.ps1, flash_alle.ps1).
# Brukes med:  . "$PSScriptRoot\verktoy\felles.ps1"

$Cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
if (-not (Test-Path $Cli)) {
  $found = Get-Command arduino-cli -ErrorAction SilentlyContinue
  if ($found) { $Cli = $found.Source } else { throw "Fant ikke arduino-cli. Installer Arduino IDE 2 eller arduino-cli." }
}
# Minimal SPIFFS: to programplasser à 1,9 MB, som trengs for oppdatering over nett. Ikke bytt.
$Fqbn = "esp32:esp32:esp32:PartitionScheme=min_spiffs"
$MaxAppSize = 1966080
$CoreDir = "$env:LOCALAPPDATA\Arduino15\packages\esp32\hardware\esp32\2.0.17"

function Get-Esptool {
  $e = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools\esptool_py" -Recurse -Filter esptool.exe -ErrorAction SilentlyContinue |
    Select-Object -First 1
  if (-not $e) { throw "Fant ikke esptool.exe (installer ESP32-kjernen 2.0.17, se oppsett/installer.ps1)" }
  return $e.FullName
}

function Build-Firmware([string]$BuildPath = "build", [string]$ExtraFlags = "") {
  $cliArgs = @("compile", "--fqbn", $Fqbn, "--build-path", $BuildPath)
  if ($ExtraFlags) { $cliArgs += @("--build-property", "compiler.cpp.extra_flags=$ExtraFlags") }
  $cliArgs += "."
  & $Cli @cliArgs
  if ($LASTEXITCODE -ne 0) { throw "Kompileringen feilet" }
}

# Hele flashminnet i én fil fra adresse 0: oppstartslaster, partisjonstabell, OTA-data og program.
# Områdene imellom (bl.a. lagrede innstillinger og Wi-Fi) fylles med tomt minne, så enheten blir som ny.
function New-MergedImage([string]$BuildPath, [string]$Out) {
  $esptool = Get-Esptool
  & $esptool --chip esp32 merge_bin -o $Out --flash_mode keep --flash_freq keep --flash_size 4MB `
    0x1000 "$BuildPath\paulsens_vaermelding.ino.bootloader.bin" `
    0x8000 "$BuildPath\paulsens_vaermelding.ino.partitions.bin" `
    0xe000 "$CoreDir\tools\partitions\boot_app0.bin" `
    0x10000 "$BuildPath\paulsens_vaermelding.ino.bin" | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "Kunne ikke lage komplett flash-fil" }
}

# USB-seriellporter som ser ut som en CYD (CH340 eller CP210x)
function Get-CydPorts {
  Get-CimInstance Win32_PnPEntity |
    Where-Object { $_.Name -match '\((COM\d+)\)' -and $_.Name -match 'CH340|CH9102|CP210' } |
    ForEach-Object { [regex]::Match($_.Name, 'COM\d+').Value }
}
