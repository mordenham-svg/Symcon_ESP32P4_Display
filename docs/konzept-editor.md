# Konzept: Editor und Ausbau des Wanddisplays (nach dem Vorbild von Tessera)

Stand: 7. Dezember 2026 · Status: Entwurf zur Abstimmung (ergänzt um Wetter, Energiefluss, Aufwand und die Vorgaben vom 7.12.: alles im Symcon-Modul, bis ca. 50 Displays, nur Heimnetz, Stil der Symcon-Konsole)

## 1. Ziel

Tessera (Home Assistant) zeigt, wie sich ESP32-Touchdisplays bequem pflegen lassen: Displays melden sich selbst, Kacheln werden per Drag-and-drop auf Seiten gezogen, „Speichern & senden“ – fertig. Updates laufen über WLAN.

Dieses Konzept überträgt die Idee auf **IP-Symcon 8** und unser eigenes Wanddisplay. Es wird **nichts von Tessera übernommen** (anderes Ökosystem, ESPHome-Firmware, AGPL-Lizenz); wir bauen auf dem auf, was schon läuft.

## 2. Ausgangslage

Was heute schon funktioniert:

| Bereich | Stand |
|---|---|
| Firmware | ESP-IDF + LVGL auf dem ESP32-P4 (720 × 1280), Radar LD2410C, Einrichtungsseite am Display, Kopfzeile mit WLAN/Uhr/Temperatur, Update-Webseite mit Rückfallschutz |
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

**Vorschlag:** Mit **A** beginnen – damit ist alles in der Konsole konfigurierbar und sieht aus wie Symcon. **B** als zweite Stufe für bequemes Drag-and-drop ergänzen; beide schreiben in dieselben Eigenschaften, man kann also jederzeit wechseln.

**Zugriff:** nur im Heimnetz. Variante A läuft ohnehin in der Konsole (mit deren Anmeldung). Für Variante B prüft der WebHook die Absenderadresse (nur private Netze) und zusätzlich ein Passwort, weil WebHooks in Symcon nicht automatisch geschützt sind.

### 4.2 Bedienung Variante B (Drag-and-drop)

```
┌──────────────┬───────────────────────────┬──────────────────┐
│ Seiten       │   Vorschau (720 × 1280,   │ Eigenschaften    │
│  ▸ Start     │   maßstabsgetreu)         │ der Kachel       │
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
  `{"name":"Wanddisplay","version":"…","ip":"192.168.2.213","mac":"…","modell":"ESP32-P4 5\""}`.
- Neues Modul **Wanddisplay-Konfigurator** (Symcon-Konfigurator) abonniert `wanddisplay/+/hallo` und listet alle Displays mit Topic, IP, Version und ob schon eine Instanz existiert; „Erstellen“ legt die Wanddisplay-Instanz mit passendem Topic an.

### 5.2 Viele Displays (bis ca. 50, ohne feste Grenze)

- **Je Display eine Instanz** mit eigenem Topic (`wanddisplay/<name>`); der **Konfigurator** (5.1) ist damit Pflicht und kommt früh.
- **Gemeinsame Daten nur einmal:** Wetter und Kopfzeilen-Temperatur werden einmal auf ein gemeinsames Topic (`wanddisplay/alle/wetter`, retained) gesendet und von allen Displays abonniert – nicht 50-mal.
- **Seiten wiederverwenden:** Seiten als **Vorlagen** speichern und in andere Displays kopieren (z. B. „Wetter + Energie“ auf allen Displays), oder ein Display komplett duplizieren und anpassen.
- **Last:** Jede Instanz beobachtet nur ihre eigenen Variablen; das Energiefluss-Paket wird einmal berechnet und für alle Displays mit Energiekachel gemeinsam gesendet.
- **Übersicht im Konfigurator:** Name, Raum, IP, Version, online/offline, letzte Anwesenheit.

### 5.3 Firmware-Update aus Symcon

- In der Wanddisplay-Instanz: Feld für das Update-Passwort und Knopf **„Firmware aktualisieren …“** (Datei hochladen) oder „Version aus Ordner X“.
- Das Modul sendet die `.bin` per HTTP an `http://<ip>/update` (die Schnittstelle gibt es schon) und zeigt das Ergebnis; nach dem Neustart meldet `hallo` die neue Version.
- Im Konfigurator: Versionen aller Displays auf einen Blick, „alle aktualisieren“ – nacheinander, damit nicht 50 Displays gleichzeitig neu starten.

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
| `verlauf` | Linie der letzten Stunden/Tage | Karte mit großem Verlauf | Archiv (`AC_GetLoggedValues`), Modul sendet verdichtete Punkte |
| `uhr` | digital, analog | – | Uhrzeit des Displays (SNTP) |
| `seite` | „Gehe zu Seite n“ | Klick wechselt die Seite | – |
| `wetter` | siehe 6.1 | Karte mit Tagen/Stunden | Modul „Wetter“ |
| `energie` | siehe 6.2 | Kreis antippen = Verlauf | zugeordnete Variablen |

Später/optional: Medien (Titel, Cover, Lautstärke), Kalender, Kamera (ESP32-P4 kann MJPEG, aber aufwendig), Nachtmodus, Bildschirmschoner, Nachttischuhr.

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

### 6.2 Energiefluss (Hausverbrauch)

**Entscheidung:** Alle Werte kommen als Variablen aus Symcon; im Editor werden sie der Kachel zugeordnet.

