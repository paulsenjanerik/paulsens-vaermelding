#!/usr/bin/env python3
"""Lager sertifikatfilene enhetene bruker når de henter oppdateringer fra GitHub.

1. ota_sertifikater.h  – noen få faste rotsertifikater (PEM). Brukes først.
   github.com bruker i dag Sectigo/USERTrust, nedlastingene (release-assets.githubusercontent.com)
   bruker Let's Encrypt (ISRG). Flere vanlige røtter er tatt med i tilfelle GitHub bytter leverandør.
2. ota_rotbundle.h     – hele Mozilla-lista over rotsertifikater i ESP-IDF sitt «crt bundle»-format.
   Brukes bare hvis de faste røttene ikke virker. Da fortsetter OTA å virke selv om GitHub skulle
   bytte til en helt annen sertifikatleverandør i årene som kommer.

Kjør på nytt av og til (f.eks. én gang i året) og publiser en ny versjon, så enhetene får fersk liste.

Bruk:  python verktoy/lag_ota_sertifikater.py [sti til ca-bundle.crt]
Standard er bundlen som følger med Git for Windows (Mozilla sin liste).
Krever:  pip install cryptography
"""
import re
import struct
import sys
from pathlib import Path

from cryptography import x509
from cryptography.hazmat.primitives import serialization

ROOT = Path(__file__).resolve().parent.parent  # prosjektmappa

FIXED_ROOTS = [
    "USERTrust ECC Certification Authority",
    "USERTrust RSA Certification Authority",
    "Sectigo Public Server Authentication Root E46",
    "Sectigo Public Server Authentication Root R46",
    "ISRG Root X1",
    "ISRG Root X2",
    "DigiCert Global Root CA",
    "DigiCert Global Root G2",
]

bundle = sys.argv[1] if len(sys.argv) > 1 else "C:/Program Files/Git/mingw64/etc/ssl/certs/ca-bundle.crt"
text = open(bundle, encoding="utf-8").read()
# Bundlen har formatet «# Navn» etterfulgt av PEM-blokken
named = dict(re.findall(r"^# (.+?)\n(-----BEGIN CERTIFICATE-----\n.+?-----END CERTIFICATE-----)", text, re.S | re.M))
all_pem = re.findall(r"-----BEGIN CERTIFICATE-----\n.+?-----END CERTIFICATE-----", text, re.S)

# --- 1. Faste røtter ---
out = [
    "// Generert av verktoy/lag_ota_sertifikater.py – ikke rediger for hånd.",
    "// Faste rotsertifikater for oppdatering over nett fra GitHub (prøves først).",
    "#pragma once",
    "",
    "static const char OTA_ROOT_CAS[] =",
]
for name in FIXED_ROOTS:
    if name not in named:
        sys.exit(f"Fant ikke {name} i {bundle}")
    out.append(f"  // {name}")
    for line in named[name].splitlines():
        out.append(f'  "{line}\\n"')
out[-1] += ";"
(ROOT / "ota_sertifikater.h").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")

# --- 2. Hele lista i ESP-IDF-format ---
# Format (som esp-idf/components/mbedtls/esp_crt_bundle/gen_crt_bundle.py):
#   u16 antall, så for hvert sertifikat: u16 navnelengde, u16 nøkkellengde, subject (DER), offentlig nøkkel (DER)
#   sortert på subject, fordi enheten slår opp med binærsøk.
entries = {}
for pem in all_pem:
    cert = x509.load_pem_x509_certificate(pem.encode())
    name = cert.subject.public_bytes()
    key = cert.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    entries[name] = key  # duplikater (samme subject) slås sammen
blob = bytearray(struct.pack(">H", len(entries)))
for name in sorted(entries):
    key = entries[name]
    blob += struct.pack(">HH", len(name), len(key)) + name + key

lines = [
    "// Generert av verktoy/lag_ota_sertifikater.py – ikke rediger for hånd.",
    f"// Mozilla-lista over rotsertifikater ({len(entries)} stk.), ESP-IDF crt bundle-format.",
    "// Reserve for OTA hvis de faste røttene i ota_sertifikater.h ikke lenger virker.",
    "#pragma once",
    "#include <stdint.h>",
    "",
    "static const uint8_t OTA_ROOT_BUNDLE[] = {",
]
for i in range(0, len(blob), 20):
    lines.append("  " + ", ".join(f"0x{b:02x}" for b in blob[i:i + 20]) + ",")
lines.append("};")
(ROOT / "ota_rotbundle.h").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

print(f"Skrev ota_sertifikater.h ({len(FIXED_ROOTS)} faste røtter) og ota_rotbundle.h "
      f"({len(entries)} røtter, {len(blob)} byte)")
