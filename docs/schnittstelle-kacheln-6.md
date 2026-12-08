# Schnittstelle Kacheln, Stufe 6: Wetter (Open-Meteo)

Verbindlicher Vertrag zwischen dem neuen Modul `Wetter/`, dem Display-Modul (`ESP32P4Display/module.php`), dem Editor und der Firmware. Entscheidung des Nutzers (8.12.2026): Quelle **Open-Meteo** (kostenlos, ohne Konto/Schlüssel), Inhalt **„jetzt“ (Symbol + Temperatur)** und **Tagesvorhersage**. Keine Stundenkurve, keine Kopfzeilen-Anzeige (später möglich). Muster: Modul `Kalender/` (eigene Instanz, Display-Modul liest per Funktion und reagiert auf `VM_UPDATE`).

## 1. Modul „Wetter“ (`Wetter/`)

- `module.json`: Name „Wetter (Open-Meteo)“, Typ 3 (Gerät), Präfix `WTR`, GUID `{B4C1E7A2-5D3F-4E8B-9A61-7F2C0D4E8A15}`, Bibliothek wie `Kalender/` (gleiche library.json).
- Eigenschaften: `Breite`, `Laenge` (Float; 0/0 = aus der Symcon-Standortsteuerung übernehmen: Instanz mit GUID `{45E97A63-F870-408A-B259-2933F7EABF74}`, Eigenschaft `Location` als JSON `{"latitude":…, "longitude":…}`), `Intervall` (Minuten, 10–120, Standard 15), `Tage` (1–7, Standard 7).
- Abruf (Timer per RequestAction-Ident `Abrufen`, wie Kalender; zusätzlich öffentliche Funktion `WTR_Abrufen(int $id)`):
  `https://api.open-meteo.com/v1/forecast?latitude=<B>&longitude=<L>&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,precipitation,wind_speed_10m&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,precipitation_sum,sunrise,sunset&timezone=Europe%2FBerlin&forecast_days=<Tage>&wind_speed_unit=kmh`
  Timeout 10 s, Fehler → Status 201 + Meldung im Log, letzte gute Daten bleiben.
- Variablen (Ident, Profil): `Temperatur` (~Temperature), `Gefuehlt` (~Temperature), `Feuchte` (~Humidity), `Wind` (~WindSpeed.kmh), `Niederschlag` (Float, mm), `Zustand` (String, deutscher Text), `Code` (Integer, WMO-Code), `LetzteAktualisierung` (~UnixTimestamp). `LetzteAktualisierung` wird bei jedem erfolgreichen Abruf gesetzt (auch wenn gleich) → Display-Modul hört darauf.
- Öffentliche Funktion `WTR_Daten(int $id): string` → JSON (Display-fertig, siehe 2), aus dem Attribut der letzten Antwort.
- WMO-Code → deutscher Text und Symbol (FontAwesome-Solid-Namen, die in `firmware/main/fa_symbole.h` vorkommen), Tag/Nacht über `is_day` (nur „jetzt“):
  | WMO | Text | Symbol Tag / Nacht |
  |---|---|---|
  | 0 | Klar | `sun` / `moon` |
  | 1 | Überwiegend klar | `cloud-sun` / `cloud-moon` |
  | 2 | Teilweise bewölkt | `cloud-sun` / `cloud-moon` |
  | 3 | Bedeckt | `cloud` |
  | 45, 48 | Nebel | `smog` |
  | 51, 53, 55, 56, 57 | Nieselregen | `cloud-rain` |
  | 61, 63, 66, 80, 81 | Regen | `cloud-showers-heavy` bei 65/82, sonst `cloud-rain` |
  | 65, 67, 82 | Starkregen | `cloud-showers-heavy` |
  | 71, 73, 75, 77, 85, 86 | Schnee | `snowflake` |
  | 95, 96, 99 | Gewitter | `cloud-bolt` |
  Unbekannt → „—“, `cloud`.
- README.md (Deutsch) wie bei Kalender; form.json mit den Eigenschaften und Knopf „Jetzt abrufen“.

