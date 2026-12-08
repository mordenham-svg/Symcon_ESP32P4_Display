# Editor – gemeinsame Schnittstelle (verbindlich für Backend, Oberfläche und Testserver)

Alle Texte der Oberfläche auf Deutsch. Keine externen Abhängigkeiten (kein CDN, kein Build): das Heimnetz hat evtl. kein Internet.

## Adressen

Jede Display-Instanz registriert beim WebHook-Control einen eigenen Hook:

    /hook/p4display_<InstanzID>          z. B. /hook/p4display_12345

Unterscheidung nur über Query-Parameter (keine Unterpfade):

| Aufruf | Antwort |
|---|---|
| `GET  <hook>` | `editor/index.html` |
| `GET  <hook>?datei=<pfad>` | Datei aus `ESP32P4Display/editor/<pfad>` (nur Dateien in diesem Ordner, kein `..`), Content-Type nach Endung: html, css, js, json, ttf (`font/ttf`), svg, png |
| `GET  <hook>?api=laden` | Layout (siehe unten) |
| `POST <hook>?api=speichern` | Body JSON `{"seiten":[…],"kacheln":[…]}` → `{"ok":true}` oder `{"ok":false,"fehler":"Text"}` |
| `GET  <hook>?api=bibliothek` | Objekte aus Symcon (siehe unten) |
| `GET  <hook>?api=werte&ids=12,34` | `{"werte":{"12":{"wert":"21,5 °C","an":true,"zahl":21.5}}}` |

Die Oberfläche bildet alle Adressen relativ: `location.pathname + '?api=laden'`, `location.pathname + '?datei=editor.js'`.
In `index.html` daher Skripte/Styles als `?datei=editor.js` / `?datei=editor.css` einbinden (relativ, ohne Pfad davor).

Zugriff: nur aus privaten Netzen (10/8, 172.16/12, 192.168/16, 127/8, ::1, fc00::/7, fe80::/10). Ist in der Instanz ein Editor-Passwort gesetzt, zusätzlich HTTP-Basic-Auth (Benutzer `admin`). Fehler: 403 bzw. 401 mit `WWW-Authenticate`.

## Datenformat im Editor (alles 0-basiert)

```json
{
  "instanz": {"id": 12345, "name": "Wanddisplay Flur", "topic": "wanddisplay/display1"},
  "display": {"typ": "lcd10", "breite": 1280, "hoehe": 800, "ausrichtung": "quer", "zoll": "10,1",
              "name": "ESP32-P4-WIFI6-Touch-LCD-10.1"},
  "ausrichtung": "quer",
  "kopf":    {"zeigen": true, "titel": true, "temperatur": 23456, "uhr": true, "sekunden": false,
              "datum": false, "wochentag": false, "wlan": true, "text": 0},
  "seiten":  [{"name": "Start", "spalten": 2, "zeilen": 3}],
  "kacheln": [{
     "seite": 0, "x": 0, "y": 0, "b": 1, "h": 1,
     "typ": "schalter",
     "text": "Decke", "variable": 12345, "skript": 0,
     "symbol": "lightbulb", "symbol_aktiv": "",
     "farbe": -1, "farbe_aktiv": -1,
     "min": 0, "max": 100
  }]
}
```

