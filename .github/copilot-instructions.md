# Instruksjoner for AI-assistenter: Været (repo: paulsens-vaermelding)

Værstasjon for ESP32 «Cheap Yellow Display» (CYD, 240x320 ILI9341 + XPT2046-berøring), gitt bort som julegave.
Enhetene står hos andre uten vedlikehold. **Robusthet og enkelhet går foran nye funksjoner.**
Brukeren (Jan Erik) skriver norsk; svar på norsk.

Les først:
- `docs/ARKITEKTUR.md`: hvordan programmet er bygd opp, pref-nøkler, OTA-flyt og **feller vi har gått i**
- `docs/VEDLIKEHOLD.md`: bygg, publisering, flashing, tilbakerulling, eksterne tjenester
- `docs/QA-RAPPORT.md`: siste gjennomgang og kjente begrensninger

## Regler
- **Kun norsk** på skjermen. Alle tekster i `tekster.h`. Fontene har bare ASCII, Latin-1 og tankestrek.
- Strømpriser er fjernet med vilje. «Laget av Jan Erik» står i innstillingene.
- MET krever User-Agent med kontaktinfo (`MET_USER_AGENT`) og kreditering.
- Bare hovedløkka kaller `lv_*`. Nettverk skjer i `net_task`.
- Ikke endre `OTA_BASE_URL`, repo-navnet, release-filnavnene eller partisjonsoppsettet (`min_spiffs`).
- Endrer du betydningen av en lagret innstilling, bytt nøkkelnavn.

## Arbeidsmåte
- Øk `FW_VERSION` og skriv i `CHANGELOG.md` før publisering. Gå aldri ned i nummer.
- Kompiler etter hver endring. Test med kabel (`.\last_opp.ps1 COMx`) og les serielloggen (115200, DTR/RTS av)
  **før** `.\publiser.ps1`: en feil når alle enhetene (tilbakerullingen fanger bare krasj og manglende nett).
- Skjermbilder og simulerte trykk: testbygg med `-DDEV_TOOLS` + `verktoy/skjermbilde.py` (se VEDLIKEHOLD).
  Last opp vanlig bygg etterpå. Releasene bygges alltid uten `DEV_TOOLS`.
- Flash: ca. 1,62 MB av 1,9 MB. RAM: ca. 150 KB ledig, TLS tar 40–50 KB per forbindelse.
- Commit og push bare når eieren ber om det. Commits bruker noreply-adressen (git config i repoet).
