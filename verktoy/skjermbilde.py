#!/usr/bin/env python3
"""Tar skjermbilder fra en værstasjon over USB og kan styre den med simulerte trykk.

Krever et testbygg med utviklerverktøyene (aldri i releasene):
  arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=min_spiffs --build-path build_dev ^
      --build-property "compiler.cpp.extra_flags=-DDEV_TOOLS" -u -p COM5 .

Bruk:
  python verktoy/skjermbilde.py COM5 "S docs/skjermbilder/hoved.png"
  python verktoy/skjermbilde.py COM5 "M1; vent 2; S lys.png; T 120 250; vent 1; S timer.png"

Steg (skilt med semikolon):
  S fil.png      ta skjermbilde          vent n      vent n sekunder
  alt annet      sendes som kommando (se «Utviklerverktøy» nederst i paulsens_vaermelding.ino),
                 f.eks. «T x y» (trykk), «M 1» (lys modus), «C 0» (Gruvbox), «N» (nattklokke), «P lat lon navn».
Krever:  pip install pyserial pillow
"""
import sys
import time

import serial
from PIL import Image

W, H = 240, 320


def open_port(name):
    # DTR/RTS av før porten åpnes, ellers starter ESP32 på nytt
    s = serial.Serial()
    s.port = name
    s.baudrate = 115200
    s.timeout = 30
    s.dtr = False
    s.rts = False
    s.open()
    time.sleep(0.3)
    s.reset_input_buffer()
    return s


def command(s, cmd):
    s.write((cmd + "\n").encode("utf-8"))
    s.flush()
    deadline = time.time() + 30
    while time.time() < deadline:
        line = s.readline().decode("utf-8", "replace").strip()
        if line == f"OK {cmd[0]}":
            return
    raise RuntimeError(f"Ingen svar på «{cmd}»")


def screenshot(s, path):
    img = Image.new("RGB", (W, H))
    s.reset_input_buffer()
    s.write(b"S\n")
    s.flush()
    got = 0
    while True:
        line = s.readline().decode("latin-1", "replace").strip()
        if not line and s.in_waiting == 0:
            raise RuntimeError("Tidsavbrudd under skjermbildet")
        if line == "SKJERM SLUTT":
            break
        if not line.startswith("SKJERM "):
            continue  # vanlig logg
        x, y, w, h = map(int, line.split()[1:5])
        data = s.read(w * h * 2)
        if len(data) != w * h * 2:
            raise RuntimeError("Ufullstendig skjermbilde")
        for i in range(w * h):
            v = data[2 * i] | (data[2 * i + 1] << 8)  # RGB565, lite-endian
            r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
            img.putpixel((x + i % w, y + i // w), (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2))
        got += w * h
    if got < W * H:
        raise RuntimeError(f"Bare {got} av {W * H} piksler mottatt")
    img.save(path)
    print(f"Lagret {path}")


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    s = open_port(sys.argv[1])
    for step in [p.strip() for p in sys.argv[2].split(";") if p.strip()]:
        if step.startswith("S "):
            screenshot(s, step[2:].strip())
        elif step.startswith("vent "):
            time.sleep(float(step[5:]))
        else:
            command(s, step)
    s.close()


if __name__ == "__main__":
    main()