- `display`: eingestellter Displaytyp (Instanz-Eigenschaft `Displaytyp`) und Ausrichtung (Eigenschaft `Ausrichtung`),
  daraus die Auflösung der Vorschau. `breite`/`hoehe` sind die **wirksamen** Maße, also nach der Ausrichtung
  getauscht (quer: `breite` > `hoehe`). Alle Panels sind nativ hochkant (Panel-Auflösung = `BSP_LCD_H_RES` × `BSP_LCD_V_RES`
  der Waveshare-BSPs):

  | `typ` | Display | Panel (nativ) | Standard-Ausrichtung | wirksam bei Standard | `name` |
  |---|---|---|---|---|---|
  | `lcd5` (Standard) | 5 Zoll | 720 × 1280 | `hoch` | 720 × 1280 | `ESP32-P4-WIFI6-Touch-LCD-5` |
  | `lcd4b` | 4 Zoll, quadratisch | 720 × 720 | – (immer `hoch`) | 720 × 720 | `ESP32-P4-WIFI6-Touch-LCD-4B` |
  | `lcd7` | 7 Zoll | 720 × 1280 | `quer` | 1280 × 720 | `ESP32-P4-WIFI6-Touch-LCD-7` |
  | `lcd8` | 8 Zoll | 800 × 1280 | `quer` | 1280 × 800 | `ESP32-P4-WIFI6-Touch-LCD-8` |
  | `lcd10` | 10,1 Zoll | 800 × 1280 | `quer` | 1280 × 800 | `ESP32-P4-WIFI6-Touch-LCD-10.1` |

  Eigenschaft `Ausrichtung`: `""` = Standard des Typs, `"hoch"`, `"quer"`. Bei quadratischen Displays ohne Wirkung
  (im Formular ausgeblendet, gemeldet wird `"hoch"`). `display.ausrichtung` (zusätzlich auch oben als `ausrichtung`)
  ist immer `"hoch"` oder `"quer"`; `display.zoll` ist Text für die Anzeige (`"10,1"`).
  Fehlt `display` oder sind die Werte ungültig, nimmt der Editor 720 × 1280. Fehlt `ausrichtung`, gilt `quer`, wenn `breite` > `hoehe`.
  Standardzoom: min(520 / `hoehe`, 760 / `breite`) – Seite höchstens ca. 520 px hoch und 760 px breit
  (5 Zoll ≈ 41 %, 4 Zoll ≈ 72 %, 1280 × 800 quer ≈ 59 %); der Zoom wird je Typ und Ausrichtung gemerkt.
  Kopfanzeige im Editor z. B. „10,1 Zoll · 1280 × 800 quer“.
- `typ` (Kachel): `schalter` | `taster` | `dimmer` | `anzeige`, ab „Kacheln 2“ auch `frei` | `energie` | `balken` | `kalender`,
  ab „Kacheln 3“ auch `linie` | `kamera` (plus Feld `optionen`, siehe unten)
- `kopf` (ab „Kacheln 3“): Kopfzeilen-Einstellungen für alle Seiten (schnittstelle-kacheln-3.md 4.1), `temperatur`/`text` =
  Variablen-IDs (0 = aus); formatierte Werte für die Vorschau holt der Editor über `api=werte`. Der Editor schickt `kopf`
  bei `speichern` mit. Älteres Modul mit `{"temperatur": "21,5 °C"}` (Text) wird noch angezeigt.
- `farbe`, `farbe_aktiv`: Ganzzahl `0xRRGGBB`, `-1` = Standard (Kachel `#2a3038`, aktiv `#f2b33d`)
- Grenzen: 1–16 Seiten, Raster je Seite 2–8 Spalten × 2–8 Zeilen, Kachel muss ganz im Raster liegen, Kacheln einer Seite dürfen sich nicht überlappen, höchstens 512 Kacheln.
- Im Symcon-Modul stehen die Kacheln weiter in der Listen-Eigenschaft `Kacheln` mit den Spalten
  `Seite, Spalte, Zeile, Breite, Hoehe, Typ, Text, Variable, Skript, Symbol, SymbolAktiv, Farbe, FarbeAktiv, Min, Max`
  (Seite/Spalte/Zeile dort **1-basiert**), Seiten in `Seiten` mit `Name, Spalten, Zeilen`. Das Backend rechnet um.

## MQTT: Displaytyp in `config` und `hallo`

- `<topic>/config` (Symcon → Display) enthält zusätzlich `"display": "lcd5" | "lcd4b" | "lcd7" | "lcd8" | "lcd10"` (eingestellter Typ)
  und `"ausrichtung": "hoch" | "quer"` (wirksame Ausrichtung, Standard je Typ siehe Tabelle oben; quadratisch immer `"hoch"`).
  Bei `"quer"` dreht die Firmware die Anzeige (und die Touch-Koordinaten) um 90°; das Raster rechnet dann mit Breite > Höhe.
  Ältere Firmware ignoriert unbekannte Felder.
