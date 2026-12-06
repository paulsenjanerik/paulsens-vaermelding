#!/usr/bin/env python3
"""Lager ota_sertifikater.h: rotsertifikatene enhetene stoler på ved oppdatering fra GitHub.

github.com bruker i dag Sectigo/USERTrust, nedlastingene (release-assets.githubusercontent.com)
bruker Let's Encrypt (ISRG). Flere vanlige røtter er tatt med i tilfelle GitHub bytter leverandør.

Bruk: python lag_ota_sertifikater.py [sti til ca-bundle.crt]
Standard er bundlen som følger med Git for Windows.
"""
import re
import sys

ROOTS = [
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
certs = dict(re.findall(r"^# (.+?)\n(-----BEGIN CERTIFICATE-----\n.+?-----END CERTIFICATE-----)", text, re.S | re.M))

out = [
    "// Generert av lag_ota_sertifikater.py – ikke rediger for hånd.",
    "// Rotsertifikater for oppdatering over nett fra GitHub.",
    "#pragma once",
    "",
    "static const char OTA_ROOT_CAS[] =",
]
for name in ROOTS:
    if name not in certs:
        sys.exit(f"Fant ikke {name} i {bundle}")
    out.append(f"  // {name}")
    for line in certs[name].splitlines():
        out.append(f'  "{line}\\n"')
out[-1] += ";"
open("ota_sertifikater.h", "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
print(f"Skrev ota_sertifikater.h med {len(ROOTS)} rotsertifikater")
