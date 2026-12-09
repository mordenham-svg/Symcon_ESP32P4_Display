# Symcon_ESP32P4_Display

Wanddisplay als Ersatz für einen Doppelschalter (zwei Unterputzdosen senkrecht, Rahmenmaß ca. 80 × 151 mm).

- **Display:** Waveshare ESP32-P4-WIFI6-Touch-LCD-5 (5", 720 × 1280, MIPI-DSI, ESP32-P4 + ESP32-C6)
- **Anwesenheit:** HLK-LD2410C (24-GHz-Radar), oben hinter einem 1,2-mm-Kunststofffenster

![Explosionsansicht](gehaeuse/vorschau/explosion.png)

## Gehäuse

`gehaeuse/display_gehaeuse.scad` (OpenSCAD, alle Maße als Parameter oben in der Datei)

| Teil | Anzahl | Beschreibung |
|---|---|---|
| `grundplatte.stl` | 1 | Wird auf beide Dosen geschraubt: je Dose 4 Langlöcher (±3 mm) mit Senkung, Kabeldurchbrüche, oben 2 Haken, unten 1 Lasche in der Mitte mit Schraubloch |
| `gehaeuse.stl` | 1 | Frontgehäuse, Display vorne bündig, Radar oben; innen 4 Laschen (14 mm breit, Loch Ø7,5 mm) zum Anschrauben der Display-Platine, oben 2 Riegel zum Einhaken, unten 1 Schraubloch in der Mitte. Keine Lüftungs- oder USB-Öffnungen. |

Druck: PETG oder ASA. Gehäuse mit der Front nach unten, Grundplatte flach (die Hakenspitzen ragen 2,5 mm frei über – ggf. Stützstruktur).

![Grundplatte](gehaeuse/vorschau/grundplatte.png)

### Montage

1. Grundplatte mit den Gerätschrauben (3,2 mm, Senkkopf) auf beide Dosen schrauben, Pfeil nach oben, mit der Wasserwaage ausrichten. Je Dose reichen 2 Schrauben (links/rechts **oder** oben/unten).
2. Display-Platine von hinten an die 4 Laschen im Gehäuse schrauben: die Eckschrauben der Platine durch etwas längere ersetzen (M2,5, ca. 2,5 mm länger), die durch Lasche und Platine in die Abstandsbolzen greifen. Die Löcher in den Laschen haben 7,5 mm: unter den Schraubenkopf gehört eine große Unterlegscheibe (z. B. DIN 9021 für M4, Ø12 mm, Innenloch 4,3 mm). Lochgröße, Laschenbreite und Verschiebung nach oben (0,5 mm): `dl_loch`, `dl_b`, `dl_versatz`.
3. Radar einsetzen, Kabel anschließen.
4. Gehäuse oben leicht schräg ansetzen, nach unten in die Haken der Grundplatte einhängen und unten an die Wand klappen.
5. Von unten mit 1 Blechschraube 2,9 × 6,5 mm (Senkkopf, DIN 7982) in der Mitte an der Lasche der Grundplatte festschrauben (5 mm über der Wand).

### Vor dem Druck nachmessen

- `glas_dicke` (geschätzt 1,6 mm): bestimmt, ob das Display bündig sitzt
- `display_bautiefe` (geschätzt 13,5 mm): Glasfront bis hinterstes Bauteil, ergibt die Gehäusetiefe (17,5 mm ab Wand)
- `pcb_tiefe` (geschätzt 8,5 mm): Glasfront bis Rückseite der Platine – darauf liegen die Display-Laschen
- Lage und Gewinde der 4 Platinenlöcher (`dl_rand_kurz`, `dl_rand_lang`, `dl_schraube`; aus der Waveshare-Zeichnung abgelesen)
- Die 40-polige Stiftleiste muss gekürzt werden (Kabel direkt anlöten) oder `display_bautiefe` erhöhen.

Mit `teil = "schnitt"` und `schnitt_x` (15 = Haken, 40 = Lasche unten, 11.5 = Display-Lasche) lassen sich die Details im Querschnitt prüfen.

## Firmware

`firmware/` – ESP-IDF 5.5 + LVGL 9. Eine Quelle für mehrere Boards, gewählt mit der CMake-Variable `BOARD` (Übersicht: [docs/displaytypen.md](docs/displaytypen.md)):

| Board | Befehl (im Ordner `firmware`) | Ergebnis |
|---|---|---|
| `lcd5` – ESP32-P4-WIFI6-Touch-LCD-5 (Standard) | `idf.py build` | `build/wanddisplay.bin` |
| `lcd4b` – ESP32-P4-WIFI6-Touch-LCD-4B | `idf.py -B build_lcd4b -DBOARD=lcd4b build` | `build_lcd4b/wanddisplay-4b.bin` |
| `lcd7` – ESP32-P4-WIFI6-Touch-LCD-7 (720×1280) | `idf.py -B build_lcd7 -DBOARD=lcd7 build` | `build_lcd7/wanddisplay-7.bin` |
| `lcd8` – ESP32-P4-WIFI6-Touch-LCD-8 (800×1280) | `idf.py -B build_lcd8 -DBOARD=lcd8 build` | `build_lcd8/wanddisplay-8.bin` |
| `lcd10` – ESP32-P4-WIFI6-Touch-LCD-10.1 (800×1280) | `idf.py -B build_lcd10 -DBOARD=lcd10 build` | `build_lcd10/wanddisplay-10.bin` |

Die Firmware-Version ist der Zeitpunkt des Builds (z. B. `2026.12.09-0815`); jeder Build bekommt eine neue Nummer, daran erkennt Symcon beim Firmware-Update neue Dateien. Feste Version: `idf.py -DPROJECT_VER=1.2.3 build`.

Das Board-Paket kommt aus `firmware/boards/<board>/wd_board`. Nach dem Wechsel des Boards in einem Build-Ordner oder nach Kconfig-Änderungen `reconfigure` voranstellen (z. B. `idf.py -B build_lcd7 -DBOARD=lcd7 reconfigure build`).

**Ausrichtung:** Die Panels sind hochkant; 7"/8"/10,1" laufen standardmäßig quer (1280 × 720 bzw. 1280 × 800). Die Ausrichtung wird in der Symcon-Instanz gewählt; ändert sie sich, speichert das Display sie und startet kurz neu. Drehrichtung umkehren: Option `WD_ROTATE_180`. Friert die Anzeige quer ein, den PPA-Patch aus `esp_lvgl_adapter` auf ESP-IDF anwenden (bekannter Fehler bei 90°/270°). Das Update über die Webseite nimmt nur Dateien für das eigene Board an. Das Display meldet sein Modell im `hallo` an Symcon; passt es nicht zum Displaytyp der Instanz, zeigt das Modul eine Warnung.

Funktionen:
- WLAN über den ESP32-C6 auf dem Board, MQTT zum MQTT-Server von IP-Symcon
- Oberfläche wird komplett vom Symcon-Modul vorgegeben (Seiten, Raster, Kacheln, Farben, Symbole)
- **Einrichtungsseite** am Display: WLAN (mit Netzsuche) und MQTT-Server werden beim ersten Start direkt am Touchscreen eingetragen
- **Aufwecken** durch das Radar (Annäherung) oder durch Berühren des Displays; schnelles Einblenden, nach der Nachlaufzeit sanftes Ausblenden. Die erste Berührung im Ruhezustand weckt nur und löst keine Kachel aus.
- Anwesenheit (Radar) wird an Symcon gemeldet
- **Kopfzeile:** Seitenname links; rechts Temperatur (Variable im Modul wählbar), Uhrzeit und WLAN-Symbol (weiß = verbunden, orange = Symcon nicht erreichbar, rot = kein WLAN). Die Uhrzeit kommt per SNTP (`pool.ntp.org`, Mitteleuropa mit Sommerzeit), ohne Internet von IP-Symcon.

### Einrichtung am Display

Beim ersten Start erscheint die Seite **Einrichtung**:

- **WLAN:** Netz aus der Liste wählen (🔄 sucht erneut) oder den Namen eintippen, dann das Passwort
- **MQTT-Server:** IP-Adresse von IP-Symcon, Port (1883), ggf. Benutzer und Passwort
- **Topic:** muss genauso im Symcon-Modul stehen (Standard `wanddisplay/display1`)
- **Firmware-Update im Browser:** Passwort der Update-Webseite (Benutzer `admin`, leer = ohne Passwort)
- *Speichern* schreibt die Daten in den Flash und startet das Display neu.

Später wieder öffnen: **Kopfzeile 3 Sekunden gedrückt halten** oder auf dem Wartebildschirm *Einrichtung* tippen.
Die Werte im *SDK Configuration Editor* sind nur die Vorbelegung dieser Seite. Gespeicherte Daten löschen: *Erase Flash* in VS Code.

Schriften und Symbole:
- Text in **Montserrat** (TTF, zur Laufzeit gerendert) – Umlaute, °, € usw. werden korrekt angezeigt.
- Symbole aus **Font Awesome 6 Free (Solid)**, rund 2000 Namen inkl. Aliasse. Das Symbol im Modul wird über seinen Font-Awesome-Namen gefunden (z. B. `lightbulb`, `temperature-half`, `droplet`); klassische Symcon-Namen wie `Bulb`, `Temperature`, `Shutter` werden zugeordnet. Symbole, die es nur in Font Awesome Pro gibt, werden weggelassen (Warnung im Log).
- Die Symboltabelle `firmware/main/fa_symbole.h` wird mit `firmware/werkzeuge/fa_tabelle.py` aus `metadata/icons.json` von Font Awesome erzeugt.
- Lizenzen: Montserrat – SIL Open Font License 1.1, Font Awesome Free – Font: SIL OFL 1.1, Symbole: CC BY 4.0 (siehe `firmware/main/schriften/`).

### Bauen mit VS Code

1. Ordner `firmware` in VS Code öffnen (ESP-IDF-Extension, ESP-IDF 5.5).
2. Ziel `esp32p4` wählen, dann *Build*, *Flash* und *Monitor*.
3. Optional unter *SDK Configuration Editor* → **Wanddisplay**: Radar-Pins, Entfernung, Nachlaufzeit, Helligkeit, Ein-/Ausblendzeit, Drehung um 180° (Nachlaufzeit, Helligkeit und Entfernung werden vom Symcon-Modul überschrieben). WLAN und MQTT werden am Display eingerichtet.

### Firmware-Update im Browser

Sobald das Display im WLAN ist, läuft unter `http://<IP-des-Displays>/` eine kleine Webseite (Benutzer `admin`, Passwort aus der Einrichtung). Sie zeigt Version, Build-Datum und aktive Partition.

1. In VS Code *Build* ausführen.
2. Auf der Webseite die Datei `firmware/build/wanddisplay.bin` auswählen und *Hochladen*.
3. Das Display zeigt den Fortschritt, startet neu und die Seite lädt nach etwa 20 s wieder.

Sicherheiten:
- Nur Firmware dieses Projekts wird angenommen (Projektname `wanddisplay` im Kopf der Datei), beschädigte Dateien werden an der Prüfsumme erkannt.
- Die neue Firmware läuft zunächst **auf Probe**: Kommt sie nicht innerhalb von 5 Minuten ins WLAN oder stürzt sie vorher ab, startet der Bootloader wieder die vorherige Version.
- Die Flash-Aufteilung hat dafür zwei Firmware-Bereiche (`ota_0`, `ota_1`, je 8 MB). **Der Wechsel auf diese Aufteilung braucht einmal Flashen per USB**; danach geht alles über den Browser. Die Einrichtung (WLAN, MQTT) bleibt dabei erhalten.

Per Kommandozeile geht es auch:

```powershell
curl.exe -u admin:PASSWORT --data-binary "@build/wanddisplay.bin" http://<IP-des-Displays>/update
```

## IP-Symcon-Modul

> **Neues Projekt:** Hervorgegangen aus [Display_5Zoll_Wand](https://github.com/mordenham-svg/Display_5Zoll_Wand), das unverändert bestehen bleibt. Hier geht es mit dem Editor und neuen Kacheltypen weiter, siehe [Konzept](docs/konzept-editor.md).
> Das Modul hat eigene IDs und das Präfix `P4D`, beide Bibliotheken lassen sich also gleichzeitig in Symcon installieren. Nur dasselbe MQTT-Topic dürfen sie nicht gleichzeitig benutzen.

Ordner `ESP32P4Display/` (IP-Symcon 8).

### Installation

1. In Symcon eine Instanz **MQTT Server** anlegen (Port 1883), falls noch keine existiert.
2. *Module Control* → Hinzufügen → `https://github.com/mordenham-svg/Symcon_ESP32P4_Display`
3. Instanz **ESP32P4Display** anlegen (Alias „Wanddisplay 5 Zoll (ESP32-P4)“); sie hängt sich an den MQTT Server.
4. Im Modul dasselbe Topic eintragen wie im Display (Standard `wanddisplay/display1`).

### Konfiguration im Modul

- **Anzeige:** Nachlaufzeit, Helligkeit, Radar-Entfernung, **Temperatur in der Kopfzeile** (beliebige Variable, wird formatiert angezeigt).
- **Seiten:** Name, Spalten und Zeilen (2–8). Auf dem Display wird zwischen den Seiten gewischt.
- **Kacheln:** Seite, Spalte, Zeile, Breite/Höhe in Zellen, Typ, Beschriftung, Variable, Skript, Symbol, Symbol aktiv, Farbe, Farbe aktiv, Min/Max. *Symbol aktiv* erscheint, solange der Zustand „an“ ist (Bool true bzw. Wert über Min), z. B. Glühbirne aus/an oder Fenster zu/offen; leer = immer *Symbol*.
  Aufbau einer Kachel von oben nach unten: Beschriftung, Symbol, Zustand. Die Beschriftung wird so groß wie möglich dargestellt und bei langem Text automatisch kleiner (bei mehreren Wörtern auch zweizeilig).

| Typ | Verhalten |
|---|---|
| Schalter | Antippen schaltet die Bool-Variable um (über deren Aktion), Farbe aktiv bei „an“ |
| Anzeige | Zeigt den formatierten Wert der Variable (z. B. „21,5 °C“) |
| Taster/Skript | Startet das Skript (`$_IPS['KACHEL']` = Kachel-ID) oder setzt die Variable auf true |
| Dimmer/Wert | Antippen öffnet einen Schieberegler (Min–Max), der Wert geht an die Aktion der Variable. Doppelt antippen: an → Min (aus), aus → Max |

Änderungen an den Variablen gehen sofort ans Display. Das Modul legt außerdem die Variablen **Online** und **Anwesenheit** (Radar) an.

### Editor (Drag & Drop)

Statt Seiten und Kacheln in Listen einzutragen, lässt sich das Display grafisch einrichten:

1. In der Instanz den Bereich **Editor** aufklappen, optional ein **Editor-Passwort** setzen (Benutzer `admin`) und übernehmen.
2. **Editor öffnen** klicken; der Editor öffnet sich in einem neuen Browser-Tab.
3. Seiten erscheinen nebeneinander in Originalgröße (720 × 1280, zoombar). Kacheln ziehen zum Verschieben (auch auf andere Seiten), an den Griffen ziehen zum Vergrößern, anklicken zum Bearbeiten.
4. Unten die **Bibliothek**: alle Variablen und Skripte aus Symcon, nach Raum und Art gefiltert. Ein Eintrag wird per Ziehen oder Klick zur fertig vorbelegten Kachel.
5. **Speichern & senden** (Strg+S) übernimmt das Layout in die Instanz und schickt es sofort ans Display. Rückgängig/Wiederholen mit Strg+Z/Strg+Y.

Der Editor läuft als WebHook `/hook/p4display_<InstanzID>` auf dem Symcon-Port 3777 und ist **nur aus dem Heimnetz** (private IP-Adressen) erreichbar. Technische Details: [docs/editor-schnittstelle.md](docs/editor-schnittstelle.md).

Zum Ausprobieren ohne Symcon: `python firmware/werkzeuge/editor_testserver.py`, dann http://localhost:8765 öffnen (Beispieldaten, Speichern wird nur geprüft).

### MQTT-Topics

| Topic | Richtung | Inhalt |
|---|---|---|
| `<topic>/config` | Symcon → Display | Konfiguration (JSON, retained) |
| `<topic>/wert/<id>` | Symcon → Display | `{"t":"21,5 °C","v":21.5,"an":true}` |
| `<topic>/kopf` | Symcon → Display | `{"temp":"21,5 °C","zeit":1733500000}` (Kopfzeile) |
| `<topic>/aktion/<id>` | Display → Symcon | `toggle`, `1` oder Zahl |
| `<topic>/hallo` | Display → Symcon | Display verbunden, Modul sendet alles neu |
| `<topic>/status` | Display → Symcon | `online` / `offline` (Last Will) |
| `<topic>/anwesenheit` | Display → Symcon | `1` / `0` |

Unter Windows den Projektordner nicht zu tief verschachteln: ESP-IDF scheitert an Pfaden über 260 Zeichen.

Chip-Revision: Standard ist ESP32-P4 Rev. 3.x. Bei älteren Boards (Rev. 1.x) in `firmware/CMakeLists.txt` `P4_REV` auf `1` setzen und *Full Clean* ausführen.

### Anschluss LD2410C (Standardwerte, im Menü änderbar)

| LD2410C | Board (40-Pin-Leiste) |
|---|---|
| VCC | 5V |
| GND | GND |
| TX | GPIO 21 (ESP-RX) |
| RX | GPIO 22 (ESP-TX) |
| OUT | GPIO 24 (optional) |

Die GPIO-Nummern bitte am Aufdruck der Platine prüfen.

> Arbeiten an 230 V nur durch eine Elektrofachkraft.