## 2. Datenformat (`WTR_Daten` und MQTT)

```json
{"v":1,"ts":1765200000,
 "jetzt":{"t":4.3,"g":1.2,"rh":87,"wind":14,"n":0.2,"code":61,"sym":"cloud-rain","txt":"Regen"},
 "tage":[{"d":"2026-12-08","wt":"Di","sym":"cloud-rain","txt":"Regen","max":6.1,"min":2.0,"rp":80,"rmm":4.2},
         {"d":"2026-12-09","wt":"Mi","sym":"cloud-sun","txt":"Teilweise bewölkt","max":7.0,"min":1.5,"rp":20,"rmm":0.0}]}
```
- `wt`: deutscher Wochentag kurz; erster Tag = heute.
- Temperaturen auf 0,1 °C gerundet; `rp` Regenwahrscheinlichkeit % (ganzzahlig), `rmm` mm.
- Ohne Daten (noch kein Abruf): `{"v":1,"ts":0,"jetzt":null,"tage":[]}` – Display-Modul und Firmware müssen `jetzt: null` vertragen. `ts` = Zeit des Abrufs. Tagessymbole immer in Tag-Variante.
- Status 202 im Wetter-Modul = kein Standort.

## 3. Display-Modul: Kachel `wetter`

| Typ | Vorlage | Standard | erlaubt |
|---|---|---|---|
| `wetter` | „Wetter“ (Untertitel „jetzt + Vorhersage“) | 2×1 | jede |

- `optionen.wetter = {"instanz": 0, "tage": 5}`; `instanz` = Wetter-Instanz (Auswahl im Editor aus `bibliothek.wetter` = Liste `{id, name}`), Standard erste Instanz; `tage` 0–7 (Standard 5; 0 = nur „jetzt“).
- Warnungen „Kachel N: keine Wetter-Instanz …“.
- `RegisterMessage(<LetzteAktualisierung der Instanz>, VM_UPDATE)` → Paket senden. Außerdem beim Senden der config und bei „Alles senden“.
- MQTT `<topic>/wetter/<id>` (retained, nur bei Änderung): Daten aus `WTR_Daten`, `tage` auf `optionen.wetter.tage` gekürzt.
- `config` je Kachel: `"wetter": {"tage": 5}`.
- Editor: Abschnitt „Wetter“ (Instanz, Anzahl Tage), Vorschau mit echten Daten über `?api=vorschau` (bzw. Beispieldaten), Hinweis, wenn keine Wetter-Instanz existiert („Modul ‚Wetter (Open-Meteo)‘ anlegen“).

## 4. Firmware `ui_wetter.c/.h`

```c
void *ui_wetter_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);
void  ui_wetter_paket(void *h, const cJSON *paket);
void  ui_wetter_freigeben(void *h);
```
- ui.c: `KT_WETTER` als INHALT_MODUL (wie Diagramm), kein Tippen; `ui_wetter_setzen(id, paket)`; mqtt_anbindung.c: `wetter/<id>` → `ui_wetter_setzen`.
- Layout nach Größe:
  - **1×1**: großes Symbol, darunter Temperatur groß, darunter Zustandstext klein (gekürzt).
  - **2×1 (breiter als hoch)**: links „jetzt“ (Symbol, Temperatur, Text, „gefühlt x°“), rechts bis zu `tage` Spalten (so viele, wie passen, mind. ~70 px je Spalte): Wochentag, Symbol, Max (weiß) / Min (70 %), Regen % (blau, nur wenn ≥ 10 %).
  - **höher als breit / 2×2 und größer**: oben „jetzt“ groß (Symbol + Temperatur, Text, gefühlt, Feuchte, Wind), darunter Tageszeilen (Wochentag, Symbol, Regen %, Min–Max).
  - Kacheltext als Überschrift, falls gesetzt.
- Statisch: Objekte einmal je Paket setzen, keine Timer, keine Eigenzeichnung (Wischen bleibt flüssig).
- Kein Paket: Symbol `cloud`, „–“.
