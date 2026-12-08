# Schnittstelle Etappe „Kacheln 3“: Diagramme, Energie nur belegt, Kopfzeile, Kamera

Stand 8.12.2026 · **verbindlich**. Ergänzt/ändert [schnittstelle-kacheln-2.md](schnittstelle-kacheln-2.md).
Rückmeldung des Nutzers nach dem Test in Symcon:

1. Energiekachel: **nur Kreise zeigen, denen eine Variable zugeordnet ist** – auch in der Editor-Vorschau keine Beispielkreise für unbelegte Rollen.
2. „Stundenbalken Strom“ heißt künftig **„Balkendiagramm“**: Zeitraum wählbar, **bis zu 4 Variablen**, unbelegte werden nicht gezeigt, **Legende** mit frei beschreibbaren Feldern.
3. „Trend“-Vorlage = **Liniendiagramm** analog zum Balkendiagramm (bis zu 4 Variablen, Legende, Zeitraum).
4. Vorlage „Balken Gas/Wasser“ **entfällt**.
5. **Kopfzeile (Statusleiste) bearbeitbar**: Temperatur (Variable), Uhrzeit, Datum usw. einzeln ein-/ausblenden.
6. **Kachel Kamera** (Standbild, Antippen = Vollbild).

Die Inline-Trend-Option (`optionen.trend`) jeder Kachel bleibt unverändert.

## 1. Typen

| `typ` | Vorlage im Editor | Mindestgröße |
|---|---|---|
| `frei` | Freie Kachel / Taster mit Skript / Anzeige mit Zuständen | 1 × 1 |
| `energie` | Energiefluss | 2 × 2 |
| `balken` | **Balkendiagramm** (allgemein, ersetzt den Energie-Balken) | 2 × 1 |
| `linie` | **Liniendiagramm** (Vorlage „Trend“) | 2 × 1 |
| `kalender` | Kalender | 1 × 1 |
| `kamera` | **Kamera** | 1 × 1 |

Vorlagen-Liste „Freie Kacheln“ (Reihenfolge): Freie Kachel, Taster mit Skript, Anzeige mit Zuständen, Energiefluss, Balkendiagramm, Liniendiagramm, Kalender, Kamera.
Alte gespeicherte `balken`-Kacheln mit `optionen.energie` werden beim Laden in `optionen.diagramm` umgewandelt (Quellen → Reihen, max. 4, Rolle → Name).

## 2. Energie: nur belegte Rollen

- Modul: `config.energie.rollen` enthält **nur Rollen mit Variable > 0** (bzw. Haus nur, wenn belegt **oder** aus belegten Rollen berechenbar). Pakete enthalten nur diese Felder.
- Firmware: Ein Kreis wird **nur** gezeigt, wenn seine Rolle in `config.energie.rollen` steht (nicht mehr „oder Feld im Paket“).
- CO₂-frei: Haken `optionen.energie.co2` (Standard `true`). Ist er an und Haus/PV/Netz/Akku belegt, hängt das Modul die Rolle `{"r":"co2","f":-1}` an `rollen` an und sendet `co2` im Paket; sonst fehlt beides. Berechnung: `(PV direkt + Akku-Entladung) / Hausverbrauch × 100`, PV direkt = PV − Einspeisung − Akku-Laden (Festlegung, keine Norm).
- Editor: Vorschau ohne `?api=vorschau`-Daten zeigt nur die belegten Rollen (Beispielwerte nur für diese); ohne belegte Rolle Hinweis „Variablen zuordnen“.

## 3. Diagramme `balken` und `linie`

### 3.1 `optionen.diagramm`
```json
"diagramm": {
  "zeitraum": "24h",
  "gestapelt": false,
  "legende": true,
  "reihen": [
    {"variable": 41234, "name": "PV",      "farbe": 16105789, "art": "zaehler"},
    {"variable": 41240, "name": "Bezug",   "farbe": -1,       "art": "zaehler"},
    {"variable": 0,     "name": "",        "farbe": -1,       "art": "wert"}
  ]
}
```
- `zeitraum`: `6h` | `24h` | `48h` | `7d` | `30d` (Standard `24h`). „Heute“ als Option: `heute` (00:00 bis jetzt, Raster Stunde).
- `reihen`: höchstens **4**; `variable` 0 = unbelegt → **nicht anzeigen, nicht in die Legende**. `name` = Legendentext (leer → Variablenname). `farbe` -1 = Standardfarbe Nr. i: `#f2b33d`, `#3b82f6`, `#2dd4bf`, `#a855f7`.
- `art`: `zaehler` (wachsender Zähler → Verbrauch je Intervall, Archiv-Aggregation Zähler) oder `wert` (Mittelwert je Intervall). Vorbelegung im Editor: Zähler, wenn das Archiv die Variable als Zähler aggregiert (Bibliothek-Feld `zaehler: true`), sonst `wert`.
- `gestapelt`: nur `balken` (Reihen übereinander statt nebeneinander).
- `legende`: Legende ein/aus.

