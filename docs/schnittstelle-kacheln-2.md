# Schnittstelle Etappe „Kacheln 2“: freie Kacheln, Zustände, Trend, Kategorien, Energie, Kalender

Stand 8.12.2026 · **verbindlich** für Modul (`ESP32P4Display/module.php`), Editor (`ESP32P4Display/editor/*`),
Kalender-Modul (`Kalender/*`) und Firmware (`firmware/main/*`). Ergänzt [editor-schnittstelle.md](editor-schnittstelle.md)
und [energie-kacheln.md](energie-kacheln.md) (dort Abschnitte 2.2 und 3.1 = Energie-Formate, gelten unverändert, soweit hier nichts anderes steht).

Grundsatz: **Symcon rechnet, das Display zeigt.** Zustandsregeln, Archivabfragen, Kalender-Wiederholungen und
Energie-Summen wertet das Modul aus; die Firmware bekommt fertige Texte, Farben, Symbole und Zahlenreihen.
Unbekannte Felder werden überall ignoriert (`v` bleibt 1).

## 1. Neue Kacheltypen

| `typ` | Zweck | Variable nötig | Bedienung am Display |
|---|---|---|---|
| `frei` | freie Kachel: Text, 2. Zeile, Symbol, Farbe frei; optional Variable (für Wert/Zustände/Trend) und Skript | nein | Tippen startet `skript` (falls gesetzt), sonst nichts |
| `energie` | Energiefluss (Kreise, laufende Punkte), Modus `leistung` / `tag` | nein (Quellen in `optionen.energie`) | Tippen wechselt Modus, wenn `umschalten` |
| `balken` | Stundenbalken des Tages (Strom gestapelt oder einfach Gas/Wasser/beliebig) | nein (Quellen in `optionen.energie`) | – |
| `kalender` | Termine aus einer Kalender-Instanz | nein (`optionen.kalender.instanz`) | – (Detailkarte später) |

Bestehende Typen bleiben: `schalter`, `taster`, `dimmer`, `anzeige`. Mindestgrößen: `energie` 2 × 2, `balken` 2 × 1,
`kalender` 1 × 1. Der Editor warnt bei Unterschreitung (speichern bleibt erlaubt).

## 2. Feld `optionen` (für alle Kacheltypen)

Im Editor-Datenformat bekommt jede Kachel das optionale Objekt `optionen` (fehlt = `{}`).
Im Symcon-Modul neue Spalte **`Optionen`** (String, JSON-Text des Objekts, Standard `""`) in der Listen-Eigenschaft `Kacheln`;
in der Konsolen-Tabelle schmal mit Hinweis „im Editor bearbeiten“. Fehlende Spalte in alten Konfigurationen = leer.

```json
"optionen": {
  "zeile2": "Erdgeschoss",
  "zustaende": [
    {"op": ">=", "wert": "25", "text": "warm",  "farbe": 15158332, "symbol": "temperature-full"},
    {"op": "<",  "wert": "18", "text": "kalt",  "farbe": 3447003,  "symbol": "temperature-low"},
    {"op": "*",  "wert": "",   "text": "",      "farbe": -1,       "symbol": ""}
  ],
  "trend": {"stunden": 24},
  "energie":  { "…": "Block wie energie-kacheln.md 3.1 (modus, umschalten, schwelle_w, quellen, ansicht)" },
  "kalender": {"instanz": 23456, "tage": 7, "max": 6}
}
```

### 2.1 `zeile2`
Freier Text (max. 47 Zeichen) unter der Beschriftung. Für alle Typen; vor allem für `frei`.

### 2.2 `zustaende` (bedingte Darstellung)
Liste von Regeln, **erste passende gilt**, höchstens 8. Auswertung gegen den Rohwert der Kachel-Variable.

