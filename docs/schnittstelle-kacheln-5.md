# Schnittstelle Kacheln, Stufe 5: Werte-Kachel `werte`

Verbindlicher Vertrag zwischen Modul (`ESP32P4Display/module.php`), Editor (`ESP32P4Display/editor/*`) und Firmware (`firmware/main/*`). Grundsatz: **Symcon rechnet und formatiert, das Display zeigt.**

## 1. Typ

| Typ | Vorlage im Editor | Größe Standard | erlaubt |
|---|---|---|---|
| `werte` | „Anzeige Werte“ (Untertitel „bis 4 Werte mit Namen“) | 2×1 | jede (1×1 bis 8×8) |

Vorlagen-Reihenfolge: direkt hinter „Anzeige mit Zuständen“. Symbol in der Vorlagenliste: `list`.

## 2. `optionen.werte`

```json
"werte": {"reihen": [
  {"variable": 12345, "name": "Wohnzimmer", "symbol": "temperature-half", "farbe": -1},
  {"variable": 0, "name": "", "symbol": "", "farbe": -1},
  {"variable": 0, "name": "", "symbol": "", "farbe": -1},
  {"variable": 0, "name": "", "symbol": "", "farbe": -1}]}
```
- Immer genau 4 Einträge im Editor; **belegt = `variable` > 0 und Variable existiert**. Unbelegte Reihen werden weder ans Display gemeldet noch angezeigt (auch nicht in der Vorschau). Sind alle unbelegt: Kachel zeigt nur den Kacheltext und „Keine Werte“ (Editor-Warnung „Kachel N: keine Variable zugeordnet“).
- `name`: leer → Name der Variable (`IPS_GetName`).
- `symbol`: optional (FontAwesome-Name wie bei anderen Kacheln), leer = kein Symbol.
- `farbe`: Textfarbe des Werts, -1 = Standard (weiß).
- Kacheltext (`text`) = Überschrift, optional; leer = keine Überschrift.
- Zustandsregeln, Trend, Skript gibt es für `werte` nicht (Editor blendet diese Felder aus).

## 3. `config` je Kachel

```json
"werte": {"r": [{"n": "Wohnzimmer", "s": "temperature-half", "f": -1}, {"n": "Bad", "s": "", "f": -1}]}
```
Nur belegte Reihen, in Editor-Reihenfolge. Index in `r` = Index im Paket.

## 4. MQTT `<topic>/werte/<id>` (Symcon → Display, retained)

```json
{"w": ["21,5 °C", "48 %"]}
```
- Formatierter Text je belegter Reihe (`formatiert($vid)` = GetValueFormatted ohne Warnungen), gleiche Reihenfolge wie `config.werte.r`.
- Senden bei `VM_UPDATE` einer der Variablen (alle bisherigen Mechanismen für Variablenregistrierung nutzen; eine Variable kann in mehreren Kacheln/Reihen vorkommen), beim Senden der config und bei „Alles senden“. Nur wenn sich das Paket geändert hat (Buffer-Vergleich).

## 5. Firmware

Kein eigenes Modul nötig; in `ui.c` als eigener Typ `KT_WERTE` (wie `KT_KALENDER`/`KT_ANZEIGE` aufbauen, kein Tippen).
- mqtt_anbindung.c: `werte/<id>` → `ui_werte_setzen(id, paket)` (ui.c, Muster `ui_diagramm_setzen`, JSON außerhalb der Sperre lesen).
- Layout nach Anzahl n (1–4) belegter Reihen und Kachelgröße:
  - Überschrift (Kacheltext) oben klein wie bei anderen Kacheln, falls gesetzt.
  - **Kachel breiter als hoch (z. B. 2×1) und n ≥ 3**: 2 Spalten × 2 Zeilen; sonst untereinander.
  - Je Reihe: Name (klein, 70 % Deckkraft, mit Symbol davor, falls gesetzt) und darunter oder rechts daneben der Wert (groß). Bei 1×1 untereinander: Name links, Wert rechtsbündig in derselben Zeile.
  - Schriftgrößen aus den vorhandenen Stufen so wählen, dass alles ohne Rollen passt; zu lange Texte mit „…“ kürzen.
- Statisch (keine Timer, keine Eigenzeichnung) – beim Wischen billig.
- Kein Wert empfangen: „–“.

## 6. Editor

- Abschnitt „Werte“ mit 4 Zeilen: Variable (Auswahl wie bei Diagramm-Reihen, aus der Bibliothek/Drag & Drop), Name (Platzhalter = Variablenname), Symbol (Auswahl wie bei anderen Kacheln, optional), Farbe (optional). Knopf „×“ leert eine Zeile.
- Vorschau zeigt nur belegte Reihen mit echten Werten aus `laden`/`werte` (formatierter Text wie bei anderen Kacheln), ohne Variable Beispieltext „21,5 °C“.
- Ziehen einer Variable aus der Bibliothek auf eine Werte-Kachel füllt die erste freie Reihe.

## 7. Testserver

`firmware/werkzeuge/editor_testserver.py`: Typ `werte` mitprüfen/speichern; eine Beispielkachel mit 3 Werten auf der ersten Seite.
