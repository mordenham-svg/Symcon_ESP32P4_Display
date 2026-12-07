# Konzept: Editor und Ausbau des Wanddisplays (nach dem Vorbild von Tessera)

Stand: 7. Dezember 2026 · Status: Entwurf zur Abstimmung (ergänzt um Wetter, Energiefluss, Aufwand und die Vorgaben vom 7.12.: alles im Symcon-Modul, bis ca. 50 Displays, nur Heimnetz, Stil der Symcon-Konsole; mehrere Displaytypen und Energie-Dashboard nach Vorlage; Antworten vom 7.12.: Kamera per RTSP, Kalender nur lesen, Medien Sonos + Spotify, zusätzlich die Displayfamilie LCD-X mit 7"/8"/10,1")

## 1. Ziel

Tessera (Home Assistant) zeigt, wie sich ESP32-Touchdisplays bequem pflegen lassen: Displays melden sich selbst, Kacheln werden per Drag-and-drop auf Seiten gezogen, „Speichern & senden“ – fertig. Updates laufen über WLAN.

Dieses Konzept überträgt die Idee auf **IP-Symcon 8** und unser eigenes Wanddisplay. Es wird **nichts von Tessera übernommen** (anderes Ökosystem, ESPHome-Firmware, AGPL-Lizenz); wir bauen auf dem auf, was schon läuft.

## 2. Ausgangslage

Was heute schon funktioniert:

| Bereich | Stand |
|---|---|
| Firmware | ESP-IDF + LVGL auf dem ESP32-P4 (heute nur das 5"-Display, 720 × 1280; weitere Displaytypen kommen, siehe 5.4 und [displaytypen.md](displaytypen.md)), Radar LD2410C, Einrichtungsseite am Display, Kopfzeile mit WLAN/Uhr/Temperatur, Update-Webseite mit Rückfallschutz |
| Raster | Jede Seite hat 2–8 Spalten × 2–8 Zeilen, jede Kachel Position (`x`, `y`) und Größe (`b`, `h`) – **Kachelgrößen gibt es also schon** |
| Kacheltypen | `schalter`, `taster`, `dimmer` (Klick = Regler, Doppelklick = 0/100), `anzeige`; je zwei Symbole (normal/aktiv) und zwei Farben |
| Symcon-Modul | Eigenschaften `Seiten` und `Kacheln` als Listen im Formular, sendet `config` per MQTT, beobachtet Variablen und sendet `wert/<id>`, führt `aktion/<id>` aus |
| Grenzen | max. 16 Seiten, 512 Kachel-IDs, Konfiguration bis 96 KB |

Was fehlt: Die Kacheln werden in einer langen Tabelle mit Spalte/Zeile/Breite/Höhe als Zahlen gepflegt. Man sieht erst am Display, wie es aussieht. Neue Displays und Updates brauchen Handarbeit.

## 3. Überblick

```
┌────────────────────── IP-Symcon 8 ───────────────────────┐
│                                                          │
│  Wanddisplay-Instanz (je Display)                        │
│   ├─ Eigenschaften: Seiten, Kacheln, Topic, …            │
│   ├─ Konsolen-Formular (Editor A) + WebHook (Editor B)   │
│   │     GET  /            Editor-Seite                   │
│   │     GET  /api/layout  Seiten + Kacheln (JSON)        │
│   │     POST /api/layout  speichern → ApplyChanges       │
│   │     GET  /api/objekte Variablen/Skripte (Baum)       │
│   │     GET  /api/symbole Symbolliste (Suche)            │
│   └─ MQTT  ◄──────────────────────────────►  Display     │
│                                                          │
│  Wanddisplay-Konfigurator (neu)                          │
│   └─ listet Displays aus „hallo“, legt Instanzen an,     │
│      startet Firmware-Updates                            │
└──────────────────────────────────────────────────────────┘
```

Das Layout bleibt in den **bestehenden Eigenschaften** `Seiten` und `Kacheln`. Der Editor ist nur eine bequemere Oberfläche dafür; die Tabelle im Formular bleibt als Rückfallebene erhalten.

## 4. Baustein 1 – Editor im Symcon-Modul

### 4.1 Vorgaben und was die Symcon-Konsole kann

**Vorgaben:** Alles läuft in einem Symcon-Modul und wird dort konfiguriert; Zugriff nur im Heimnetz über die Symcon-Konsole; Optik wie die Konsole.

**Grenze der Konsole:** Das Konfigurationsformular eines Moduls besteht aus festen Elementen (Listen, Baum, Auswahlfelder für Variable/Symbol/Farbe, Popup-Dialoge, Bild, Knöpfe …). Eigenes HTML/JavaScript und damit **Drag-and-drop lässt sich darin nicht einbauen**. Ein Knopf kann aber eine Adresse in einem neuen Browser-Tab öffnen (`link`-Parameter des Button-Elements).

Daraus ergeben sich zwei Varianten, die sich kombinieren lassen:

| | **A – Editor im Konsolen-Formular** | **B – Drag-and-drop-Seite aus dem Modul** |
|---|---|---|
| Wo | direkt im Formular der Display-Instanz | eigener Tab, geöffnet über „Editor öffnen“ im Formular; ausgeliefert vom Modul (WebHook auf Port 3777) |
| Optik | automatisch wie die Konsole | nachgebaut im Stil der Konsole (Farben, Schrift, Abstände) |
| Kacheln platzieren | Liste je Seite; Position/Größe über Felder oder Knöpfe (←→↑↓, größer/kleiner); Popup „Kachel bearbeiten“ | ziehen, Größe am Griff, Bibliothek wie Tessera |
| Vorschau | Bild der Seite im Formular, vom Modul als Grafik erzeugt und nach jeder Änderung aktualisiert (Element *Image*; ob SVG direkt geht oder PNG nötig ist, ist zu prüfen) | live im Browser |
| Variable/Symbol/Farbe | Symcon-eigene Auswahlfelder (`SelectVariable`, `SelectIcon`, `SelectColor`) | eigene Suche über den Objektbaum |
| Aufwand | kleiner | größer |

**Entscheidung (7.12.): gleich Variante B.** Der Drag-and-drop-Editor wird vom Modul ausgeliefert und aus dem Formular der Instanz geöffnet. Das Konsolen-Formular behält nur das Nötigste: Topic, Anzeige-Einstellungen, Knopf „Editor öffnen“ und die heutige Kacheltabelle als Rückfallebene. Variante A (Vorschaubild, Popups) entfällt.

**Zugriff:** nur im Heimnetz. Variante A läuft ohnehin in der Konsole (mit deren Anmeldung). Für Variante B prüft der WebHook die Absenderadresse (nur private Netze) und zusätzlich ein Passwort, weil WebHooks in Symcon nicht automatisch geschützt sind.

### 4.2 Bedienung Variante B (Drag-and-drop)

```
┌──────────────┬───────────────────────────┬──────────────────┐
│ Seiten       │   Vorschau (je Displaytyp │ Eigenschaften    │
│  ▸ Start     │   und Ausrichtung, maßst.)│ der Kachel       │
│  ▸ Licht     │  ┌─────┬─────┐            │  Typ   [Dimmer▾] │
│  ▸ Rollos    │  │Decke│Stehl│            │  Text  [Decke  ] │
│  + Seite     │  ├─────┴─────┤            │  Variable [🔍  ] │
│              │  │  Szene    │            │  Symbol  [💡 🔍] │
│ Bausteine    │  ├─────┬─────┤            │  Symbol aktiv    │
│  Schalter    │  │Temp │     │            │  Farbe / aktiv   │
│  Dimmer      │  └─────┴─────┘            │  Min / Max       │
│  Taster      │  Raster: 2 × 3  [±]       │                  │
│  Anzeige     │                           │ [Löschen]        │
│  …           │                           │                  │
├──────────────┴───────────────────────────┴──────────────────┤
│ [Rückgängig]            [Verwerfen]   [Speichern & senden] │
└─────────────────────────────────────────────────────────────┘
```

- **Kacheln ziehen:** aus „Bausteine“ auf ein freies Feld, verschieben per Drag-and-drop, Größe über einen Griff an der Ecke. Kacheln rasten im Raster ein; überlappen ist nicht möglich.
- **Variable wählen:** Suchfeld über den Objektbaum von Symcon (Name, Pfad, ID). Beim Wählen schlägt der Editor Typ, Text, Symbol und Min/Max aus Variablenprofil und Name vor.
- **Symbol wählen:** Suche über die Font-Awesome-Namen, die auch die Firmware kennt (Tabelle `fa_symbole.h`), mit Vorschau.
- **Vorschau:** zeigt Schrift, Symbol, Farben und Kopfzeile so wie das Display (gleiche Schriftgrößenstufen wie `schriften_fuer()`), mit aktuellen Werten aus Symcon.
- **Seiten:** anlegen, umbenennen, Raster ändern, Reihenfolge per Ziehen.
- **Speichern & senden:** schreibt `Seiten`/`Kacheln` in die Instanz (`IPS_SetProperty` + `IPS_ApplyChanges`) und sendet die Konfiguration; das Display baut sofort neu auf.
- Läuft auch auf dem Handy (eine Spalte, Eigenschaften als Bereich von unten).

### 4.3 Bedienung Variante A (Konsolen-Formular)

- Oben: Anzeige-Einstellungen, Kopfzeile, Wetter-/Energiequelle (wie heute).
- Je Seite ein aufklappbarer Bereich (*ExpansionPanel*) mit Name, Raster und **Vorschaubild** der Seite.
- Darunter die Kachelliste der Seite (Typ, Text, Variable, Position, Größe). „Hinzufügen“ setzt die Kachel ins erste freie Feld; Knöpfe verschieben/vergrößern die markierte Kachel, Überlappungen werden abgewiesen.
- „Bearbeiten“ öffnet ein Popup mit allen Einstellungen der Kachel (je nach Typ andere Felder).
- „Speichern & senden“ = Übernehmen in der Konsole; das Display baut sofort neu auf.

### 4.4 Technik

- Variante A: `GetConfigurationForm()` baut das Formular dynamisch je Seite/Kacheltyp; Änderungen laufen über `onChange`/`onClick` in Modulfunktionen, die Vorschau wird mit `UpdateFormField` ausgetauscht.
- Variante B: reines HTML/CSS/JavaScript ohne Build-Werkzeuge, als Datei im Modul (`ESP32P4Display/editor/`), vom Hook ausgeliefert.
- Die Regeln für Größen und Darstellung stehen an einer Stelle im Modul und werden von Vorschau (A und B) gemeinsam genutzt.
- Kachel-IDs bleiben beim Verschieben erhalten (wichtig für `wert/<id>` und `aktion/<id>`).
- Kein neues Konfigurationsformat nötig – das Format von heute (`s`, `x`, `y`, `b`, `h`, `typ`, …) reicht.

### 4.5 Bibliothek (wie bei Tessera)

In Variante B liegt unter den Seiten die **Bibliothek** (in Variante A als Liste/Baum im Popup „Kachel hinzufügen“) mit allem, was auf ein Display passt:

- **Inhalt:** alle Variablen aus Symcon (mit Profil bzw. Darstellung), dazu die eigenen Kacheln des Displays: Uhr, Wetter, Energiefluss, „Gehe zu Seite“, Einstellungen.
- **Einordnung nach Art:** Licht, Schalter, Status (Tür/Fenster/Bewegung), Rollo, Heizung, Szene/Skript, Sensor/Wert, Auswahl, Zahl. Symcon kennt keine festen Gerätearten wie Home Assistant; die Art wird aus Profil/Darstellung, Variablentyp und Aktion abgeleitet und lässt sich je Variable korrigieren.
- **Filter:** nach Art und nach Raum (Raum = übergeordnete Kategorie im Objektbaum), Suche über Name, Pfad und ID, Schalter „Platzierte ausblenden“, Markierung ✓ für Variablen, die schon auf dem Display sind.
- **Ansichten:** „Passend“ (jede Kachel in ihrer üblichen Größe), 1 × 1, 2 × 1, 2 × 2, Liste. Die Kacheln sehen in der Bibliothek so aus wie auf dem Display.
- **Hinzufügen:** ziehen, anklicken (erstes freies Feld der gewählten Seite) oder erst ein leeres Feld anklicken und dann suchen.

### 4.6 Größenabhängige Kacheln

Wie bei Tessera zeigt eine Kachel mehr, je größer sie ist: Licht 1 × 1 nur Schalten, 2 × 1 mit Helligkeitsregler, 2 × 2 zusätzlich Voreinstellungen; Wetter 1 × 1 Symbol und Temperatur, 2 × 1 mit Tagen daneben, größer mit Temperaturkurve. Antippen öffnet bei Bedarf eine **Detailkarte** mit allen Bedienelementen. Editor-Vorschau und Firmware müssen dieselben Regeln verwenden.

## 5. Baustein 2 – Displays verwalten

### 5.1 Automatisch finden

- Die Firmware erweitert die Nachricht `hallo` um Angaben zum Gerät:
  `{"name":"Wanddisplay","version":"…","ip":"192.168.2.213","mac":"…","modell":"lcd5"}` (`"lcd5"`, `"lcd4b"`, `"lcd7"`, `"lcd8"` oder `"lcd10"`, siehe 5.4).
- Neues Modul **Wanddisplay-Konfigurator** (Symcon-Konfigurator) abonniert `wanddisplay/+/hallo` und listet alle Displays mit Topic, IP, Version und ob schon eine Instanz existiert; „Erstellen“ legt die Wanddisplay-Instanz mit passendem Topic an.

### 5.2 Viele Displays (bis ca. 50, ohne feste Grenze)

- **Je Display eine Instanz** mit eigenem Topic (`wanddisplay/<name>`); der **Konfigurator** (5.1) ist damit Pflicht und kommt früh.
- **Gemeinsame Daten nur einmal:** Wetter und Kopfzeilen-Temperatur werden einmal auf ein gemeinsames Topic (`wanddisplay/alle/wetter`, retained) gesendet und von allen Displays abonniert – nicht 50-mal.
- **Seiten wiederverwenden:** Seiten als **Vorlagen** speichern und in andere Displays kopieren (z. B. „Wetter + Energie“ auf allen Displays), oder ein Display komplett duplizieren und anpassen.
- **Last:** Jede Instanz beobachtet nur ihre eigenen Variablen; das Energiefluss-Paket wird einmal berechnet und für alle Displays mit Energiekachel gemeinsam gesendet.
- **Übersicht im Konfigurator:** Name, Raum, IP, Version, online/offline, letzte Anwesenheit.

### 5.3 Firmware-Update aus Symcon

- In der Wanddisplay-Instanz: Feld für das Update-Passwort und Knopf **„Firmware aktualisieren …“** (Datei hochladen) oder „Version aus Ordner X“.
- Das Modul sendet die `.bin` per HTTP an `http://<ip>/update` (die Schnittstelle gibt es schon) und zeigt das Ergebnis; nach dem Neustart meldet `hallo` die neue Version. Das Modul prüft vorher, dass die Datei zum `modell` des Displays passt (5.4).
- Im Konfigurator: Versionen aller Displays auf einen Blick, „alle aktualisieren“ – nacheinander, damit nicht 50 Displays gleichzeitig neu starten.

### 5.4 Displaytypen

**Entscheidung (7.12.):** Es gibt zwei Boards mit ESP32-P4 (LCD-5 und LCD-4B, Tabelle unten) und zusätzlich die Familie **ESP32-P4-WIFI6-Touch-LCD-X** mit 7", 8" und 10,1" (Kennungen `lcd7`, `lcd8`, `lcd10`; <https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-X>). Die LCD-X-Boards haben dieselbe Plattform (ESP32-P4, C6-WLAN, 32 MB PSRAM, 40-Pin-Leiste, MIPI-CSI), aber größere Displays. Alle drei Panels sind nativ hochkant: 7" 720 × 1280 (ILI9881C), 8" und 10,1" 800 × 1280 (JD9365); eine gemeinsame Hauptplatine, ein gemeinsames BSP `waveshare/esp32_p4_wifi6_touch_lcd_x` (Größe per Kconfig). Achtung: das BSP verlangt ESP-IDF ≥ 5.5 (wir nutzen 5.4) – entweder IDF-Wechsel oder Treiber direkt einbinden. Details je Typ in [displaytypen.md](displaytypen.md).

| Kennung | Anzeige | Ausrichtung |
|---|---|---|
| `lcd5` | 5", 720 × 1280 | hoch |
| `lcd4b` | 4", 720 × 720 | quadratisch |
| `lcd7` | 7", 720 × 1280 | Standard quer (1280 × 720) |
| `lcd8` | 8", 800 × 1280 | Standard quer (1280 × 800) |
| `lcd10` | 10,1", 800 × 1280 | Standard quer (1280 × 800) |

- **Ausrichtung hoch/quer** ist eine Eigenschaft je Display (nicht je Typ): Die großen Displays werden teils quer genutzt. Der Editor zeigt die Vorschau im Querformat, das Raster gilt für die gedrehte Fläche; die Firmware dreht Anzeige und Touch per LVGL-Softwaredrehung (PPA-Beschleunigung zu prüfen, siehe displaytypen.md).
- **Gehäuse:** Die großen Displays haben M2.5-Gewinde auf der Rückseite; Befestigung über Wand- oder Tischhalter (Details in displaytypen.md).

Die folgende Tabelle gilt für die beiden bisherigen Boards:

| | **ESP32-P4-WIFI6-Touch-LCD-5** (vorhanden) | **ESP32-P4-WIFI6-Touch-LCD-4B** (neu) |
|---|---|---|
| Kennung im `hallo` | `"modell":"lcd5"` | `"modell":"lcd4b"` |
| Anzeige | 5", 720 × 1280 hochkant | 4", 720 × 720 quadratisch, IPS, 2-lane MIPI-DSI |
| Display-Treiber | HX8394 | ST7703 (laut Espressif-Registry) |
| BSP | `waveshare/esp32_p4_wifi6_touch_lcd_5` | `waveshare/esp32_p4_wifi6_touch_lcd_4b` |
| Touch | wie heute (BSP) | GT911, I2C SDA 7 / SCL 8, RST 23 |
| Backlight | BSP | BL_EN GPIO 33, PWM GPIO 26 |
| Speicher | wie heute | 32 MB PSRAM, 32 MB Flash |
| Sonstiges | – | Audio ES8311/ES7210, Kamera (CSI) |
| Radar LD2410C | GPIO 21/22 (40-Pin-Leiste) | Erweiterungsleiste P3 (2,0 mm Raster): ESP-RX = GPIO 3, ESP-TX = GPIO 2, OUT = GPIO 4, 5 V/GND von P3 |
| Einbau | eigenes Gehäuse (wie geplant) | Bauform für 86er-Unterputzdosen (Lochabstand 60 mm wie deutsche UP-Dose – **noch am Gerät prüfen**); eigenes Gehäuse/Rahmen später |

- **P3 am 4B:** 3V3, 5V, GND, GPIO 2–5, GPIO 7/8 (I2C, vom Touch belegt), GPIO 20–22, GPIO 37/38. **GPIO 20 und 22 sind mit dem ESP32-C6 (WLAN) geteilt** und deshalb für das Radar tabu; auch GPIO 21 wird gemieden. Radar-TX geht an ESP-RX (GPIO 3), Radar-RX an ESP-TX (GPIO 2). Pinbelegung vor dem Bau am Gerät gegenprüfen.
- Quelle: <https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4B>

**Konsequenzen**

- **Eine Firmware-Quelle, mehrere Build-Varianten.** Eine Kconfig-Auswahl „Board“ legt BSP, Auflösung und Radar-Standardpins fest (Pins bleiben in der Einrichtungsseite änderbar). Ergebnis ist je Board eine `.bin`-Datei (lcd5, lcd4b, lcd7, lcd8, lcd10).
- **OTA prüft das Board:** Die Update-Schnittstelle lehnt eine Datei ab, die nicht zum Board passt (Kennung im Image, Abgleich mit `modell`); das Modul prüft zusätzlich vor dem Senden (5.3).
- **Modul:** neue Eigenschaften „Displaytyp“ (`lcd5` / `lcd4b` / `lcd7` / `lcd8` / `lcd10`), vorbelegt aus dem `hallo` des Displays bzw. vom Konfigurator beim Anlegen, und „Ausrichtung“ (hoch / quer).
- **Editor:** Vorschau in der Auflösung des Displaytyps (720 × 1280, 720 × 720, bei den großen Displays je nach Ausrichtung auch quer). Raster bleibt 2–8 × 2–8; bei den großen Displays ist ein größeres Raster zu prüfen. Die Schriftstufen gelten für lcd5/lcd4b, weil die Breite gleich ist (720); für die großen Displays sind eigene Stufen zu prüfen.
- **Kacheln:** Größenregeln (4.6, Abschnitt 6) gelten je Zellgröße; auf dem quadratischen Display sind die Zellen bei gleichem Raster niedriger. Reicht der Platz nicht, zeigt die Kachel die kleinere Darstellung (siehe 6.2).
- **Vorlagen/Seiten** lassen sich nur zwischen gleichen Typen 1:1 kopieren; bei unterschiedlichem Typ erscheint ein Hinweis, dass Raster und Positionen geprüft werden müssen.
- **Gehäuse:** Der 4B braucht ein eigenes Gehäuse bzw. einen Rahmen (später); die großen Displays nutzen die M2.5-Gewinde (siehe oben).

## 6. Baustein 3 – Kacheltypen

| Typ | Darstellung je nach Größe | Bedienung | Symcon-Seite |
|---|---|---|---|
| `schalter`, `taster`, `dimmer` | gibt es schon; künftig mit Regler auf der Kachel ab 2 × 1 | Klick schaltet, Halten/Doppelklick wie heute | Variable bzw. Skript |
| `licht` | Schalter + Helligkeit, ab 2 × 2 Voreinstellungen | Regler auf der Kachel, Karte mit Farbe (falls vorhanden) | Schalt- und Helligkeitsvariable |
| `rollo` | Position in %, ab 2 × 1 Tasten auf/stopp/ab | Tasten oder Regler | Variable mit Rollo-Profil/-Darstellung |
| `heizung` | Ist groß, Soll klein, ab 2 × 1 −/+ | −/+ in 0,5-Schritten, Karte mit Modus | Soll-, Ist- und ggf. Modus-Variable |
| `szene` | wie Taster, kurz hervorgehoben | Klick löst aus | Skript oder Variable |
| `status` | Tür/Fenster/Bewegung mit passendem Symbol | – | Bool-Variable |
| `wert` | Zahl, Ring, Skala oder LCD-Balken, Farbe nach Schwellen | – | Variable, Min/Max, Schwellen |
| `auswahl` | aktueller Wert | Karte mit Liste | Profil mit Assoziationen |
| `verlauf` | allgemeine Linie der letzten Stunden/Tage (beliebige Variable) | Karte mit großem Verlauf | Archiv (`AC_GetLoggedValues`), Modul sendet verdichtete Punkte |
| `leistung` | Tageslinie in kW, Flächen PV/Akku, Haus gestrichelt (6.2) | Antippen = Karte | Archiv, Modul berechnet |
| `balken` | Stundenbalken des Tages, optional gestapelt, mit Tagessumme (Strom, Gas, Wasser, beliebig; 6.2) | Antippen = Karte mit Tageswahl | Zähler-Variablen im Archiv, Modul aggregiert stündlich |
| `summen` | Tabelle Quelle / Energie heute mit Farbfeld (6.2) | – | Zähler-Variablen im Archiv |
| `uhr` | digital, analog | – | Uhrzeit des Displays (SNTP) |
| `seite` | „Gehe zu Seite n“ | Klick wechselt die Seite | – |
| `wetter` | siehe 6.1 | Karte mit Tagen/Stunden | Modul „Wetter“ |
| `energie` (Fluss) | Kreise mit laufenden Punkten, siehe 6.2 | Kreis antippen = Verlauf; Umschalter W / kWh | zugeordnete Variablen |

Weitere Typen (Kamera, Kalender, Medien usw.) und die Gesamtübersicht stehen in 6.3–6.5; Einzelheiten je Gruppe in [docs/kacheln/](kacheln/).

Später/optional: Nachtmodus, Bildschirmschoner, Nachttischuhr, Sonne (Auf-/Untergang).

Firmware-seitig wird je Typ eine eigene Zeichen- und Bedienfunktion ergänzt; das Konfigurationsformat bekommt nur zusätzliche Felder (`v` bleibt 1, unbekannte Felder werden ignoriert). Achtung: Die heutige Firmware macht aus einem unbekannten Typ einen `schalter`; das wird im ersten Schritt auf `anzeige` geändert, damit ein Display mit älterer Firmware neue Kacheln nur anzeigt statt sie falsch zu bedienen.

### 6.1 Wetter aus der Google Weather API

**Entscheidung:** Quelle ist die Weather API der Google Maps Platform (aktuelles Wetter, Tagesvorhersage, Stundenvorhersage, Texte auf Deutsch).

- **Neues Modul „Wetter“** in dieser Bibliothek: fragt die API per Timer ab, nicht das Display. Ein Abruf gilt für alle Displays; der API-Schlüssel liegt nur in Symcon.
- **Intervalle:** aktuelles Wetter alle 15 min (≈ 2.900 Abrufe/Monat), Tages- und Stundenvorhersage je stündlich (≈ 1.450/Monat), zusammen ≈ 4.300 im Monat. Laut Google hat die Preisstufe „Essentials“ 10.000 kostenlose Abrufe je SKU und Monat – vor dem Start im Preisblatt der Weather API prüfen.
- **Voraussetzung:** Google-Cloud-Projekt mit Zahlungsmittel und API-Schlüssel (auch im kostenlosen Bereich). Standort (Breite/Länge) im Modul.
- **In Symcon:** Werte für „jetzt“ als Variablen (Temperatur, gefühlt, Zustand, Feuchte, Wind, Druck, Regenwahrscheinlichkeit), damit sie auch anderweitig nutzbar sind; die Vorhersage als JSON-Attribut.
- **Zum Display:** eigenes Topic `wetter` (retained) mit „jetzt“, bis zu 7 Tagen (Tag, Symbol, Max/Min, Regen % und mm) und 24 Stunden. Die Wetterzustände von Google werden im Modul auf eine feste Symbolliste (Font Awesome) abgebildet.
- **Kachel:** 1 × 1 Symbol + Temperatur; 2 × 1 dazu bis zu 5 Tage; ab 2 × 2 Tagesvorhersage mit Temperaturkurve und Regenbalken oder Stundenvorhersage als Kurve. Antippen = Karte mit Umschalter Tage/Stunden. Die Kopfzeile kann Wettersymbol und Temperatur zeigen.
- **Tauschbar:** Die Abfrage steckt in einer eigenen Klasse; Open-Meteo (ohne Konto, Daten u. a. vom DWD) kann als zweite Quelle ergänzt werden.

### 6.2 Energie-Dashboard (Hausverbrauch)

**Entscheidung:** Das Energie-Dashboard wird nach der Vorlage des vom Nutzer gelieferten Screenshots gebaut. Es besteht aus mehreren Kacheltypen, die einzeln auf Seiten gesetzt werden. Alle Werte kommen als Variablen aus Symcon; im Editor werden sie den Kacheln zugeordnet. Tages- und Stundenwerte stammen aus dem **Symcon-Archiv** (Zähler-Variablen, stündlich aggregiert) und werden **vom Modul berechnet, nicht vom Display**; das Display bekommt nur fertige Zahlenreihen. Technische Details (Datenformate, Topics, Berechnung, Zeichnen) stehen in [energie-kacheln.md](energie-kacheln.md).

| Karte der Vorlage | Kacheltyp | Inhalt | Mindestgröße |
|---|---|---|---|
| Energieverteilung | `energie` (Fluss) | Kreise mit Linien und laufenden Punkten, umschaltbar Leistung jetzt (W) / Tagessumme (kWh) | 2 × 2 |
| Summen | `summen` | Tabelle Quelle / Energie heute mit Farbfeld | 2 × 1 |
| Leistungsprofil | `leistung` | Tageslinie in kW: PV (gelb) über 0, Akku (türkis) unter 0, Haus gestrichelt | 2 × 1 |
| Strom | `balken` (gestapelt) | Stundenbalken in kWh, Tagessumme als Plakette oben rechts | 2 × 1 |
| Gasverbrauch | `balken` | Stundenbalken in m³ (rot/bordeaux), Tagessumme | 2 × 1 |
| Wasserverbrauch | `balken` | Stundenbalken in m³ (hellblau), Tagessumme | 2 × 1 |

`verlauf` bleibt der allgemeine Verlauf für beliebige Variablen; `balken` ist ebenfalls allgemein (Strom, Gas, Wasser oder jede Zählervariable).

**Energieverteilung (`energie`)**

| Kreis | Variable(n) | Hinweis |
|---|---|---|
| CO₂-neutral | Zähler/Anteil in kWh | Anteil aus PV (und Akku-PV), im Modul berechnet oder eigene Variable |
| Solar (PV) | Leistung (W), Tageszähler (kWh) | |
| Gas | Zähler (m³) | |
| Netz | Leistung bzw. Zähler Bezug / Einspeisung | Vorzeichen einstellbar (+ Bezug / − Einspeisung) oder zwei getrennte Variablen; Anzeige Bezug ← / Einspeisung → in kWh |
| Haus (Mitte) | Leistung, Tagesverbrauch (kWh) | fehlt sie, rechnet das Modul Haus = Netz + PV + Akku-Entladung − Einspeisung − Akku-Laden; Ring farbig anteilig nach Quelle: Netz blau, PV gelb, Akku türkis |
| Batterie | Leistung, Ladestand %, Zähler geladen ↓ / entladen ↑ (kWh) | Laden/Entladen über das Vorzeichen, einstellbar |
| Wasser | Zähler (m³) | |
| Verbraucher | bis zu 4 Variablen (optional) | mit eigenem Namen und Symbol |

- **Linien mit laufenden Punkten** zwischen den Kreisen; Geschwindigkeit folgt der Leistung, Richtung nach Vorzeichen. Fehlende Kreise (z. B. kein Akku, kein Gas) werden weggelassen.
- **Umschaltbar:** „Jetzt“ zeigt Leistung in W, „Heute“ die Tagessumme in kWh (Gas/Wasser in m³). Umschalter auf der Kachel; Vorgabe im Editor einstellbar.
- **Datenrate:** Leistungswerte ändern sich ständig; das Modul sendet höchstens ca. 1× pro Sekunde und nur bei Änderung über einer Schwelle (z. B. 10 W). Tageswerte ca. alle 1–5 min.
- **Verhalten nach Größe:** unter 2 × 2 nur Haus und Netz als Zahlen (bzw. gar nicht platzierbar, siehe Mindestgröße); 2 × 2 Kreise ohne Beschriftungsdetails; ab 3 × 3 alle Kreise mit Beschriftung und Umschalter. Antippen eines Kreises = Verlauf dieses Werts aus dem Archiv (wenn archiviert).

**Summen (`summen`)**

- Zeilen: PV gesamt, Batterie gesamt, Netz gesamt, Gas gesamt, Wasser gesamt – je Farbfeld, Name und Energie heute (kWh bzw. m³). Zeilen sind im Editor wählbar und umbenennbar.
- 2 × 1: nur die Kopfzeilen mit den größten Werten; ab 2 × 2 alle Zeilen.

**Leistungsprofil (`leistung`)**

- Liniendiagramm des Tages in kW, Zeit 0–24 Uhr. Flächen: PV (gelb) über 0, Batterie (türkis) unter 0 (Laden/Entladen); Hausverbrauch als gestrichelte Linie. Aufgelöst in 5–15-min-Schritten (aus dem Archiv, vom Modul verdichtet).
- Ab 2 × 1 (flach, ohne Achsenbeschriftung); ab 2 × 2 mit Achsen und Legende.

**Balken (`balken`)**

- Stundenbalken des Tages (24 Werte). Gestapelt (optional): **oben** Bezug (blau), PV (gelb), Akku-Entladung (türkis); **unten** Einspeisung (lila), Akku-Ladung (rosa). Tagessumme als Plakette oben rechts.
- Ungestapelt für Gas (m³, rot/bordeaux) und Wasser (m³, hellblau) sowie jede andere Zählervariable.
- Ab 2 × 1; ab 2 × 2 mit Achsen, Antippen = Karte mit Tageswahl (Vortage).

**Farben und Daten**

- Farben fest wie in der Vorlage: Netz blau, PV gelb, Akku-Entladung türkis, Einspeisung lila, Akku-Ladung rosa, Gas rot/bordeaux, Wasser hellblau; im Editor je Kachel änderbar.
- **Stundenwerte** = Differenz der Zähler-Variable je Stunde aus dem Archiv (`AC_GetAggregatedValues` bzw. `AC_GetLoggedValues`), im Modul berechnet und je Kachel als Reihe gesendet; Aktualisierung zur vollen Stunde und bei Tagesbeginn, laufende Stunde alle paar Minuten.
- Das Display führt keine Archivabfragen aus. Gemeinsame Energiedaten werden wie in 5.2 einmal berechnet und für alle Displays gesendet.

**Auf dem 720 × 720-Display (4B)**

- Die Kacheln brauchen dieselben Mindestgrößen, die Zellen sind bei gleichem Raster aber niedriger (quadratische Fläche statt hochkant). Daher: Energieverteilung auf einer eigenen Seite im Raster 2 × 2 oder 3 × 3 (also etwa quadratisch); Balken und Leistungsprofil als 2 × 1 untereinander (nicht mehr als 3 Karten je Seite). Der Editor warnt, wenn eine Kachel auf dem gewählten Displaytyp die Mindestgröße unterschreitet oder Beschriftungen überlappen würden.

Ergänzungen aus dem Abgleich mit Tessera ([kacheln/verlauf-energie-wetter.md](kacheln/verlauf-energie-wetter.md)): Kreise „Andere“ (Zusammenfassung kleiner Verbraucher) und „Nicht erfasst“ (Haus minus Summe der Verbraucher), wahlweise Pfeile statt laufender Punkte, Fluss auch hochkant gedreht.

### 6.3 Gemeinsame Bedienmuster (für alle Kacheln)

Aus der Auswertung aller Tessera-Kacheltypen ([kacheln/steuerung.md](kacheln/steuerung.md), [kacheln/info-und-medien.md](kacheln/info-und-medien.md)):

- **Tippen** löst die Hauptaktion aus (schalten, Szene starten); bei Kacheln ohne eindeutige Aktion (Heizung, Rollo, Medien) öffnet Tippen die Karte. Je Kachel einstellbar: *automatisch / nur ansehen / Aktion*.
- **Halten** öffnet immer die **Detailkarte** (Licht: Helligkeit, Farbe, Voreinstellungen; Heizung: Soll, Modus; Rollo: Position, Lamellen).
- **Verlaufskarte für jede Wert-, Status- und Schalterkachel** mit 1 h / 24 h / 1 Woche, Min/Max mit Zeitpunkt, bei Bool-Werten als Zeitleiste mit Dauer und Anzahl – ein allgemeiner Baustein statt nur der Typ `verlauf`.
- **Regler direkt auf der Kachel** ab 2 × 1 (Licht, Rollo, Lüfter), Voreinstellungen als Farbpunkte.
- Kopfzeile mit Seitenname, Temperatur, Uhrzeit; Seitenpunkte und Pfeile unten; Meldungen „lädt …“ / „kein Verlauf“.
- Kacheln mit Live-Daten (Energie, Kamera, Uhr mit Sekunden) aktualisieren nur, solange sie sichtbar sind und das Display wach ist.

### 6.4 Kamera und Kalender

**Kamera** ([kacheln/kamera.md](kacheln/kamera.md)):
- **Entscheidung (7.12.): Quelle ist RTSP** („normaler Stream“; die Kameras liefern vermutlich H.264, eine Snapshot-URL ist unbekannt). Weil der P4 H.264 nur in Software dekodiert und das WLAN begrenzt ist, geht RTSP **nicht direkt ans Display**, sondern über **go2rtc** im Heimnetz (Docker oder Windows-Dienst). Annahme: go2rtc ist damit **Voraussetzung für die Kamera** (offene Frage 5 in Abschnitt 9). RTSP-Adressen und Zugangsdaten stehen nur in go2rtc bzw. Symcon, nie am Display.
- **Stufe 1 – Standbild:** go2rtc liefert aus dem RTSP-Stream das Einzelbild (Snapshot-API `frame.jpeg`; alternativ ffmpeg). Das Modul holt es, verkleinert es (PHP-GD) auf Kachelgröße und stellt es über den WebHook bereit; das Display lädt es per HTTP alle 5–30 s, nur solange die Seite sichtbar ist. MQTT nur für Steuerung, nicht für Bilder. 6–9 Tage.
- **Stufe 2 – Klingel und live:** Ein Symcon-Ereignis (Türklingel) schickt `kamera/zeige`; das Display wacht auf und zeigt die Kamera ca. 60 s im Vollbild als **MJPEG, von go2rtc aus dem RTSP-Stream erzeugt**; über den Symcon-Hook allein nur ca. 2–4 Bilder/s. 6–9 Tage.
- **Stufe 3 – RTSP/H.264 direkt am Display:** weiterhin nicht empfohlen (P4 dekodiert H.264 nur in Software, H.265 gar nicht; WLAN über den C6 ca. 30 Mbit/s). Für die großen Displays (LCD-X, mehr Platz für Bild) mit Software-H.264 später ggf. prüfen.
- Der Hardware-JPEG-Decoder des P4 ist schnell genug; Engpass ist das WLAN. Vor Stufe 2 Durchsatz am Gerät messen.

**Kalender** ([kacheln/kalender.md](kacheln/kalender.md)):
- **Entscheidung (7.12.): nur lesen.** Damit gilt nur Stufe 1; die Google Calendar API (Stufe 2) entfällt aus dem Plan und bleibt nur als Option erwähnt (falls später doch Termine am Display angelegt werden sollen).
- **Stufe 1 – iCal:** neues Modul „Kalender“ liest die **geheime iCal-Adresse** (keine Google-Cloud nötig), expandiert Wiederholungen für N Tage und sendet ein gemeinsames, retained Topic `wanddisplay/kalender/<kennung>` für alle Displays. Funktioniert genauso mit iCloud, Nextcloud, Outlook. 8–11 Tage inkl. Kachel.
- **To-do-Listen** als eigene Kachel `aufgaben`, zuerst mit einer Symcon-eigenen Liste (Google Tasks würde die API brauchen, entfällt mit der Entscheidung „nur lesen“ bzw. nur als Option).
- Kachel: 1 × 1 nächster Termin mit Fortschritt, 2 × 1 heute/morgen, 2 × 2 Liste, Woche ab 4 × 3 (5") bzw. 4 × 4 (4B); Tippen = Termin-Karte.

### 6.5 Gesamtübersicht aller Kacheltypen

| Gruppe | Typen | Priorität | Aufwand (Tage) | Einzelheiten |
|---|---|---|---|---|
| Steuerung Kern | `licht`, `schalter`, `rollo`, `heizung` | hoch | ≈ 15 | [steuerung.md](kacheln/steuerung.md) |
| Info Kern | `szene`/`taster`, `status`, `wert` (Sensor mit Stilen Zahl/Ring/Mini-Graph), Verlaufskarte | hoch | 8–10 | [info-und-medien.md](kacheln/info-und-medien.md), [verlauf-energie-wetter.md](kacheln/verlauf-energie-wetter.md) |
| Wetter, Uhr | `wetter` (Anzeigeart wählbar), `uhr` | hoch | 7–11 | 6.1, [verlauf-energie-wetter.md](kacheln/verlauf-energie-wetter.md) |
| Energie | `energie`, `summen`, `leistung`, `balken` | hoch | 12–20 | 6.2, [energie-kacheln.md](energie-kacheln.md) |
| Medien | `medien` (**Sonos + Spotify**, Cover als JPEG; Entscheidung 7.12.) | hoch/mittel | 9–11 (nur Sonos, ohne Cover) bis 17–22 (mit Cover und Spotify) | [medien-sonos-spotify.md](kacheln/medien-sonos-spotify.md), [info-und-medien.md](kacheln/info-und-medien.md) |
| Kamera | `kamera` Stufe 1 + 2 (RTSP über go2rtc) | mittel | 12–18 | [kamera.md](kacheln/kamera.md) |
| Kalender | `kalender` Stufe 1 (nur lesen, iCal), `aufgaben` | mittel | 8–11 (+ To-do 3–5) | [kalender.md](kacheln/kalender.md) |
| Werte setzen | `zahl` (−/+), `auswahl`, `seite` | mittel | 5–7 | [info-und-medien.md](kacheln/info-und-medien.md) |
| Erweiterte Steuerung | Warmwasser, Tor, Schloss, Alarm | mittel | 7 | [steuerung.md](kacheln/steuerung.md) |
| Personen | `person` (Anwesenheit, Foto-Kreise) – keine Landkarte | mittel | 1–2 | [info-und-medien.md](kacheln/info-und-medien.md) |
| Selten | Lüfter, Befeuchter, Staubsauger, Fernbedienung, Timer, Texteingabe, Text/Template | niedrig | je 1–4 | beide Dateien |

Hinweis: Die detaillierte Planung des Energie-Dashboards ([energie-kacheln.md](energie-kacheln.md)) kommt mit allen Extras (Prüf-Schnittstelle, gemeinsames Topic, Vorschau im Editor) auf rund 30 Tage; 12–20 gilt für Fluss, Summen, Leistung und Balken ohne Extras. Symcon-Profil- und Darstellungsnamen in den Rechercheergebnissen sind teils aus dem Gedächtnis und vor der Umsetzung gegen die Symcon-8-Doku zu prüfen.

## 7. Aufwand

Schätzung in Personentagen für erfahrene Entwicklung inkl. Test am echten Display. Zum Vergleich: Tessera hat rund 16 MB Quellcode (davon ca. 4,9 MB C++-Firmware und 4,3 MB TypeScript/Vue-Editor) und über 2.300 Commits; unser Projekt hat heute ca. 2.800 Zeilen. Ziel ist daher **nicht** der volle Umfang von Tessera, sondern ein Kern im Stil der Vorlage für dieses eine Board.

| Baustein | Inhalt | Tage |
|---|---|---|
| Grundlage Firmware | größenabhängige Kacheln, Detailkarten, Kopfzeile mit Wetter, Seitenpunkte und Wischen, helles/dunkles Design | 10–15 |
| Bibliothek in Symcon | Variablen einlesen, Art ableiten, Räume, Suche/Filter | 4–6 |
| Editor (Variante B) | Seiten nebeneinander, Drag-and-drop, Größe per Griff, Bibliothek, Rückgängig, displaygetreue Vorschau im Konsolen-Stil | 15–22 |
| Einfache Kacheln | Schalter, Taster/Szene, Status, Wert, Auswahl, Zahl, Seite, Uhr | 8–12 |
| Mittlere Kacheln | Licht, Rollo, Heizung | 7–10 |
| Wetter | Modul mit Google Weather API, Kachel in allen Größen, Karte | 6–9 |
| Energie-Dashboard | Fluss mit laufenden Punkten und Umschalter, Summen, Leistungsprofil, Stundenbalken (gestapelt), Zuordnung im Editor, Archiv-Aggregation im Modul, Drosselung (6.2, [energie-kacheln.md](energie-kacheln.md)) | 12–20 |
| Verlaufskarte | Archivdaten, Karte für jede Wert-/Status-/Schalterkachel (1 h/24 h/Woche, Zeitleiste) und allgemeiner `verlauf` | 5–7 |
| Board-Varianten 4B + LCD-X | Firmware-Builds (Kconfig, BSP, Pins, OTA-Prüfung) für 4B sowie lcd7/lcd8/lcd10, quadratisches und Querformat-Layout, Ausrichtung hoch/quer, Editor/Modul (Displaytyp, Vorschau), Test an den Geräten (Schätzung, mit den Auflösungen aus [displaytypen.md](displaytypen.md) zu prüfen) | 6–10 |
| Verwaltung | Konfigurator, Vorlagen/Duplizieren, gemeinsame Topics, Firmware-Update für viele Displays | 5–8 |
| Konsolen-Formular | Topic, Anzeige, „Editor öffnen“, Kacheltabelle als Rückfall | 1–2 |
| **Summe Kern** | | **≈ 81–126** |

(Gegenüber dem ersten Entwurf: Energie 4–6 → 12–20 Tage, Verlauf 3–5 → 5–7, neu Board-Varianten 4B + LCD-X 6–10 Tage; vorher nur 4B mit 4–7 Tagen.)

**Ausbau nach dem Kern** (6.4, 6.5):

| Baustein | Tage |
|---|---|
| Kamera Stufe 1 (Standbild) + Stufe 2 (Klingel, live), RTSP über go2rtc | 12–18 |
| Kalender Stufe 1 (iCal-Modul + Kachel, nur lesen), To-do-Kachel | 11–16 |
| Medien Sonos + Spotify mit Cover ([medien-sonos-spotify.md](kacheln/medien-sonos-spotify.md)) | 17–22 |
| Erweiterte Steuerung (Warmwasser, Tor, Schloss, Alarm), Person | 8–9 |
| Nachtmodus/Bildschirmschoner, Gehäuse/Rahmen 4B, Halter für die großen Displays | 3–5 + Gehäuse |

(Kalender Stufe 2, Google API mit Termine anlegen, 6–9 Tage, ist mit der Entscheidung „nur lesen“ aus dem Plan genommen.)

Bewusst weggelassen: weitere Boards über die Displaytypen aus 5.4 hinaus, Landkarte, RTSP/H.264 direkt am Display (für die großen Displays später ggf. prüfen), Google Calendar API, mehrere Sprachen, Plugins, Sprachsteuerung, Anrufe.

## 8. Reihenfolge (nächste Schritte)

| Etappe | Inhalt | Ergebnis | Stand |
|---|---|---|---|
| 1 | Drag-and-drop-Editor mit Bibliothek, aus der Konsole geöffnet | Pflege wie bei Tessera | **fertig**, Test in Symcon offen |
| 2 | Board-Varianten 4B und LCD-X (lcd7/lcd8/lcd10): weitere Builds, `modell` im `hallo`, Displaytyp und Ausrichtung in Modul/Editor | alle Displaytypen | 4B: Modul/Editor fertig, Firmware in Arbeit, Test am 4B wenn Gerät da; LCD-X: Auflösungen klären ([displaytypen.md](displaytypen.md)) |
| 3 | Grundlage Firmware: größenabhängige Kacheln, **Tippen/Halten + Detailkarten**, Seitenpunkte, Design, Typ-Fallback `anzeige` | heutige Kacheln wie in der Vorlage | |
| 4 | Kern-Kacheln: Licht, Schalter, Rollo, Heizung, Szene, Status, Wert, **Verlaufskarte** | Kachelsatz für alle Räume | |
| 5 | Wetter (Google) und Energie-Dashboard (Fluss, Summen, Leistung, Balken) | die Dashboard-Bilder | |
| 6 | Kalender Stufe 1 (iCal, nur lesen) und Kamera Stufe 1 (Standbild aus RTSP über go2rtc) | Termine und Kamerabild an der Wand | |
| 7 | Kamera Stufe 2 (Klingel blendet ein, live), Medien (Sonos + Spotify), Person | Türklingel und Musik | |
| 8 | Konfigurator, Vorlagen, Firmware-Update für alle Displays; danach Schloss/Alarm usw. nach Bedarf | Komfort für viele Displays | |

Jede Etappe ist für sich nutzbar und wird am echten Display und in Symcon getestet, bevor die nächste beginnt.

## 9. Entscheidungen und offene Fragen

Entschieden:
- Wetter kommt aus der **Google Weather API**, abgefragt von einem Symcon-Modul (6.1).
- Energie: **alle Werte als Symcon-Variablen**, im Editor zugeordnet; Tages-/Stundenwerte aus dem Archiv, vom Modul berechnet (6.2).
- **Displaytypen:** ESP32-P4-WIFI6-Touch-LCD-5 (720 × 1280), -4B (720 × 720) und die Familie LCD-X mit 7", 8", 10,1" (`lcd7`, `lcd8`, `lcd10`, teils quer); eine Firmware-Quelle, je Board ein Build, Ausrichtung hoch/quer je Display (5.4, [displaytypen.md](displaytypen.md)).
- **Kamera (7.12.):** Quelle RTSP, über go2rtc als Brücke (Standbild `frame.jpeg`, live MJPEG); Zugangsdaten nie am Display (6.4).
- **Kalender (7.12.):** nur lesen → nur iCal (Stufe 1); Google Calendar API entfällt (6.4).
- **Medien (7.12.):** Sonos + Spotify, Einzelheiten in [kacheln/medien-sonos-spotify.md](kacheln/medien-sonos-spotify.md) (6.5).
- **Energie-Dashboard wie Vorlage:** Fluss, Summen, Leistungsprofil, Stundenbalken (Strom, Gas, Wasser) (6.2).
- **Alles im Symcon-Modul**, konfiguriert über die **Symcon-Konsole**, im **Stil der Konsole** (4.1).
- **Anzahl Displays:** keine feste Grenze, ausgelegt auf bis ca. 50 (5.2).
- **Zugriff nur im Heimnetz.**
- **Editor:** gleich Variante B (Drag-and-drop), im Stil der Konsole (4.1).

Offen:
1. **Reihenfolge der Etappen 3–8** so in Ordnung, oder Kamera/Kalender vorziehen?
2. **Design der Displays:** hell wie die Vorlage, dunkel wie heute, oder umschaltbar (Nachtmodus)?
3. **Welche Archiv-Variablen (Zähler) gibt es** für PV, Netz-Bezug und -Einspeisung, Akku (geladen/entladen), Gas und Wasser? Sind sie im Archiv als Zähler geloggt (Aggregation „Zähler“), und gibt es eine Hausverbrauchs-Variable?
4. **4B am Gerät prüfen:** Lochabstand 60 mm für die UP-Dose, Display-Treiber ST7703 und Radar-Pins (GPIO 2/3/4) bestätigen.
5. **Kamera:** Welche Kameramodelle/Türklingel und welche RTSP-Adressen (Haupt-/Unterstream, H.264 oder H.265)? Ist **go2rtc** (Docker oder Windows-Dienst) im Heimnetz in Ordnung?
6. **Medien:** Welches Sonos-Modul ist in Symcon installiert (Store-Modul oder anderes)? Gibt es **Spotify Premium** (für Steuerung nötig)?
7. **Große Displays (LCD-X):** ESP-IDF auf 5.5 umstellen (für das LCD-X-BSP) oder Treiber direkt einbinden? Radar-OUT-Pin (GPIO24 ist USB, Vorschlag GPIO5) und Lochabstand am Gerät prüfen; siehe [displaytypen.md](displaytypen.md).
