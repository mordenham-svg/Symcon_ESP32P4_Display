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
  "display": {"typ": "lcd5", "breite": 720, "hoehe": 1280, "name": "ESP32-P4-WIFI6-Touch-LCD-5"},
  "kopf":    {"temperatur": "21,5 °C"},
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

- `display`: eingestellter Displaytyp (Instanz-Eigenschaft `Displaytyp`), daraus die Auflösung der Vorschau:

  | `typ` | Display | `breite` × `hoehe` | `name` |
  |---|---|---|---|
  | `lcd5` (Standard) | 5 Zoll, hochkant | 720 × 1280 | `ESP32-P4-WIFI6-Touch-LCD-5` |
  | `lcd4b` | 4 Zoll, quadratisch | 720 × 720 | `ESP32-P4-WIFI6-Touch-LCD-4B` |

  Fehlt `display` oder sind die Werte ungültig, nimmt der Editor 720 × 1280. Standardzoom: Seite ca. 520 px hoch.
- `typ` (Kachel): `schalter` | `taster` | `dimmer` | `anzeige`
- `farbe`, `farbe_aktiv`: Ganzzahl `0xRRGGBB`, `-1` = Standard (Kachel `#2a3038`, aktiv `#f2b33d`)
- Grenzen: 1–16 Seiten, Raster je Seite 2–8 Spalten × 2–8 Zeilen, Kachel muss ganz im Raster liegen, Kacheln einer Seite dürfen sich nicht überlappen, höchstens 512 Kacheln.
- Im Symcon-Modul stehen die Kacheln weiter in der Listen-Eigenschaft `Kacheln` mit den Spalten
  `Seite, Spalte, Zeile, Breite, Hoehe, Typ, Text, Variable, Skript, Symbol, SymbolAktiv, Farbe, FarbeAktiv, Min, Max`
  (Seite/Spalte/Zeile dort **1-basiert**), Seiten in `Seiten` mit `Name, Spalten, Zeilen`. Das Backend rechnet um.

## MQTT: Displaytyp in `config` und `hallo`

- `<topic>/config` (Symcon → Display) enthält zusätzlich `"display": "lcd5" | "lcd4b"` (eingestellter Typ; die Firmware ignoriert unbekannte Felder).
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

- Display 720 × 1280 px (`lcd5`) bzw. 720 × 720 px (`lcd4b`), Hintergrund `#101418`; alle folgenden Regeln gelten für beide Typen gleich (Breite jeweils 720, daher gleiche Schriften)
- Seite: Innenabstand 20 px; oben Kopfzeile (Innenabstand oben/unten 10 px, Schrift Montserrat 28 px, Farbe `#e8eaed`): links „Name  n/N“ (nur „Name“, wenn nur eine Seite), rechts Temperatur (Symbol `temperature-half` + Text, falls vorhanden), Uhrzeit HH:MM, WLAN-Symbol (FA `wifi`, U+F1EB), Abstand 24 px
- 12 px zwischen Kopfzeile und Raster; Raster füllt den Rest (Breite − 2 × 20, Höhe bis 20 px über dem unteren Rand), Spalten/Zeilen gleich groß, Lücke 16 px (8 px, wenn Spalten > 5 oder Zeilen > 5)
- Kachel: Radius 28 px, Innenabstand 8 px, senkrecht gleichmäßig verteilt (space-evenly), zentriert, von oben: Beschriftung (falls Text), Symbol (falls vorhanden), Zustand (außer bei `taster`; ohne Wert „--“)
- Schriften nach `n = max(spalten, zeilen)`: n≤2 Symbol 72 / Zustand 40 / Beschriftung max 44; n≤3 60/32/40; n≤4 44/28/32; n≤6 30/22/24; sonst 22/16/20
- Beschriftung: größte Stufe aus 44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14 (≤ max), die einzeilig in die Breite passt, oder – wenn der Text ein Leerzeichen enthält – zweizeilig; Höhe = Kachelinnenhöhe minus Zeilenhöhe Symbol und Zustand minus 2 × 4 px
- Farben: Kachel `farbe` (Standard `#2a3038`); **aktiv** (Hintergrund `farbe_aktiv`, Standard `#f2b33d`), wenn Wert `an` und typ `schalter` oder `dimmer`. Textfarbe: `#1a1a1a`, wenn (R·299+G·587+B·114)/1000 > 150, sonst `#e8eaed`
- Symbol: wenn `an` und `symbol_aktiv` gesetzt → `symbol_aktiv`, sonst `symbol` (ist nur `symbol_aktiv` gesetzt, dieses)