| `op` | Bedeutung |
|---|---|
| `=` `!=` | Gleichheit; bei Bool `"true"`/`"false"`/`"1"`/`"0"`; bei String Textvergleich (Groß/klein egal) |
| `<` `<=` `>` `>=` | numerisch (`wert` mit Komma oder Punkt) |
| `*` | immer (Rückfall, gehört ans Ende) |

Ergebnisfelder (leer bzw. `-1` = nicht ändern):
- `text` ersetzt den angezeigten Zustandstext (Platzhalter `{wert}` = formatierter Wert, z. B. `"{wert} – warm"`),
- `farbe` (`0xRRGGBB`) ersetzt die Kachelfarbe,
- `symbol` (Font-Awesome-Name) ersetzt das Symbol.

Das **Modul** wertet aus und schickt das Ergebnis im Wert-Paket (Abschnitt 4.1). Der **Editor** wertet mit derselben Logik für die Vorschau aus.

### 2.3 `trend` (Inline-Trend wie in Symcon-Kacheln)
`stunden` ∈ `0` (aus), `1`, `6`, `24`, `168`. Nur wenn eine Variable zugeordnet ist (Zahl oder Bool) und sie archiviert wird.
Darstellung: dünne Linie mit leichter Füllung im unteren Drittel der Kachel, hinter dem Wert; Farbe = Textfarbe mit 60 % Deckkraft.

Punkte: **48 Werte** gleichmäßig über den Zeitraum (Mittelwerte je Intervall; leere Intervalle = letzter bekannter Wert),
normiert auf **0–1000** zwischen Min und Max des Zeitraums (Min = Max → alle 500). Quelle: `AC_GetLoggedValues`
(bei 1 h / 6 h) bzw. `AC_GetAggregatedValues` Stufe 0 (stündlich, bei 24 h / 168 h). Neu berechnen alle 5 min und
wenn die Kachel neu gesendet wird. Nicht archiviert → kein Trend, Editor zeigt Hinweis.

### 2.4 `energie`
Block exakt wie in [energie-kacheln.md](energie-kacheln.md) 3.1 (`modus`, `umschalten`, `schwelle_w`, `quellen[]`,
für `balken` zusätzlich `ansicht`: `strom` | `einfach`). In dieser Etappe umgesetzt: **`energie`** (beide Modi) und
**`balken`**; `summen` und `leistung` folgen später.

### 2.5 `kalender`
`instanz` = ID einer Instanz des Moduls **Kalender** (Abschnitt 6), `tage` 1–31 (Standard 7), `max` 1–20 Termine (Standard 6).

## 3. Editor-API (WebHook) – Ergänzungen

### 3.1 `?api=bibliothek` – Kategorien
Zusätzlich auf oberster Ebene:
```json
"kategorien": [{"id": 1234, "name": "Erdgeschoss", "pfad": "Haus / Erdgeschoss", "eltern": 1000}]
```
**Alle** Kategorien des Objektbaums (ab Wurzel 0), sortiert nach `pfad`. Jedes Objekt der Bibliothek bekommt zusätzlich
`"kat": [1000, 1234]` = IDs **aller** Kategorien oberhalb (von außen nach innen). Der bisherige Raum-Filter im Editor
wird zur **Kategorie-Auswahl** (eingerückte Liste nach Pfad); gewählt = Objekte, deren `kat` die ID enthält (also auch Unterkategorien).
`raum` bleibt für Abwärtskompatibilität erhalten.

Zusätzlich: `"kalender": [{"id": 23456, "name": "Familie"}]` = alle Instanzen des Moduls Kalender (leer, wenn keins installiert).

### 3.2 `?api=verlauf&id=<VariablenID>&stunden=<1|6|24|168>`
Antwort `{"ok": true, "p": [48 Zahlen 0–1000], "min": "18,2 °C", "max": "23,9 °C"}` oder
`{"ok": false, "fehler": "Variable wird nicht archiviert"}`. Gleiche Berechnung wie für MQTT (gemeinsame PHP-Funktion).