- `<topic>/hallo` (Display → Symcon): Nutzlast künftig JSON `{"modell":"lcd4b","version":"1.4.0"}`; ältere Firmware schickt nichts oder Text – das bleibt gültig (Modell dann unbekannt, keine Prüfung).
  Das Modul speichert Modell, Version und Zeit im Attribut `DisplayGemeldet` und zeigt sie im Konfigurationsformular.
  Weicht ein gemeldetes Modell vom eingestellten `Displaytyp` ab: Debug-Ausgabe, Warnung im Meldungsfenster, Instanzstatus 201
  („Display meldet ein anderes Modell …“). Es wird **nicht** automatisch umgestellt; passt es wieder, Status 102.

## Bibliothek

```json
{
  "raeume": ["Bad", "Küche", "Wohnzimmer"],
  "objekte": [{
    "id": 12345, "objekt": "variable",
    "name": "Deckenlicht", "pfad": "Erdgeschoss / Küche / Licht", "raum": "Küche",
    "vtyp": 0, "profil": "~Switch", "aktion": true,
    "art": "licht", "symbol": "lightbulb",
    "wert": "An", "an": true, "zahl": 1,
    "min": 0, "max": 100
  }]
}
```

- `objekt`: `variable` | `skript`
- `vtyp`: 0 Bool, 1 Integer, 2 Float, 3 String (bei Skripten `-1`)
- `raum`: Name der Kategorie/Instanz direkt über der Variable bzw. über deren Instanz (die nächste Kategorie nach oben); `""` wenn keine
- `art` (für Filter und Vorbelegung): `licht`, `schalter`, `status`, `dimmer`, `rollo`, `heizung`, `wert`, `auswahl`, `text`, `skript`
- `symbol`: Font-Awesome-Name als Vorschlag (aus Profil-/Darstellungs-Icon, sonst nach Art)

Vorbelegung beim Ziehen aus der Bibliothek auf eine Seite:

| art | typ | weiteres |
|---|---|---|
| licht, schalter | schalter | |
| dimmer, rollo | dimmer | min/max aus Bibliothek |
| heizung | dimmer, wenn `aktion`, sonst anzeige | |
| status, wert, auswahl, text | anzeige | |
| skript | taster | `skript` = id, `variable` = 0 |

`text` = `name`, `symbol` = `symbol`, Größe 1 × 1, erstes freies Feld.

## Symbole

`ESP32P4Display/editor/symbole.json`:

```json
{ "namen": {"lightbulb": 61675, "bulb": 61675}, "klassisch": {"bulb": "lightbulb"}, "liste": ["lightbulb", "…"] }
```

- `namen`: alle Namen inkl. Aliasse → Unicode-Codepoint (Zahl) aus `firmware/main/fa_symbole.h`
- `klassisch`: Tabelle `KLASSISCH` aus `firmware/main/schrift.c`
- `liste`: ein Name pro Codepoint (für die Symbolauswahl), alphabetisch
- Auflösung wie in der Firmware: letztes Wort nach Leerzeichen nehmen, Präfix `fa-` entfernen, klein schreiben, in `namen` suchen, sonst über `klassisch`.

Schriften für die Vorschau: `ESP32P4Display/editor/schriften/Montserrat-Medium.ttf` und `fa-solid-900.ttf` (Kopie aus `firmware/main/schriften/`).

## Vorschau = Display (Regeln aus `firmware/main/ui.c`)

