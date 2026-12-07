# Konzept: Editor und Ausbau des Wanddisplays (nach dem Vorbild von Tessera)

Stand: 7. Dezember 2026 · Status: Entwurf zur Abstimmung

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
│   ├─ WebHook /hook/wanddisplay  ──►  Editor (HTML/JS)    │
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

## 4. Baustein 1 – Web-Editor im Symcon-Modul

### 4.1 Aufruf

- Das Modul registriert beim WebHook-Control einen Hook `/hook/wanddisplay`; die Instanz wird per Parameter gewählt (`?id=12345`), damit ein Hook alle Displays bedient.
- Im Konfigurationsformular der Instanz ein Knopf **„Editor öffnen“** (öffnet die URL im Browser).
- **Anmeldung:** WebHooks sind in Symcon nicht automatisch geschützt. Der Hook prüft daher HTTP-Basic-Auth gegen ein Passwort in der Instanz (oder gegen das Fernzugriffs-Kennwort von Symcon). Ohne Passwort nur aus dem lokalen Netz.

### 4.2 Bedienung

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

### 4.3 Technik

- Reines HTML/CSS/JavaScript ohne Build-Werkzeuge, als Datei im Modul (`ESP32P4Display/editor/`), vom Hook ausgeliefert.
- Kachel-IDs bleiben beim Verschieben erhalten (wichtig für `wert/<id>` und `aktion/<id>`).
- Kein neues Konfigurationsformat nötig – das Format von heute (`s`, `x`, `y`, `b`, `h`, `typ`, …) reicht.

## 5. Baustein 2 – Displays verwalten

### 5.1 Automatisch finden

- Die Firmware erweitert die Nachricht `hallo` um Angaben zum Gerät:
  `{"name":"Wanddisplay","version":"…","ip":"192.168.2.213","mac":"…","modell":"ESP32-P4 5\""}`.
- Neues Modul **Wanddisplay-Konfigurator** (Symcon-Konfigurator) abonniert `wanddisplay/+/hallo` und listet alle Displays mit Topic, IP, Version und ob schon eine Instanz existiert; „Erstellen“ legt die Wanddisplay-Instanz mit passendem Topic an.

### 5.2 Firmware-Update aus Symcon

- In der Wanddisplay-Instanz: Feld für das Update-Passwort und Knopf **„Firmware aktualisieren …“** (Datei hochladen) oder „Version aus Ordner X“.
- Das Modul sendet die `.bin` per HTTP an `http://<ip>/update` (die Schnittstelle gibt es schon) und zeigt das Ergebnis; nach dem Neustart meldet `hallo` die neue Version.
- Im Konfigurator: Versionen aller Displays auf einen Blick, „alle aktualisieren“.

## 6. Baustein 3 – Neue Kacheltypen

Reihenfolge nach Nutzen für ein Wanddisplay im Flur/Wohnraum:

| Typ | Darstellung | Bedienung | Symcon-Seite |
|---|---|---|---|
| `rollo` | Symbol + Position in % | Klick = Regler wie Dimmer, Pfeile auf/stopp/ab | Variable mit Profil `~ShutterPosition` o. ä., Aktion über `RequestAction` |
| `heizung` | Ist-Temperatur groß, Soll klein | Klick = Dialog mit −/+ in 0,5-Schritten | Soll- und Ist-Variable |
| `szene` | wie Taster, mit Rückmeldung | Klick löst aus, kurz hervorgehoben | Skript oder Variable |
| `anzeige` erweitert | Ring, Balken oder Zahl | – | Min/Max, Schwellen für Farbe (grün/orange/rot) |
| `verlauf` | kleine Linie der letzten Stunden/Tage | Klick = großer Verlauf | Daten aus dem Archiv (`AC_GetLoggedValues`), Modul sendet verdichtete Punkte |
| `auswahl` | aktueller Wert eines Profils mit Assoziationen | Klick = Liste (z. B. Betriebsart) | Variablenprofil |
| `wetter` | Symbol, Temperatur, Min/Max | – | Variablen einer Wetter-Instanz |

Später/optional: Medien (Titel, Lautstärke), Energiefluss, Kamera (ESP32-P4 kann MJPEG, aber aufwendig), Nachtmodus mit Uhr im Ruhezustand.

Firmware-seitig wird je Typ eine eigene Zeichen- und Bedienfunktion ergänzt; das Konfigurationsformat bekommt dafür nur zusätzliche Felder (`v` bleibt 1, unbekannte Felder werden ignoriert). Achtung: Die heutige Firmware macht aus einem unbekannten Typ einen `schalter`; das wird im ersten Schritt auf `anzeige` geändert, damit ein Display mit älterer Firmware neue Kacheln nur anzeigt statt sie falsch zu bedienen.

## 7. Reihenfolge

| Schritt | Inhalt | Umfang |
|---|---|---|
| 1 | Editor: Hook, Anmeldung, Laden/Speichern, Vorschau, Drag-and-drop, Variablen- und Symbolsuche | groß |
| 2 | `hallo` erweitern, Konfigurator, Update aus Symcon | mittel |
| 3 | Kacheltypen `rollo`, `heizung`, `szene` (Firmware + Modul + Editor) | mittel |
| 4 | `anzeige` mit Ring/Balken/Schwellen, `auswahl` | mittel |
| 5 | `verlauf`, `wetter`, Nachtmodus | mittel bis groß |

Jeder Schritt ist für sich nutzbar und wird am echten Display getestet, bevor der nächste beginnt.

## 8. Offene Fragen

1. **Wo soll der Editor laufen?** Als eigene Seite im Browser (Vorschlag) oder eingebettet in die Kachel-Visualisierung von Symcon 8 (HTML-SDK; dann übernimmt Symcon die Anmeldung, aber wenig Platz und noch zu prüfen)?
2. **Wie viele Displays** sind geplant? Bei einem einzigen kann der Konfigurator (Schritt 2) später kommen.
3. **Welche Kacheltypen** sind am wichtigsten? Die Reihenfolge in Abschnitt 6 ist ein Vorschlag.
4. **Zugriff von außen:** Soll der Editor nur im Heimnetz erreichbar sein (einfacher) oder auch über den Symcon-Fernzugriff?