| Kreis | Variable(n) | Hinweis |
|---|---|---|
| Netz | Leistung | Vorzeichen einstellbar (+ Bezug / − Einspeisung) oder zwei getrennte Variablen |
| Solar | Leistung | |
| Akku | Leistung, Ladestand % | Laden/Entladen über das Vorzeichen, einstellbar |
| Haus | Leistung | fehlt sie, rechnet das Modul Haus = Netz + Solar − Akku-Laden |
| Verbraucher | bis zu 4 Variablen | mit eigenem Namen und Symbol |

- Darstellung wie in Tessera: Kreise mit Symbol und Wert, Linien dazwischen, **laufende Punkte**, deren Geschwindigkeit der Leistung folgt; Richtung nach Vorzeichen. Fehlende Kreise (z. B. kein Akku) werden weggelassen.
- **Datenrate:** Leistungswerte ändern sich ständig; das Modul sendet höchstens ca. 1× pro Sekunde und nur bei Änderung über einer Schwelle (z. B. 10 W).
- **Größen:** ab 2 × 2; in kleiner Größe nur Haus und Netz als Zahlen. Antippen eines Kreises = Verlauf dieses Werts aus dem Archiv (wenn archiviert).

## 7. Aufwand

Schätzung in Personentagen für erfahrene Entwicklung inkl. Test am echten Display. Zum Vergleich: Tessera hat rund 16 MB Quellcode (davon ca. 4,9 MB C++-Firmware und 4,3 MB TypeScript/Vue-Editor) und über 2.300 Commits; unser Projekt hat heute ca. 2.800 Zeilen. Ziel ist daher **nicht** der volle Umfang von Tessera, sondern ein Kern im Stil der Vorlage für dieses eine Board.

| Baustein | Inhalt | Tage |
|---|---|---|
| Grundlage Firmware | größenabhängige Kacheln, Detailkarten, Kopfzeile mit Wetter, Seitenpunkte und Wischen, helles/dunkles Design | 10–15 |
| Bibliothek in Symcon | Variablen einlesen, Art ableiten, Räume, Suche/Filter | 4–6 |
| Editor Variante A | dynamisches Konsolen-Formular, Popups je Kacheltyp, Vorschaubild je Seite | 8–12 |
| Editor Variante B (optional) | Seiten nebeneinander, Drag-and-drop, Größe per Griff, Bibliothek, Rückgängig, displaygetreue Vorschau im Konsolen-Stil | 15–22 |
| Einfache Kacheln | Schalter, Taster/Szene, Status, Wert, Auswahl, Zahl, Seite, Uhr | 8–12 |
| Mittlere Kacheln | Licht, Rollo, Heizung | 7–10 |
| Wetter | Modul mit Google Weather API, Kachel in allen Größen, Karte | 6–9 |
| Energiefluss | Zuordnung im Editor, Kachel mit laufenden Punkten, Drosselung | 4–6 |
| Verlaufsgrafik | Archivdaten, Kachel und Karte | 3–5 |
| Verwaltung | Konfigurator, Vorlagen/Duplizieren, gemeinsame Topics, Firmware-Update für viele Displays | 5–8 |
| **Summe Kern mit A** | | **≈ 55–85** |
| **mit A und B** | | **≈ 70–105** |

Nicht im Kern: Medien (6–10), Kalender (4–6), Kamera live (8–15), Nachtmodus/Bildschirmschoner (3–5). Bewusst weggelassen: mehrere Boards, mehrere Sprachen, Plugins, Sprachsteuerung, Anrufe.

## 8. Reihenfolge

| Etappe | Inhalt | Ergebnis |
|---|---|---|
| 1 | Grundlage Firmware (größenabhängige Kacheln, Karten, Design) + Typ-Fallback auf `anzeige` | heutige Kacheln sehen aus wie in der Vorlage |
| 2 | Editor Variante A im Konsolen-Formular + Konfigurator für mehrere Displays | alles in der Konsole konfigurierbar |
| 3 | Wetter (Google) und Energiefluss | die beiden Kacheln aus den Bildern |
| 4 | Licht, Rollo, Heizung, Status, Wert, Auswahl, Uhr, Seite | Kachelsatz für alle Räume |
| 5 | Verlauf, Vorlagen, Update aus Symcon für alle Displays | Komfort |
| 6 | Editor Variante B (Drag-and-drop) | wie Tessera |

Jede Etappe ist für sich nutzbar und wird am echten Display und in Symcon getestet, bevor die nächste beginnt.

## 9. Entscheidungen und offene Fragen

Entschieden:
- Wetter kommt aus der **Google Weather API**, abgefragt von einem Symcon-Modul (6.1).
- Energiefluss/Hausverbrauch: **alle Werte als Symcon-Variablen**, im Editor zugeordnet (6.2).
- **Alles im Symcon-Modul**, konfiguriert über die **Symcon-Konsole**, im **Stil der Konsole** (4.1).
- **Anzahl Displays:** keine feste Grenze, ausgelegt auf bis ca. 50 (5.2).
- **Zugriff nur im Heimnetz.**

Offen:
1. **Editor-Variante:** A (im Konsolen-Formular, ohne Drag-and-drop) zuerst und B später – oder gleich B?
2. **Welche Kacheltypen** sind nach Wetter und Energie am wichtigsten?
3. **Design der Displays:** hell wie die Vorlage, dunkel wie heute, oder umschaltbar (Nachtmodus)?