### 3.2 Raster (Intervall)
| zeitraum | `balken` | `linie` |
|---|---|---|
| `6h` | 24 × 15 min | 72 × 5 min |
| `heute`, `24h` | 24 × 1 h | 96 × 15 min |
| `48h` | 48 × 1 h | 96 × 30 min |
| `7d` | 7 × 1 Tag | 84 × 2 h |
| `30d` | 30 × 1 Tag | 90 × 8 h |

Archiv: `AC_GetAggregatedValues` (Stufe 0 Stunde, 1 Tag, 5 = 5 min, 6 = 1 min; 8 = 15 min ab Symcon 8.1, sonst aus 5-min-Werten zusammenfassen) bzw. `AC_GetLoggedValues` für kleine Raster. Neu berechnen alle 5 min.

### 3.3 MQTT `<topic>/diagramm/<id>`
```json
{"v": 1, "t0": 1765148400, "dt": 3600, "n": 24, "jetzt": 15,
 "r": [{"w": [0.0, 0.0, 0.31, 1.25, "…"], "e": "kWh"},
       {"w": [0.42, 0.40, "…"], "e": "kWh"}],
 "lg": ["PV 3,1 kWh", "Bezug 7,2 kWh"],
 "y": {"min": 0, "max": 1.5, "txt": ["0", "0,5", "1,0", "1,5 kWh"]}}
```
- `t0` Beginn (Unix), `dt` Intervall in s, `n` Anzahl, `jetzt` = Index des laufenden Intervalls (Rest leer = `null` bzw. fehlt).
- `r[i].w`: Zahlen (max. 3 Nachkommastellen) in Anzeigeeinheit `e`; `null` = keine Daten. Reihenfolge = belegte Reihen in Konfigurationsreihenfolge.
- `lg`: fertige Legendentexte (bei `zaehler` Summe im Zeitraum, bei `wert` aktueller Wert), `y`: Achse vom Modul berechnet (schöne Teilung, 3–5 Beschriftungen; bei gestapelt Summe berücksichtigen).
- Firmware zeichnet Achse links (Texte aus `y.txt`), Zeitachse unten (4–6 Marken aus `t0`/`dt`, Format `HH` bzw. `TT.` bei Tagesraster), Legende oben (Farbpunkt + Text) wenn `legende`.

### 3.4 `config` je Kachel
`"diagramm": {"art": "balken"|"linie", "gestapelt": false, "legende": true, "reihen": [{"n": "PV", "f": 16105789}]}` – nur belegte Reihen, `f` aufgelöst (keine -1).

### 3.5 Editor-API
`?api=vorschau` (POST) liefert für `balken`/`linie` das Paket aus 3.3. Bibliothek-Objekte bekommen `zaehler: true|false` (Archiv-Aggregationstyp Zähler) und `archiviert: true|false`.

## 4. Kopfzeile (für alle Seiten eines Displays)

### 4.1 Einstellungen
Neue Instanz-Eigenschaft **`Kopf`** (JSON-String). Editorformat in `laden`/`speichern` als Objekt `kopf` auf oberster Ebene:
```json
"kopf": {"zeigen": true, "titel": true, "temperatur": 23456, "uhr": true, "sekunden": false,
         "datum": false, "wochentag": false, "wlan": true, "text": 0}
```
- `zeigen`: ganze Kopfzeile ein/aus (aus → Raster nutzt die volle Höhe).
- `titel`: Seitenname links. `temperatur`: Variablen-ID (0 = aus), formatiert. `uhr` (HH:MM), `sekunden` (HH:MM:SS), `datum` (TT.MM.), `wochentag` (Mo, Di …), `wlan` (Symbol), `text`: Variablen-ID für einen freien Text/Wert rechts neben der Temperatur (0 = aus).
- Migration: fehlt `Kopf`, gilt `{"zeigen":true,"titel":true,"temperatur":<KopfTemperatur>,"uhr":true,"wlan":true}`; die alte Eigenschaft `KopfTemperatur` bleibt lesbar, wird aber nicht mehr im Formular gezeigt.
- Im Editor: Klick auf die Kopfzeile einer Seitenvorschau öffnet das Einstellungsfeld „Kopfzeile“ (gilt für alle Seiten). Variablenauswahl wie beim Kachel-Variablenfeld (inkl. Ziehen aus der Bibliothek). Vorschau zeigt Kopfzeile entsprechend (aus → Raster rückt nach oben).

