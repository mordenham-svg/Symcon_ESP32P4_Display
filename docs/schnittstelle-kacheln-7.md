# Schnittstelle Kacheln, Stufe 7: Rollo, Heizung, Gehe zu Seite

Verbindlicher Vertrag zwischen Modul (`ESP32P4Display/module.php`), Editor (`ESP32P4Display/editor/*`), Testserver (`firmware/werkzeuge/editor_testserver.py`) und Firmware (`firmware/main/*`). Grundsatz: **Symcon rechnet und formatiert, das Display zeigt.** Wunsch des Nutzers (8.12.2026):
- Rollo: Zustand anzeigen, Pfeil hoch und Pfeil runter.
- Heizung: Soll und Ist, Soll mit Drehregler einstellen.
- Gehe zu Seite: Sprung auf eine andere Seite.

## 1. Typen

| Typ | Vorlage im Editor (Untertitel) | Symbol Vorlagenliste | Größe Standard | erlaubt |
|---|---|---|---|---|
| `rollo` | „Rollo“ (Zustand, Pfeil hoch/runter) | `bars-staggered` falls vorhanden, sonst `window-maximize` | 1×1 | jede |
| `heizung` | „Heizung“ (Soll/Ist, Drehregler) | `temperature-half` | 1×1 | jede |
| `seite` | „Gehe zu Seite“ (Sprung auf andere Seite) | `arrow-right` | 1×1 | jede |

Vorlagen-Reihenfolge: hinter „Dimmer“. Symbole immer nur aus `firmware/main/fa_symbole.h` (prüfen!). Zustandsregeln/Trend: für `rollo` und `heizung` nicht (Felder ausblenden), für `seite` nicht.

## 2. Rollo `rollo`

### 2.1 `optionen.rollo`
```json
"rollo": {"zustand": 12345, "ziel": 0, "hoch": "0", "runter": "100", "skript": 0}
```
- `zustand`: Variable, deren **formatierter** Wert angezeigt wird (z. B. Position „45 %“ oder „Geöffnet“). Pflicht für die Anzeige; ohne → „–“.
- Steuerung (genau eine Art):
  - `skript` > 0: Skript wird mit `IPS_RunScriptEx($skript, ['VALUE' => 'hoch'|'runter', 'SENDER' => 'Wanddisplay', 'KACHEL' => <id>])` gestartet.
  - sonst Variable `ziel` (0 = dieselbe wie `zustand`) per `RequestAction($ziel, <wert>)`. `hoch`/`runter` sind Texte im Editor und werden passend zum Variablentyp umgewandelt (bool: "true"/"1" → true; int; float mit Komma oder Punkt; string). Standard: hoch = 0, runter = 100 (Symcon-Rollladen-Darstellung: 0 % = offen).
- Kacheltext = Name (oben, wie bei anderen Kacheln). Symbol wie gewohnt (`symbol`), Standard `bars-staggered`/`window-maximize`.

### 2.2 config je Kachel
```json
"rollo": {"steuerbar": true}
```
`steuerbar` = Ziel-Variable vorhanden und hat Aktion, oder Skript gesetzt. Sonst zeigt das Display die Pfeile ausgegraut.

### 2.3 MQTT
- Zustand: bestehendes Topic `<topic>/wert/<id>` (formatierter Text, wie bei `anzeige`; vorhandenen Mechanismus nutzen, Variable = `zustand`).
- Display → Symcon: `<topic>/aktion/<id>` mit Nutzlast `hoch` oder `runter`.

### 2.4 Firmware-Layout
- 1×1: oben Text (klein), Mitte Zustand (groß), unten zwei Tasten nebeneinander: `chevron-up` (bzw. `arrow-up`) und `chevron-down`; jede Taste mindestens 1/2 Kachelbreite, Höhe ≥ 30 % der Kachel, ext_click_area großzügig.
- Breiter als hoch (b > h, Kachelfelder): links Symbol + Text + Zustand, rechts die zwei Tasten **übereinander** (hoch oben).
- Höher als breit: Text, Symbol, Zustand, darunter Tasten übereinander.
- Tippen auf die Taste: kurzes Aufleuchten (Akzentfarbe), Aktion senden. Tippen auf den Rest der Kachel: nichts.

## 3. Heizung `heizung`