- Display mit wirksamer Breite × Höhe (siehe Tabelle oben, z. B. 720 × 1280, 720 × 720, 1280 × 800 quer), Hintergrund `#101418`; alle folgenden Regeln gelten für alle Typen und Ausrichtungen gleich (Pixelmaße, nicht skaliert)
- Seite: Innenabstand 20 px; oben Kopfzeile (Innenabstand oben/unten 10 px, Schrift Montserrat 28 px, Farbe `#e8eaed`): links „Name  n/N“ (nur „Name“, wenn nur eine Seite), rechts Temperatur (Symbol `temperature-half` + Text, falls vorhanden), Uhrzeit HH:MM, WLAN-Symbol (FA `wifi`, U+F1EB), Abstand 24 px
- 12 px zwischen Kopfzeile und Raster; Raster füllt den Rest (Breite − 2 × 20, Höhe bis 20 px über dem unteren Rand), Spalten/Zeilen gleich groß, Lücke 16 px (8 px, wenn Spalten > 5 oder Zeilen > 5)
- Kachel: Radius 28 px, Innenabstand 8 px, senkrecht gleichmäßig verteilt (space-evenly), zentriert, von oben: Beschriftung (falls Text), Symbol (falls vorhanden), Zustand (außer bei `taster`; ohne Wert „--“)
- Schriften nach `n = max(spalten, zeilen)`: n≤2 Symbol 72 / Zustand 40 / Beschriftung max 44; n≤3 60/32/40; n≤4 44/28/32; n≤6 30/22/24; sonst 22/16/20
  (unabhängig von der Auflösung; breitere Displays ergeben nur breitere Kacheln. Bei nur 720 px Höhe – `lcd4b`, `lcd7` quer – und ≥ 6 Zeilen wird es eng:
  die Beschriftung fällt auf 14 px, die Kachel schneidet Überstand ab)
- Beschriftung: größte Stufe aus 44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14 (≤ max), die einzeilig in die Breite passt, oder – wenn der Text ein Leerzeichen enthält – zweizeilig; Höhe = Kachelinnenhöhe minus Zeilenhöhe Symbol und Zustand minus 2 × 4 px
- Farben: Kachel `farbe` (Standard `#2a3038`); **aktiv** (Hintergrund `farbe_aktiv`, Standard `#f2b33d`), wenn Wert `an` und typ `schalter` oder `dimmer`. Textfarbe: `#1a1a1a`, wenn (R·299+G·587+B·114)/1000 > 150, sonst `#e8eaed`
- Symbol: wenn `an` und `symbol_aktiv` gesetzt → `symbol_aktiv`, sonst `symbol` (ist nur `symbol_aktiv` gesetzt, dieses)

## Etappe „Kacheln 2“ im Editor (verbindlich: [schnittstelle-kacheln-2.md](schnittstelle-kacheln-2.md))

Zusätzliche Adressen: `GET <hook>?api=verlauf&id=<ID>&stunden=1|6|24|168` (Trend), `POST <hook>?api=vorschau`
(Body = eine Kachel im Editorformat, Antwort `{"ok":true,"paket":{…}}`). `api=bibliothek` liefert zusätzlich
`kategorien` (`id`, `name`, `pfad`, `eltern`), je Objekt `kat` (IDs aller Kategorien darüber) und `kalender`
(`id`, `name`). `api=speichern` kann `"warnungen": ["…"]` zurückgeben (fehlende Variable/Skript/Quelle = nur Warnung).

Datenformat: `typ` zusätzlich `frei` | `energie` | `balken` | `kalender`; jede Kachel hat `optionen` (Objekt, fehlt = `{}`;
ein JSON-Text wird beim Laden ebenfalls akzeptiert). Felder: `zeile2` (≤ 47), `zustaende` (≤ 8 Regeln
`{op, wert, text, farbe, symbol}`), `trend.stunden` (0/1/6/24/168), `energie` (Block wie energie-kacheln.md 3.1:
`modus`, `umschalten`, `schwelle_w`, `ansicht`, `quellen[]` mit `rolle, variable, art, einheit, faktor, umkehren, farbe, name`),
`kalender` (`instanz`, `tage` 1–31, `max` 1–20). Beim Speichern lässt der Editor leere `zeile2`, leere `zustaende` und
`trend.stunden = 0` weg; unbekannte Felder bleiben erhalten.

Bedienung:
- **Spalte „Freie Kacheln“** (links, einklappbar): Vorlagen Freie Kachel, Taster mit Skript, Anzeige mit Zuständen,
  Energiefluss (2 × 2), Balkendiagramm (2 × 1), Liniendiagramm (2 × 1), Kalender (2 × 1), Kamera (2 × 1) – ab „Kacheln 3“.
  Ziehen auf eine Seite oder anklicken (gewähltes leeres Feld bzw. erstes freies Feld; passt die Größe nicht, Mindestgröße bzw. 1 × 1).