### 4.2 MQTT
- `config` bekommt `"kopf": {"zeigen":1,"titel":1,"temp":1,"uhr":1,"sek":0,"datum":0,"wtag":0,"wlan":1,"text":0}` (1/0).
- `<topic>/kopf` (wie bisher) `{"temp": "21,5 °C", "text": "…", "zeit": 1765180800}` – `text` nur wenn belegt.
- Firmware: Layout der Kopfzeile nach diesen Schaltern; `zeigen: 0` → keine Kopfzeile, Raster beginnt oben (Seitenrand 20). Das 3-s-Halten auf der Kopfzeile zum Öffnen der Einrichtung bleibt; ohne Kopfzeile: 3 s Halten oben am Rand (obere 40 px).
- Layoutregel für die Vorschau (Editor) = Firmware: Kopf aus → `y0 = 20` statt Kopfhöhe + 12.

## 5. Kamera `kamera`

### 5.1 `optionen.kamera`
```json
"kamera": {"url": "http://192.168.2.20:1984/api/frame.jpeg?src=haustuer", "benutzer": "", "passwort": "",
           "intervall": 10, "vollbild_intervall": 2}
```
- `url`: Snapshot-Adresse (JPEG), z. B. go2rtc `…/api/frame.jpeg?src=<name>` (Nutzer hat RTSP-Kameras → go2rtc als Brücke) oder die Snapshot-URL der Kamera. **Bleibt in Symcon**, geht nie ans Display. `benutzer`/`passwort` optional (Basic/Digest).
- `intervall`: Sekunden zwischen Bildern in der Kachel (2–300, Standard 10), `vollbild_intervall` (1–30, Standard 2).

### 5.2 Bild-Abruf über den WebHook
`GET /hook/p4display_<ID>?kamera=<KachelIndex>&b=<Breite>&h=<Höhe>&k=<Token>`
- Kein Basic-Auth nötig, stattdessen `k` = Kamera-Token (Instanz-Attribut, 32 Hex-Zeichen, einmal erzeugt); Heimnetz-Prüfung bleibt. Der Editor darf zusätzlich mit seiner normalen Anmeldung abrufen.
- Modul holt die URL (Timeout 5 s), skaliert per GD auf **b × h „cover“** (mittig zuschneiden), Ausgabe **Baseline-JPEG**, Qualität 80, `b`/`h` auf Vielfache von 16 gerundet, max. 1280 × 1280. Ohne GD: Original durchreichen. `Content-Type: image/jpeg`, `Cache-Control: no-store`. Fehler → 502 mit Text.
- Kurzzeit-Cache im Modul: dasselbe Bild höchstens 1× pro Sekunde je Kachel von der Kamera holen.

### 5.3 `config` je Kachel
`"kamera": {"pfad": "/hook/p4display_12345?kamera=7&k=<token>", "port": 3777, "intervall": 10, "voll": 2}` –
Host = Adresse des MQTT-Servers aus den Display-Einstellungen (= Symcon). Port aus Instanz-Eigenschaft `WebPort` (Standard 3777).

### 5.4 Firmware
Eigene Dateien `ui_kamera.c/.h`:
```c
void *ui_kamera_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg); /* liest kachel_cfg->kamera */
void  ui_kamera_freigeben(void *h);
```
- Abruf per `esp_http_client` in **einer** Hintergrund-Task (Warteschlange, immer nur ein Abruf gleichzeitig), nur wenn die Kachel sichtbar ist und das Display wach ist; Pfad + `&b=<Kachelbreite>&h=<Kachelhöhe>`.
- JPEG dekodieren mit dem Hardware-Decoder (`driver/jpeg_decode.h`) in einen PSRAM-Puffer RGB565, dann unter Display-Lock `lv_image_set_src` (Bild-Cache invalidieren).
- Antippen → Vollbild-Overlay auf `lv_layer_top()` (Bild in Bildschirmgröße, Intervall `voll`), Tippen oder 60 s → schließen. Kein MQTT-`aktion` für Kamera.
- Fehler: Kachel zeigt Kamerasymbol + „kein Bild“.
- Host/Port: MQTT-Server-Adresse aus den gespeicherten Einstellungen (`einstellungen.h`/`zugang.c`), Port aus `config`.

## 6. Firmware-Schnittstellen (Dateiaufteilung)

- `ui_diagramm.c/.h` (neu): `void *ui_diagramm_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg); void ui_diagramm_paket(void *h, const cJSON *paket); void ui_diagramm_freigeben(void *h);` – für `balken` und `linie`.
- `ui_energie.c`: nur noch `energie` (Balken-Teil entfernen); Kreise nur aus `rollen`.
- `ui_kamera.c/.h` (neu): siehe 5.4.
- `ui.c`: Kopfzeile nach 4.2, Container für `balken`/`linie`/`kamera` anlegen und obige Funktionen aufrufen, Freigabe beim Neuaufbau, MQTT-Weiterleitung `diagramm/<id>`.
- `mqtt_anbindung.c`: Abo `<topic>/diagramm/#`.
- `main/CMakeLists.txt`: `ui_diagramm.c`, `ui_kamera.c` in SRCS, ggf. `REQUIRES esp_http_client esp_driver_jpeg`.