### 3.1 `optionen.heizung`
```json
"heizung": {"soll": 22222, "ist": 33333, "min": 5, "max": 30, "schritt": 0.5}
```
- `soll`: Float-Variable mit Aktion (Pflicht für Bedienung). `ist`: Float-Variable (optional, nur Anzeige).
- `min`/`max`/`schritt`: Editor-Felder; leer/0 → aus dem Variablenprofil bzw. der Darstellung von `soll` (MinValue/MaxValue/StepSize, wie vorhandene Profil-Hilfen im Modul), sonst 5 / 30 / 0,5.

### 3.2 config je Kachel
```json
"heizung": {"min": 5, "max": 30, "schritt": 0.5, "steuerbar": true, "ist": true}
```

### 3.3 MQTT `<topic>/heizung/<id>` (Symcon → Display, retained)
```json
{"soll": 21.5, "st": "21,5 °C", "it": "20,8 °C"}
```
- `soll` als Zahl (für den Regler), `st` formatierter Soll-Text, `it` formatierter Ist-Text (fehlt ohne Ist-Variable).
- Senden bei `VM_UPDATE` von `soll` oder `ist`, beim Senden der config und bei „Alles senden“; nur bei Änderung (Buffer-Vergleich).
- Display → Symcon: `<topic>/aktion/<id>` mit Nutzlast `soll:21.5` (Punkt als Dezimaltrenner). Modul: auf [min,max] begrenzen, auf `schritt` runden, `RequestAction($soll, (float) …)`.

### 3.4 Firmware-Layout
- Drehregler = `lv_arc` (270°-Bogen, Bereich min..max in Schritten, Akzentfarbe bis zum Sollwert), in der Mitte groß der Sollwert („21,5°“ – Text aus Reglerstellung beim Drehen, sonst `st`), darunter klein „Ist 20,8 °C“.
- Kachel ≥ 2×2 (bzw. kürzere Seite ≥ 260 px): Regler direkt auf der Kachel bedienbar; Kacheltext oben.
- Kleinere Kacheln: Anzeige wie oben (Regler nur als Bogen, nicht bedienbar) **oder** kompakt (Text, „Soll 21,5°“ groß, „Ist 20,8°“ klein); Tippen öffnet eine **Vollbild-Karte** (Overlay wie Dimmer/Spotify) mit großem Regler, −/+ Tasten (je ein `schritt`) und Knopf „Fertig“/Schließen.
- Gesendet wird beim **Loslassen** des Reglers bzw. je −/+-Tipp (entprellt 600 ms: mehrere schnelle Tipps → ein Auftrag). Während des Drehens und 3 s danach eingehende `heizung/<id>`-Pakete ändern die Reglerstellung nicht (kein Zurückspringen).
- Ohne Paket: „–“.

## 4. Gehe zu Seite `seite`

### 4.1 `optionen.seite`
```json
"seite": {"ziel": 2}
```
- `ziel`: Index der Zielseite (0-basiert, wie `kachel.seite`). Editor: Auswahl aus den Seitennamen. Beim Verschieben/Löschen von Seiten passt der Editor `ziel` mit an (gelöschte Zielseite → 0 + Warnung „Kachel N: Zielseite fehlt“).
- Kacheltext Standard = Name der Zielseite (wenn leer), Symbol Standard `arrow-right`.

### 4.2 config je Kachel
```json
"seite": {"ziel": 2}
```
Kein MQTT. Firmware: Tippen → zur Seite `ziel` wechseln (`lv_tileview_set_tile_by_index` o. ä., animiert), ungültiges Ziel → nichts. Darstellung wie `taster` (Symbol + Text), kurzes Aufleuchten.

## 5. Editor (alle drei)

- Abschnitte „Rollo“, „Heizung“, „Seite“ im Eigenschaftsbereich mit den Feldern oben (Variablenauswahl wie bei anderen Kacheln, Drag & Drop aus der Bibliothek auf die Kachel füllt `zustand` bzw. `soll`; zweite Variable bei Heizung → `ist`, wenn `soll` schon belegt).
- Bibliothek: Variablen mit Rollladen-Profil/Darstellung (`~ShutterPosition`, `~Shutter`, Darstellung „Rollladen“) beim Ziehen auf eine leere Fläche → Vorlage `rollo`; Float-Variablen mit `~Temperature.*`-Profil und Aktion → `heizung` vorschlagen, nur wenn die vorhandene Typableitung das leicht hergibt.
- Vorschau gleich wie Firmware (Regeln b > h nach Kachelfeldern), Werte aus `laden`.

## 6. Testserver

Typen mitprüfen/speichern; Beispielkacheln Rollo, Heizung und Gehe zu Seite auf der ersten Seite, Beispielwerte `wert` „45 %“ und `heizung` {soll 21.5, st „21,5 °C“, it „20,8 °C“}.