### 3.3 `?api=vorschau` (POST, Body = eine Kachel im Editorformat)
Für `energie`, `balken`, `kalender`: liefert das Paket, das das Display bekäme (Abschnitt 4.3–4.5), damit der Editor
mit echten Daten zeichnen kann: `{"ok": true, "paket": {…}}`. Bei Fehler `ok:false` + `fehler`.

### 3.4 `laden` / `speichern`
Kacheln enthalten `optionen` (Objekt). `speichern` prüft: `optionen` ist Objekt; `zustaende` ≤ 8, `op` erlaubt;
`trend.stunden` erlaubt; `zeile2` ≤ 47 Zeichen; `kalender.instanz` existiert (sonst Fehler „Kalender-Instanz … fehlt“);
Quellen-Variablen existieren (fehlende → **Warnung**, kein Fehler). Typ `frei`, `energie`, `balken`, `kalender` brauchen keine Variable.
Allgemein gilt ab jetzt: Fehlt eine Variable/ein Skript, ist das beim Speichern nur eine Warnung (`"warnungen": [...]` in der Antwort), kein Abbruch.

## 4. MQTT Symcon → Display

### 4.1 `<topic>/config` – je Kachel zusätzliche Felder
```json
{"id": 7, "s": 0, "x": 0, "y": 0, "b": 2, "h": 1, "typ": "frei", "text": "Flur", "icon": "…", "icon_an": "",
 "farbe": "…", "farbe_an": "…", "min": 0, "max": 100,
 "z2": "Erdgeschoss", "trend": 24,
 "energie": {"modus": "leistung", "umschalten": true, "rollen": [{"r": "pv", "f": 16105789, "n": "Solar"}]},
 "balken": {"ansicht": "strom", "rollen": [{"r": "netz_bezug", "f": -1}]},
 "kalender": {"max": 6}}
```
`z2`, `trend` (Stunden, 0/fehlend = aus), `energie`/`balken`/`kalender` nur wenn belegt. `energie.rollen` wie energie-kacheln.md 3.1 (reduziert, ohne Variablen-IDs).

### 4.2 `<topic>/wert/<id>` – erweitert
```json
{"t": "24,1 °C – warm", "v": 24.1, "an": false, "f": 15158332, "s": "temperature-full"}
```
`f` (Kachelfarbe aus Zustandsregel) und `s` (Symbol) nur, wenn eine Regel sie setzt; fehlen sie, gelten die Werte aus `config`.
Für `frei` ohne Variable wird kein Wert gesendet (Anzeige: `text`, `z2`, Symbol, Farbe aus `config`).

### 4.3 `<topic>/trend/<id>`
```json
{"v": 1, "h": 24, "p": [500, 512, 530, "… 48 Werte"], "min": "18,2 °C", "max": "23,9 °C"}
```
Retained = nein. Gesendet nach `config` und alle 5 min (nur wenn sich die Punkte geändert haben).

### 4.4 `<topic>/energie/<id>`
Für Typ `energie` und `balken`: Pakete exakt wie energie-kacheln.md 2.2 (`energie` Modus `leistung`/`tag`, `balken`).
Drosselung: höchstens 1/s und nur bei Änderung ≥ `schwelle_w` (Standard 10 W) bzw. 2 %; `balken` alle 5 min und zur vollen Stunde.

### 4.5 `<topic>/kalender/<id>`
```json
{"v": 1, "ts": 1765180800,
 "t": [{"s": 1765195200, "e": 1765198800, "g": false, "ti": "Zahnarzt", "o": "Praxis Dr. M.", "f": 3447003},
       {"s": 1765238400, "e": 1765324800, "g": true,  "ti": "Müllabfuhr Gelb", "o": "", "f": -1}]}
```
`s`/`e` Unix-Zeit (UTC; Anzeige in Europe/Berlin), `g` ganztägig, `ti` Titel (max. 47 Zeichen, ohne Emoji),
`o` Ort (max. 47), `f` Kalenderfarbe oder -1. Höchstens `max` Termine, sortiert, laufende zuerst. Gesendet nach `config`,
wenn die Kalender-Instanz neue Daten hat und um Mitternacht.