- **Einstellungsfeld**: Typ-Auswahl mit 8 Typen; **Zeile 2**; Variable bei `frei` optional, bei `energie`/`balken`/`kalender`
  ausgeblendet; Skript bei `taster` und `frei`. Abschnitt **Zustände**: Regelliste (Bedingung, Wert, Text mit `{wert}`,
  Farbe, Symbol), hinzufügen (vor eine „immer“-Regel), löschen, ↑/↓, höchstens 8; die aktuell greifende Regel ist
  markiert („gilt jetzt“). Abschnitt **Trend**: aus/1 h/6 h/24 h/1 Woche, Hinweis bei fehlender/Text-Variable oder
  Fehler aus `api=verlauf` („nicht archiviert“). Abschnitt **Energie** (`energie`, `balken`): Modus Leistung/Tag,
  „Antippen wechselt Modus“, Schwelle W bzw. Ansicht Strom/Einfach; Rollenliste je Typ mit Variablenauswahl (Suche,
  Rollen-Suchwörter zuerst, nur Integer/Float) und **Ziehen einer Variable aus der Bibliothek auf die Rolle**; Einheit
  (aus Profil/Wert vorbelegt, Faktor und `art` daraus), umkehren, Farbe (Standard der Rolle), Name. Abschnitt
  **Kalender**: Instanz aus `bibliothek.kalender`, Tage, Termine. Auch auf das Variablenfeld kann eine Variable gezogen werden.
- **Kategorie-Filter** der Bibliothek: alle Kategorien eingerückt nach `pfad` mit Objektanzahl; gewählt = Objekte, deren
  `kat` die ID enthält (also inkl. Unterkategorien). Ohne `kategorien` bleibt der alte Raum-Filter.
- **Vorschau**: Zustandsregeln wie im Modul (erste passende; Text/Farbe/Symbol ersetzen), Zeile 2 klein unter der
  Beschriftung, `frei` ohne Variable ohne Wert, Trendlinie im unteren Drittel (Textfarbe 60 %, leichte Füllung; Abruf
  alle 5 min). `energie` (Kreise im 3 × 3-Raster, Haus mit Ring, laufende Punkte im Modus Leistung), `balken`
  (24 Stunden gestapelt/einfach, Plakette) und `kalender` (1 × 1 nächster Termin, sonst Liste mit „Heute/Morgen/Mi 10.12.“)
  mit echten Daten aus `api=vorschau` (alle 60 s neu); ohne Quellen oder bei Fehler Beispieldaten mit Marke „Beispiel“.
- **Mindestgrößen** `energie` 2 × 2, `balken` 2 × 1, `kalender` 1 × 1: gelb gestrichelter Rahmen und Hinweis, Speichern bleibt möglich.
- **Warnungen** aus `speichern`: gelbe Meldung, Liste im Einstellungsfeld (ohne Auswahl) und bei der betroffenen Kachel.

## Etappe „Kacheln 3“ im Editor (verbindlich: [schnittstelle-kacheln-3.md](schnittstelle-kacheln-3.md))

- **Typen** 10 (neu `linie` „Liniendiagramm“, `kamera`; `balken` heißt „Balkendiagramm“). Mindestgröße `linie` 2 × 1, `kamera` 1 × 1.
- **Diagramme** (`balken`, `linie`): Abschnitt mit Zeitraum (6 h, Heute, 24 h, 48 h, 7 Tage, 30 Tage; Raster nach 3.2),
  „Gestapelt“ (nur `balken`), „Legende zeigen“ und 4 Reihen (Variablenauswahl mit Suche bzw. Ziehen aus der Bibliothek,
  Legendentext, Art Zähler/Wert – Vorbelegung aus `zaehler` der Bibliothek –, Farbe mit Standardfarbe je Reihe,
  Warnung bei `archiviert: false`). Im Editor immer 4 Reihen; beim Speichern fallen unbelegte Reihen **am Ende** weg
  (Index bleibt für die Standardfarbe gültig). Vorschau: Achse links (`y.txt`), Zeitachse unten (HH bzw. TT.), Legende
  oben, Balken nebeneinander/gestapelt bzw. Linien (Lücken bei `null`), Daten aus `api=vorschau` (Paket 3.3), sonst
  Beispieldaten nur für belegte Reihen; ohne belegte Reihe Hinweis „Variablen zuordnen“.
  Alte `balken` mit `optionen.energie` wandelt der Editor beim Laden um (Quellen → Reihen, max. 4, Rollenname → Name,
  `zeitraum: heute`, `gestapelt` außer bei Ansicht „einfach“; `energie` entfällt).
