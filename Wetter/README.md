# Modul „Wetter“ (Open-Meteo)

Ruft die aktuelle Wetterlage und die Tagesvorhersage bei [Open-Meteo](https://open-meteo.com) ab
(kostenlos, ohne Konto und ohne Schlüssel) und stellt sie für die Kachel `wetter` des Wanddisplays bereit
(Schnittstelle: [docs/schnittstelle-kacheln-6.md](../docs/schnittstelle-kacheln-6.md), Abschnitte 1 und 2).
Nur lesen, keine Bibliotheken.

## Einrichtung

1. Instanz „Wetter (Open-Meteo)“ anlegen (Präfix `WTR`).
2. **Breite** / **Länge** in Grad eintragen – oder beide auf 0 lassen: dann gilt der Standort der
   Symcon-Standortsteuerung (Kern-Instanzen › Location Control, Eigenschaft `Location`).
3. **Abruf alle** (Minuten, 10–120, Standard 15), **Vorhersage** (Tage, 1–7, Standard 7; erster Tag = heute).
4. Im Display-Modul in der Kachel `wetter` unter `optionen.wetter.instanz` diese Instanz wählen.

Nach dem Speichern wird nach etwa 2 s abgerufen, danach im eingestellten Intervall
(Timer `Abruf` → `RequestAction`-Ident `Abrufen`).

## Variablen und Funktionen

| Ident | Typ / Profil | Inhalt |
|---|---|---|
| `Temperatur` | Float `~Temperature` | Lufttemperatur 2 m, °C (0,1) |
| `Gefuehlt` | Float `~Temperature` | gefühlte Temperatur, °C (0,1) |
| `Feuchte` | Integer `~Humidity` | relative Luftfeuchte, % |
| `Wind` | Float `~WindSpeed.kmh` | Wind 10 m, km/h |
| `Niederschlag` | Float `WTR.Niederschlag` („ mm“, 1 Nachkommastelle; wird bei Bedarf angelegt) | Niederschlag des aktuellen Intervalls, mm |
| `Zustand` | String | deutscher Text, z. B. „Teilweise bewölkt“ |
| `Code` | Integer | WMO-Wettercode (-1 = unbekannt) |
| `LetzteAktualisierung` | Integer `~UnixTimestamp` | Zeit des letzten **erfolgreichen** Abrufs; wird bei jedem erfolgreichen Abruf gesetzt (auch ohne Änderung). Das Display-Modul beobachtet sie (`VM_UPDATE`) und sendet dann `<topic>/wetter/<id>`. |

- `WTR_Daten(int $InstanzID): string` – Display-fertiges JSON (Format Abschnitt 2) aus der letzten guten Antwort:

  ```json
  {"v":1,"ts":1796764041,
   "jetzt":{"t":0.4,"g":-2.6,"rh":100,"wind":6,"n":0.0,"code":45,"sym":"smog","txt":"Nebel"},
   "tage":[{"d":"2026-12-08","wt":"Di","sym":"cloud-rain","txt":"Regen","max":7.2,"min":0.1,"rp":100,"rmm":1.1},
           {"d":"2026-12-09","wt":"Mi","sym":"cloud-rain","txt":"Regen","max":6.8,"min":0.2,"rp":100,"rmm":8.9}]}
  ```

  `ts` = Zeit des Abrufs (wie `LetzteAktualisierung`); `t`/`g`/`max`/`min`/`n`/`rmm` auf 0,1 gerundet,
  `rh`, `wind` (km/h) und `rp` (Regenwahrscheinlichkeit %) ganzzahlig; `wt` = deutscher Wochentag kurz
  (Mo … So, unabhängig von der PHP-Locale). Fehlende Einzelwerte werden zu 0; ein Tag ohne Max/Min beendet die Liste.
  Noch keine Daten: `{"v":1,"ts":0,"jetzt":null,"tage":[]}`.
- `WTR_Abrufen(int $InstanzID): bool` – sofort abrufen (auch Timer und Knopf „Jetzt abrufen“).

Status: 102 aktiv, 201 Abruf fehlgeschlagen (Netzwerk, Zeitüberschreitung 10 s, HTTP-Fehler, ungültige Antwort),
202 kein Standort. Bei Fehlern bleiben die zuletzt gelesenen Daten erhalten; Meldung im Log nur beim Wechsel des Status.

## Wettercodes

Symbole sind FontAwesome-Solid-Namen aus `firmware/main/fa_symbole.h`. Tag/Nacht (`is_day`) gilt nur für „jetzt“,
die Tagesvorhersage verwendet immer das Tagsymbol.

| WMO | Text | Symbol Tag / Nacht |
|---|---|---|
| 0 | Klar | `sun` / `moon` |
| 1 | Überwiegend klar | `cloud-sun` / `cloud-moon` |
| 2 | Teilweise bewölkt | `cloud-sun` / `cloud-moon` |
| 3 | Bedeckt | `cloud` |
| 45, 48 | Nebel | `smog` |
| 51, 53, 55, 56, 57 | Nieselregen | `cloud-rain` |
| 61, 63, 66, 80, 81 | Regen | `cloud-rain` |
| 65, 67, 82 | Starkregen | `cloud-showers-heavy` |
| 71, 73, 75, 77, 85, 86 | Schnee | `snowflake` |
| 95, 96, 99 | Gewitter | `cloud-bolt` |
| sonst | — | `cloud` |

## Abfrage

```
https://api.open-meteo.com/v1/forecast?latitude=<B>&longitude=<L>
  &current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,precipitation,wind_speed_10m
  &daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,precipitation_sum,sunrise,sunset
  &timezone=Europe%2FBerlin&forecast_days=<Tage>&wind_speed_unit=kmh
```

Koordinaten werden mit 4 Nachkommastellen (Punkt) gesendet. Die Antwort enthält `current.*` (Zeit `JJJJ-MM-TTThh:mm`
in Europe/Berlin) und `daily.*` als Listen mit `daily.time` = `JJJJ-MM-TT`. `sunrise`/`sunset` werden abgefragt und
gespeichert, aber (noch) nicht ausgegeben.