### 4.6 Firmware-Abonnements
Zusätzlich `<topic>/trend/#`, `<topic>/energie/#`, `<topic>/kalender/#` (QoS 0).

## 5. Darstellung in der Firmware (Kurzfassung)

- **frei:** wie `anzeige`; Zeile 2 klein unter dem Text; Tippen → `aktion/<id>` mit `1` (Modul startet Skript), nur wenn Skript gesetzt (`config`-Feld `tap: true`).
- **Zustände:** `f`/`s` aus `wert` überschreiben Farbe/Symbol bis zum nächsten Wert-Paket.
- **Trend:** in jeder Kachel mit `trend` > 0: Linie über volle Breite im unteren Drittel, hinter Wert/Text.
- **kalender:** 1 × 1 nächster Termin (Uhrzeit + Titel), größer: Liste mit Tagesüberschriften „Heute/Morgen/Mi 10.12.“, Ganztägige ohne Uhrzeit, Farbpunkt je Termin.
- **energie / balken:** siehe energie-kacheln.md 4.2; eigene Datei `ui_energie.c` mit Schnittstelle (Abschnitt 7).

## 6. Neues Modul „Kalender“ (Ordner `Kalender/`)

- Typ Gerät, Präfix **`KAL`**, eigene GUIDs, Eigenschaften: `Adresse` (iCal-URL, Passwortfeld), `Farbe` (int), `Intervall` (min, Standard 15), `TageVoraus` (Standard 31).
- Lädt die iCal-Datei (HTTPS, Timeout 10 s), parst VEVENT (DTSTART/DTEND mit TZID, VALUE=DATE, RRULE: DAILY/WEEKLY/MONTHLY/YEARLY mit INTERVAL, COUNT, UNTIL, BYDAY, BYMONTHDAY; EXDATE; RECURRENCE-ID-Überschreibungen), expandiert für `TageVoraus`.
- Ergebnis im Attribut (JSON), Statusvariablen „Nächster Termin“ (String) und „Letzte Aktualisierung“.
- Öffentliche Funktion **`KAL_Termine(int $InstanzID, int $Tage, int $Max): string`** → JSON-Liste `[{"s","e","g","ti","o","f"}]` wie 4.5 (`f` = Eigenschaft `Farbe`, -1 wenn nicht gesetzt), ab jetzt, laufende Termine eingeschlossen.
- Bei neuen Daten: `$this->SendDebug` und Nachricht an Abonnenten: das Display-Modul registriert sich per `RegisterMessage($kalenderID, IM_CHANGESTATUS)` **oder** – einfacher – Kalender setzt die Statusvariable „Letzte Aktualisierung“, das Display-Modul beobachtet diese Variable (`VM_UPDATE`). **Festlegung: letztere Variante**, Ident `LetzteAktualisierung`.

## 7. Firmware-Aufteilung Energie

Neue Dateien `firmware/main/ui_energie.c/.h`:
```c
/* Erzeugt den Inhalt einer Energie-Kachel in 'kachel' (Container, Größe schon gesetzt). typ: "energie" oder "balken".
   cfg: cJSON der Kachel aus config (Felder energie/balken). Rückgabe: Zeiger für spätere Updates. */
void *ui_energie_erzeugen(lv_obj_t *kachel, const char *typ, const cJSON *cfg);
/* Neues Paket aus <topic>/energie/<id> (JSON-Text, schon UTF-8). Aufruf im LVGL-Kontext (Display-Lock gehalten). */
void ui_energie_paket(void *h, const cJSON *paket);
/* Kachel wird zerstört (Seitenwechsel/Neuaufbau). */
void ui_energie_freigeben(void *h);
```
`ui.c` ruft diese drei Funktionen auf; `mqtt_anbindung.c` leitet `energie/<id>` an `ui.c` weiter (wie `wert/<id>`).