- **Energie**: Beispielpaket nur mit Feldern der belegten Rollen (Haus berechnet, wenn möglich); ohne Rolle Hinweis.
- **Kopfzeile**: Klick auf die Kopfzeile einer Seitenvorschau (oder Seitenmenü „Kopfzeile“, Knopf in den
  Seiteneinstellungen) öffnet das Feld „Kopfzeile“: zeigen, Seitenname, Temperatur- und Text-Variable (Suche/Ziehen),
  Wochentag, Datum, Uhrzeit, Sekunden, WLAN. Vorschau entsprechend (Uhr jede Sekunde); Kopf aus → Raster ab y0 = 20,
  im Editor bleibt oben eine schmale Marke „Kopfzeile aus“ zum Anklicken. Änderungen sind rückgängig machbar.
- **Kamera**: Abschnitt mit Snapshot-Adresse, Benutzer, Passwort (Passwortfeld), Intervall Kachel (2–300 s) und
  Vollbild (1–30 s). Vorschau: `<img>` von `<hook>?kamera=<Index>&b=<Breite>&h=<Höhe>&t=<Zeit>` – `Index` = 0-basierte
  Position der Kachel in `kacheln` des **gespeicherten** Layouts, `b`/`h` = Kachelgröße in Display-Pixeln (Anmeldung des
  Editors gilt). Nur wenn die Kachel so gespeichert ist (gleicher Index, gleiche Adresse/Zugangsdaten), sonst Hinweis
  „Erst speichern“; ohne Adresse Kamerasymbol. Neu geladen im eingestellten Intervall, nur solange die Kachel im
  Seitenbereich sichtbar und das Fenster aktiv ist; Fehler → Kamerasymbol + „kein Bild“.

## Testserver

`python firmware/werkzeuge/editor_testserver.py [port] [--passwort PW] [--typ lcd5|lcd4b|lcd7|lcd8|lcd10] [--quer | --hoch]`
liefert `display`/`ausrichtung` wie das Modul. Ohne `--quer`/`--hoch` gilt die Standard-Ausrichtung des Typs;
quer gibt es ein eigenes Beispiel-Layout (Raster 4 × 3, 5 × 3, 4 × 2), `lcd4b` hat ein eigenes, sonst das 5-Zoll-Layout.
`--quer`/`--hoch` sind bei `lcd4b` nicht erlaubt.
Alle Beispiel-Layouts haben zusätzlich die Seite „Energie & Termine“ (energie 2 × 2, balken 2 × 1, kalender 2 × 1,
`frei` mit Außentemperatur, Zuständen und 24-h-Trend, `frei` ohne Variable). Der Testserver bildet `kategorien`/`kat`
(Baum aus den Pfaden, plus leere Kategorie „Haus / Archiv“), `kalender` (Familie #23456, Müllabfuhr #23461),
`verlauf` (erzeugte Kurven; Räume Hobbyraum/Vorratsraum gelten als nicht archiviert) und `vorschau` (Pakete aus den
Werten der zugeordneten Quellen bzw. Beispieltermine) nach; `speichern` prüft `optionen` und liefert `warnungen`.
Ab „Kacheln 3“: Seite „Diagramme“ (Balkendiagramm PV/Bezug 24 h, Liniendiagramm Außen/Wohnen 48 h, Kamera 2 × 2;
die Seite „Energie & Termine“ behält einen alten Energie-Balken zum Testen der Umwandlung), Bibliothek mit `zaehler`
(Profil `~Electricity`) und `archiviert`, `kopf` in `laden`/`speichern` (nur im Speicher; gespeichert nur, wenn
mitgeschickt), `vorschau` für `balken`/`linie` (Paket 3.3 für alle Zeiträume, Achse und Legendentexte) und
`?kamera=<Index>&b=&h=` (festes eingebettetes Test-JPEG 192 × 108; 404 ohne Kamerakachel, 502 ohne Adresse).
