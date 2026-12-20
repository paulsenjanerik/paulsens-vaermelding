# Endringslogg

Versjonsnummeret er `FW_VERSION` i `paulsens_vaermelding.ino` og taggen på GitHub (`vN`).

## v13 – 20.12.2026
- Nytt, generisk navn: **Været** (Wi-Fi-oppsettet heter «Vaeret», enheten heter `vaeret` i ruteren).
  Repoet og oppdateringsadressen er uendret.

## v12 – 20.12.2026 (leveringsversjon)
- **Sikkerhetsnett for oppdateringer:** en ny versjon er på prøve til den har nådd GitHub. Krasjer den eller
  starter den på nytt før det, går enheten automatisk tilbake til forrige versjon, og den mislykkede versjonen
  prøves ikke igjen før om en uke.
- **OTA i mange år:** faller de faste rotsertifikatene ut, brukes hele Mozilla-lista (150 røtter) som reserve.
- Boot-sjekken etter oppdateringer venter ikke lenger enn 10 min på værdata.
- Innstillinger (og Om-/Nullstill-boksene) lukkes etter 3 minutter uten trykk, så de ikke blokkerer
  omstart etter oppdatering eller den nattlige omstarten.
- Norsk tastatur i stedssøket (æ, ø, å).
- Ny lys Gruvbox-palett tilpasset skjermen (sterkere farger, rolig boks).
- xkcd: mindre streng minnesjekk, så tegneserien vises.
- Release får også `paulsens_vaermelding_komplett.bin` (hele flashminnet) for nye/ødelagte enheter.
- Nye skript: `flash_alle.ps1`, `oppsett/installer.ps1`; testverktøy for skjermbilder (`verktoy/skjermbilde.py`).
- Ny dokumentasjon i `docs/`.

## v11 – 18.12.2026
- Nattklokke er standard om natten (svak klokke og temperatur i stedet for svart skjerm).

## v10 – 18.12.2026
- Gruvbox er standard fargetema. Kortere overskrift på timevarselet.

## v9 – 18.12.2026
- Farevarsler fra MET, infolinje (vind, sol, UV, regn fra radar, glatt føre), nattklokke, Om-side.
- Strømpris fjernet. Programmet 140 KB mindre (ubrukt reservefont fjernet).

## v8 – 08.12.2026
- Gruvbox som standardtema.

## v7 – 08.12.2026
- Penere layout: symmetri, mer luft, bedre kontrast i lyse temaer.

## v6 – 07.12.2026
- Strømpriser (fjernet igjen i v9).

## v5 – 06.12.2026
- Sjekker etter oppdatering hver 3. time.

## v4 – 06.12.2026
- Kompaktere innstillingsskjerm.

## v3 – 06.12.2026
- Fargetemaer, penere hovedskjerm og innstillinger.

## v2 – 06.12.2026
- Test av oppdatering over nett.

## v1 – 06.12.2026
- Oppdatering over nett fra GitHub Releases. Bakgrunnshenting i egen oppgave, vakthund og daglig omstart.
- Vind, temperaturfarger, nattdimming, kreditering av MET, enklere Wi-Fi-oppsett.
