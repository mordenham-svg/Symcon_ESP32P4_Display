# Recherche: Verlauf, Energie, Wetter und Uhr bei Tessera – Abgleich mit unserem Konzept

Stand der Recherche: Dezember 2026. Quelle ist die Tessera-Anleitung (alle drei Seiten waren ladbar). Beschreibung in eigenen Worten. Abgeglichen wird mit `docs/konzept-editor.md` (6, 6.1, 6.2) und `docs/energie-kacheln.md` (beide unverändert; Ergänzungen sind hier nur als Liste vorgeschlagen).

Kennzeichnung: **zu prüfen** = nicht belegt oder von Version/Hardware abhängig. Aussagen über Tessera stammen nur aus der Anleitung; was dort nicht steht, ist als „nicht dokumentiert“ vermerkt.

Abruf der Seiten: Verlauf, Energie und Wetter/Uhr/Sonne waren erreichbar. Navigation (Slugs): `/docs/tiles/history`, `/docs/tiles/energy`, `/docs/tiles/weather`.

---

## 1. Tessera: Verlaufsgrafiken (History graphs)

### Darstellung
- **Grafik auf der Sensor-Kachel** (Anzeigeart „Graph“): geglättete Linie mit weicher Füllung darunter. Zeitraum der Kachel wählbar: 1 h, 6 h oder 24 h.
- **Je Größe:** Bei doppelt breiter Kachel steht die Grafik neben dem Wert; bei hoher Kachel unter dem Wert. Bei einer Zähler-/Meter-Kachel mit „Ring“ zeigt eine lange Kachel mit genug Platz in der rechten Hälfte die letzten 24 h.
- Nur numerische Sensoren; bei Text/Status warnt der Editor, dass die Grafik leer bleibt, und schlägt eine andere Anzeige vor.

### Bedienung
- **Sensor / Status-Sensor:** Tippen oder Halten öffnet die Verlaufskarte.
- **Schalter / Ja-Nein-Helfer:** Halten (Tippen schaltet).
- **Person:** Halten = Verlauf, Tippen = Karte (falls das Display eine Karte kann).
- **Zahl-Helfer:** Tippen oder Halten.
- **Kreis der Energie-Kachel:** Tippen.
- Zurück-Taste oben links schließt die Karte.

### Detailkarte
- Bereichstasten unten: **1 Stunde, 24 Stunden, 1 Woche**; Start mit 24 h (oder 1 h, wenn die Kachel auf 1 h steht).
- **Numerisch:** Linie durch 24 Mittelwerte des Bereichs, runde Achsenschritte, Uhrzeiten darunter, aktueller Wert oben, **Höchst- und Tiefstwert mit Zeitpunkt**, rechtes Ende mit „Jetzt“ markiert.
- **Zustandswerte** (an/aus, zuhause/weg, offen/zu, auch Text/Datum): **Zeitleiste**, darunter je Zustand die Gesamtdauer und wie oft er begann („einmal“, „3-mal“).
- **Halten und Wischen auf der Grafik** liest einen Zeitpunkt ab (Wert/Zustand und Zeit; bei Zahlen der Hinweis, dass es ein Mittelwert des Abschnitts ist). Loslassen stellt den aktuellen Wert wieder her.
- Meldungen: „Verlauf wird geladen …“, „Kein Verlauf in diesem Zeitraum“, „Kein Verlauf verfügbar“ (keine Antwort nach 8 s), „Keine Daten“ (Finger auf Lücke, z. B. Sensor nicht verfügbar).

### Datenweg und Konfiguration
- Das Display fordert den Verlauf beim Öffnen und bei Bereichswechsel an; die App/Integration liest ihn aus dem Recorder von Home Assistant. 1 h = Rohänderungen, 24 h und 1 Woche = stündliche Langzeitstatistik (Rückfall auf Änderungen, wenn keine Statistik). Mehrere Sensoren hinter einem Kreis (z. B. zwei Solar-Felder) werden **summiert**.
- **Zwischenspeicher** in der App: 30 s (1 h), 2 min (24 h), 10 min (1 Woche).
- Läuft auf jedem Display, auch dem kleinsten.
- Optionen: Anzeigeart „Graph“, Zeitraum der Kachel (1/6/24 h). Wenige weitere Optionen.

---

## 2. Tessera: Energie

### Darstellung
- **Kreise** für Solar, Netz und Batterie mit aktueller Leistung. Netz zeigt Bezug und Einspeisung, Batterie Laden/Entladen und **Ladestand in %**.
- **Haus in der Mitte**, Ring nach aktueller Quelle gefärbt; bei höchstens einem Verbraucher steht dort der Hausname.
- **Flusslinien** zwischen Quellen, Haus und Verbrauchern.
- **Bis zu vier Verbraucher-Plätze** um das Haus (Reihenfolge der Energie-Einstellungen); weitere werden, beginnend mit den kleinsten, zu **„Andere“** zusammengefasst. **„Nicht erfasst“** (grau, ab 1 W) = Hausverbrauch ohne Messung, letzter Platz.
- Haus ohne Solar/Batterie zeigt nur vorhandene Kreise. Farben wie in Home Assistant (hell/dunkel); Zahlenformat vom Display.
- **Flussart wählbar:** bewegte Punkte (schneller bei mehr Leistung) oder **Linien mit Pfeilen** (nichts bewegt sich; Linienstärke wächst in zwei Stufen bis 2 kW, Pfeil in der Mitte zeigt die Richtung). Auf E-Paper stehen die Punkte still.
- **Größen:** Standard 2 × 2, sonst kleinste passende. Auf kleinen Displays eigene Seite bzw. volle Höhe. Größere Kachel = Namen unter den Kreisen, Pfeile neben den Zahlen, mehr Verbraucher; Diagramm **dreht sich hochkant**, wenn die Kreise dadurch größer werden.

### Bedienung
- **Antippen eines Kreises mit Sensor** öffnet dessen Verlaufskarte (1 h / 24 h / 1 Woche, Summe bei mehreren Sensoren). Haus, „Andere“ und „Nicht erfasst“ reagieren nicht. Halten ist nicht dokumentiert. **Kein Umschalter Leistung/Tagessumme** auf der Kachel.

### Datenquelle und Konfiguration
- Alles aus den **Energie-Einstellungen von Home Assistant** (Leistungssensor W/kW für Netz, Solar, Batterie; Prozent-Sensor für Ladestand; Leistungssensoren der Verbraucher). Ein reiner kWh-Zähler genügt nicht. Einstellungen werden alle 5 min neu gelesen; Sensorwerte erscheinen sofort. Ohne Leistungssensoren: Hinweistext „Keine Leistungssensoren in den Energie-Einstellungen“.
- Einstellungen der Kachel: Name, Flussart (Punkte/Linien), Pastell-Hintergrund. Sonst nichts – die Zuordnung steckt in Home Assistant.
- Grenzen: Aktualisierung pausiert bei Display-Schlaf, Kachel auf anderer Seite oder offener Karte (Energie sparen); Speicher ca. 4–8 KB je Kachel. Firmware ab 0.47 (Energie), 0.53 („Nicht erfasst“, Ladestand, Linienmodus).
- **Nicht vorhanden:** Tagesbalken, Leistungsprofil, Summentabelle, Gas/Wasser, CO₂-Anteil. Das Energie-Dashboard der Vorlage (Screenshot) geht damit **weit über Tessera hinaus**.

---

## 3. Tessera: Wetter, Uhr, Sonne

### Wetter-Kachel – Darstellung
- Anzeigearten: **Name und Status** (Symbol, Name, Temperatur), **Großer Wert** (große Temperatur, kleines Symbol), **Tagesvorhersage**, **Stundenvorhersage**.
- **Tagesvorhersage:** Tage als Spalten mit Tag, Symbol, Max, Min, Regenwahrscheinlichkeit. Eine Zeile hoch: aktuelles Wetter daneben + bis zu **5 Tage**; größer: bis zu **7 Tage**, dazu Wochen-Temperaturlinie und **Regenbalken** mit Menge und Wahrscheinlichkeit.
- **Stundenvorhersage:** ab 2 Zeilen Temperaturkurve mit Zeitachse und Stundenregen; eine Zeile hoch: je Stunde eine Spalte mit Zeit, Symbol, Temperatur.
- Vorhersagearten brauchen mindestens 2 Spalten Breite. Gibt der Wetterdienst keine Vorhersage (z. B. nur Tage), bietet der Editor sie nicht an und meldet es.

### Wetter-Karte (Antippen)
- Aktuelles Wetter mit Zustand in Landessprache, Tages-Max/-Min, **gefühlte Temperatur**.
- Feuchte, Windgeschwindigkeit und -richtung, Luftdruck, Sicht (wenn geliefert und Platz).
- Vorhersage mit **Umschalter Tage/Stunden** (nur wenn Stundendaten vorhanden); Karte startet auf Stunden, wenn die Kachel Stundenvorhersage zeigt. Halten ist nicht dokumentiert.

### Uhr-Kachel
- Vier Stile: **Digital** (große Ziffern, Datum darunter), **Analog** (Sekundenzeiger nur im Wachzustand; im Standby minütlich), **Einfaches Zifferblatt** (gefüllt, vier Striche, acht Punkte, hell/dunkel nach Thema), **Klappzahlen** (Stunden/Minuten auf zwei Klappkarten).
- Zeit, Datum, 24 h/AM-PM aus den Display-Einstellungen („Uhr, Sprache und Formate“). **Antippen tut nichts**, keine Aktion einstellbar. Bettuhr und Bildschirmschoner haben eigene Uhrenseiten (nicht Teil dieser Seite).

### Sonnen-Kachel
- Aus der Sonnen-Entität: **Name und Status** (Auf-/Untergang, sonst „über/unter dem Horizont“), **Großer Wert** (Zeiten groß), **Sonnenbahn** (Tagesbogen mit aktueller Position, ab 2 Spalten). Symbol bernstein bei Tag, indigo bei Nacht. Antippen = Karte mit Status, Auf- und Untergang.

### Optionen (alle drei)
Name, Anzeigeart, „Beim Antippen“ (Automatisch/Steuerung öffnen = Karte, Nur ansehen, Aktion ausführen), Pastell-Hintergrund, zweite Zeile, Laufschrift für lange Namen/zweite Zeile, Symbol (nur Wetter). Beim Überfahren einer Anzeigeart zeigt der Editor eine **Vorschau auf der Kachel**.

Nicht dokumentiert: Aktualisierungsintervalle, genaue Pixel-/Rasterbereiche, Halten.

---

## 4. Symcon-Seite (unsere Umsetzung)

### Archiv (`AC_GetAggregatedValues`)
- Bereits in `docs/energie-kacheln.md` Abschnitt 1 ausgearbeitet (Stufen, Zähler-Aggregation, Limit 10 000, Cache). Für **`verlauf`** (allgemein) zusätzlich:
  - 1 h: Stufe 6 (1 min) oder `AC_GetLoggedValues` mit Ausdünnen; 24 h: Stufe 0 (stündlich) oder Stufe 5/8 für feinere Kurve; 1 Woche: Stufe 0 (168 Sätze) oder Stufe 1 bei Tageswerten. Je Bereich auf etwa **24–96 Punkte verdichten** (Display braucht nicht mehr).
  - **Min/Max mit Zeitpunkt** liefern `AC_GetAggregatedValues` direkt (`Min`, `Max`, `MinTime`, `MaxTime` je Periode) – genau, was Tesseras Karte mit „Höchst/Tiefst + wann“ zeigt, ohne eigene Auswertung.
  - **Zustandsverläufe (bool/Profil mit Assoziationen):** `AC_GetLoggedValues` (Rohwerte mit `Duration`) liefert Zeitleiste, Gesamtdauer und Anzahl direkt; Summe der `Duration` je Wert. Aggregation hilft hier nicht.
  - Voraussetzung: Variable ist archiviert; Editor-Hinweis „nicht archiviert“ wie in energie-kacheln.md 3.2.
  - **Abfrage nur bei Bedarf** (Karte öffnen = Anfrage per MQTT an das Modul), nicht als Dauerpush; Zwischenspeicher im Modul ähnlich Tessera (30 s / 2 min / 10 min).
- Die bei Tessera mögliche **Summe mehrerer Sensoren** (zwei PV-Felder) ist im Symcon-Modul leicht über mehrere Variablen je Rolle abbildbar (Reihen addieren).

### Wetter-Modul
- Konzept 6.1: eigenes Modul mit Google Weather API (aktuell, Tage, Stunden). Die von Tessera gezeigten Felder lassen sich damit abdecken: Zustand, Temperatur, **gefühlt**, Feuchte, Wind (Geschwindigkeit und Richtung), Druck, Regenwahrscheinlichkeit. **Sicht und Regenmenge** sind laut Konzept nicht ausdrücklich genannt; ob die Google-Antwort Sichtweite und Niederschlagsmenge je Stunde/Tag liefert, ist **zu prüfen**.
- Alternative/Ergänzung: Open-Meteo (ohne Konto, DWD-Daten) als zweite Quelle (im Konzept bereits vorgesehen). **Sonnenauf-/-untergang** liefert Open-Meteo (daily `sunrise`/`sunset`); alternativ rechnet Symcon dies selbst: im Standort-Kern gibt es die Variablen „Sonnenaufgang/-untergang“ (Location-Instanz, **zu prüfen**, welche Variablen in Symcon 8 vorhanden sind). Das wäre ohne Fremd-API und ohne Kosten möglich.
- Ob ein fertiges Symcon-Wettermodul (Store) sinnvoll wäre, ist **nicht untersucht**; das Konzept entscheidet für ein eigenes Modul, damit das Zustandsmapping auf feste Symbole kontrolliert bleibt.

### Uhrzeit per SNTP
- Die Uhr-Kachel zeigt die Zeit des **Displays**, nicht von Symcon. Auf dem ESP32-P4 per SNTP (ESP-IDF `esp_sntp`, Server z. B. `pool.ntp.org` oder lokale Fritz-Box/NTP-Server, über das Modul konfigurierbar) und **Zeitzone per `setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3")` + `tzset()`** für Sommerzeit mit Umstellung. Beides Standard in ESP-IDF; konkrete Version/Namen in der verwendeten IDF **zu prüfen**.
- Zeitzonenstring sendet das Modul im `config` (Symcon kennt die Zeitzone), damit das Display ohne Webzugriff auskommt. Ohne Internet: NTP-Server im LAN (z. B. Router) oder Symcon-Zeit per MQTT (`ts` im Paket) als Rückfall.
- Vor dem ersten SNTP-Abgleich zeigt die Uhr „--:--“ statt falscher Zeit. Datums- und Wochentagsnamen deutsch im Firmware-Textspeicher (Tessera nimmt sie aus der Display-Sprache).
- Auch die Archiv-Auswertung (Mitternacht, 23/25-Stunden-Tag) hängt an korrekter Zeit; im Modul gilt die Symcon-Zeit.

---

## 5. Abgleich: Was macht Tessera anders oder zusätzlich?

| Thema | Tessera | Unser Stand | Bewertung |
|---|---|---|---|
| Verlaufskarte | Bereichstasten 1 h/24 h/1 Woche; Min/Max mit Zeit; Wischen liest Zeitpunkt; Zeitleiste für Zustände mit Dauer und Anzahl | `verlauf`: „Karte mit großem Verlauf“, Bereiche nicht festgelegt; Zustände nicht erwähnt | **Ergänzen** |
| Verlauf-Zugang | Antippen/Halten **jeder** Sensor-/Zahlkachel öffnet Verlauf; Schalter/Person per Halten | `verlauf` ist eigener Typ; Verlauf nur über Kreis in `energie` (Antippen, „später“) | **Übernehmen:** Verlaufskarte als Funktion jeder Wert-/Statuskachel |
| Mini-Grafik auf Sensor-Kachel | Anzeigeart „Graph“ (Linie + Füllung, 1/6/24 h) neben/unter dem Wert | `wert`: Zahl, Ring, Skala, LCD; keine Mini-Linie | **Übernehmen** (Anzeigeart `graph` für `wert`) |
| Ladezustand/Rückmeldungen | Meldungen „lädt“, „kein Verlauf“, 8-s-Zeitlimit | nicht beschrieben | **Übernehmen** |
| Energie-Fluss | Kreise Solar/Netz/Batterie/Haus, bis 4 Verbraucher plus „Andere“ und „Nicht erfasst“, Punkte oder Pfeile, Drehung hochkant | `energie`: 7 Kreise (CO₂, PV, Gas, Netz, Haus, Batterie, Wasser) + bis 4 Verbraucher; nur Punkte | Wir haben **mehr Kreise**, aber es fehlen **„Andere“ (Zusammenfassung)**, **„Nicht erfasst“**, **Pfeilmodus**, **Hochkant-Drehung** |
| Energie-Tagesansicht | nicht vorhanden | Umschalter W/kWh, `balken`, `leistung`, `summen` | Wir sind **weiter**; nichts zu übernehmen |
| Energie-Quelle | Konfiguration steckt in HA-Energie-Einstellungen | Zuordnung je Kachel im Editor | Unsere Variante nötig (Symcon hat kein Energie-Dashboard); Vorbild nur bei **Vorbelegung** denkbar |
| Energiesparen | Aktualisierung pausiert bei Schlaf, anderer Seite, offener Karte | `energie-kacheln.md` 4.3: Timer nur bei sichtbarer Kachel, Ruhemodus | **Deckungsgleich**; „offene Karte“ ergänzen |
| Wetter-Anzeigearten | 4 Arten, Vorschau beim Überfahren | 6.1 beschreibt Größen, keine wählbaren Arten | **Ergänzen:** Anzeigeart je Kachel wählbar (Status / großer Wert / Tage / Stunden) |
| Wetter je Größe | 1 Zeile: aktuelles Wetter + 5 Tage; größer: 7 Tage, Wochenlinie, Regenbalken mit Menge | 6.1 ähnlich (5 Tage, 7 Tage, Kurve, Regenbalken) | **Deckungsgleich** |
| Wetter-Karte | gefühlt, Feuchte, Wind (Richtung), Druck, Sicht; Umschalter nur wenn Stundendaten | 6.1 Variablen: Feuchte, Wind, Druck, gefühlt, Regen; **Sicht** fehlt; Windrichtung nicht ausdrücklich | **Ergänzen** |
| Sonne | eigene Kachel (Auf-/Untergang, Sonnenbahn) | nicht vorgesehen | **Neu**, billig mit Symcon-Standort oder Open-Meteo |
| Uhr | 4 Stile, Sekundenzeiger nur wach, keine Aktion | `uhr`: digital, analog (6) | **Ergänzen:** Sekundenzeiger nur im Wachzustand, Standby minütlich (Energie, Flackern) |
| Bettuhr/Bildschirmschoner | eigene Seiten | „später/optional“ | bleibt später |
| „Beim Antippen“ | je Kachel Automatisch/Nur ansehen/Aktion | nicht allgemein | **Übernehmen** (Option `antippen` je Kachel) |
| Zweite Zeile, Laufschrift | vorhanden | nicht erwähnt | optional (Aufwand klein) |
| Pastell-Hintergrund | je Kachel | Farben fest/änderbar | optional |
| Vorschau beim Überfahren | Anzeigeart zeigt sich auf der Kachel | Editor-Vorschau mit Beispielwerten (energie-kacheln.md 3.2 Nr. 5) | Ähnlich; **Überfahren-Vorschau** ist angenehm |

---

## 6. Empfehlungen (Priorität und Aufwand)

Aufwand in Personentagen (Modul/Editor/Firmware zusammen), jeweils zusätzlich zu den bereits geplanten Tagen in `energie-kacheln.md` Abschnitt 6 und `konzept-editor.md` Abschnitt 7. Schätzungen, nicht gemessen.

| Prio | Empfehlung | Aufwand (Tage) |
|---|---|---|
| 1 | **Verlaufskarte als Funktion** jeder Wert-/Status-/Schalterkachel (Halten), nicht nur eigener Typ `verlauf`; Bereiche 1 h / 24 h / 1 Woche, Daten auf Anfrage (`<topic>/anfrage/verlauf` → Antwort), Min/Max mit Zeit, Cache im Modul | 4–5 |
| 1 | **Zustandskarte** (Zeitleiste, Gesamtdauer, Anzahl) für Bool/Profil-Variablen über `AC_GetLoggedValues` | 1,5 |
| 1 | **Wetter: Anzeigeart je Kachel wählbar** (Status / großer Wert / Tage / Stunden), Karte mit Umschalter Tage/Stunden; Stundenumschalter nur bei vorhandenen Stundendaten | im Rahmen 6.1 (+0,5) |
| 1 | **Uhr-Kachel mit SNTP und Zeitzone**: Sekundenzeiger nur im Wachzustand | 1–1,5 (Firmware 1, Modul 0,5) |
| 2 | **Energie: „Andere“ (kleinste Verbraucher zusammenfassen) und „Nicht erfasst“** (Haus − Summe der Verbraucher, ab 1 W); Rechnung im Modul | 1 |
| 2 | **Energie: Pfeilmodus** als Alternative zu Punkten (CPU-sparend, auch für E-Paper-artige Ruhe) | 1 |
| 2 | **Mini-Graph auf `wert`** (Linie mit Füllung, 1/6/24 h; Daten per Verlauf-Topic, selten aktualisiert) | 2 |
| 2 | Wetter-Karte um **Windrichtung, Sicht, Tagesmax/-min** ergänzen, sofern die Google-API sie liefert (sonst Open-Meteo) | 0,5 |
| 2 | **Option `antippen`** je Kachel (automatisch / nur ansehen / Aktion) | 1 |
| 3 | **Sonnen-Kachel** (Auf-/Untergang, Sonnenbahn) | 1,5 |
| 3 | Energie: **Hochkant-Drehung** des Flussbilds bei hohen Kacheln (zum 720 × 1280-Display passend) | 1 |
| 3 | Editor: Vorschau beim Überfahren der Anzeigeart; Laufschrift/zweite Zeile; Pastell-Hintergrund | 1–2 |
| 3 | Wischen auf dem Verlauf (Zeitpunkt ablesen) | 1 |
| – | Bettuhr/Bildschirmschoner, weitere Uhr-Stile (Klappzahlen) | später |

**Nicht übernehmen:** Tesseras Zuordnung über Home-Assistant-Energie-Einstellungen (bei uns Symcon-Variablen je Kachel); Beschränkung auf Leistungssensoren (wir brauchen Zähler und Tageswerte, das ist unser Vorteil).

## 7. Ergänzungen an unseren Dateien (nur Liste, nichts geändert)

`docs/konzept-editor.md`
1. Abschnitt 6, Zeile `verlauf`: Bereiche 1 h/24 h/1 Woche festlegen, Verlauf als Karte auch von `wert`, `status`, `schalter`, `energie`-Kreis aus; Daten auf Anfrage, nicht dauernd gesendet.
2. Zeile `wert`: Anzeigeart „Graph“ (Linie mit Füllung, 1/6/24 h) ergänzen.
3. Zeile `uhr`: Stile (digital, analog, optional Klappzahlen), SNTP/Zeitzone, Sekundenzeiger nur im Wachzustand, Tippen ohne Aktion.
4. Abschnitt 6.1: Anzeigearten wählbar (Status, großer Wert, Tage, Stunden); Karte mit Wind (Richtung), Sicht, gefühlt, Max/Min; Hinweis, dass Umschalter nur bei Stundendaten erscheint; **Sonnen-Kachel** als Typ `sonne` aufnehmen.
5. Abschnitt 6.2 und Tabelle: „Andere“ und „Nicht erfasst“ bei Verbrauchern; Pfeilmodus; Hochkant-Drehung.
6. Allgemein (Abschnitt 4.x/6): Option `antippen` je Kachel.
7. Aufwandstabelle (Abschnitt 7): Zeilen für Verlaufskarte (4–5 Tage), Zustandskarte (1,5), SNTP-Uhr (1–1,5), Sonne (1,5).

`docs/energie-kacheln.md`
1. Abschnitt 0/2: neue Pakete `verlauf/<id>` (Antwort auf Anfrage) und Topic für Anfrage `anfrage/verlauf`; Retain-Entscheidung (Antwort nicht retained).
2. Abschnitt 2.2 `energie`: Felder `andere` und `nicht_erfasst` (Haus − Σ Verbraucher) sowie Reihenfolge der Verbraucher-Plätze (4 + „Andere“).
3. Abschnitt 3.1: `energie.fluss` = `punkte` | `pfeile`; Option `verbraucher` mit Name/Symbol/Quelle.
4. Abschnitt 4.2/4.3: Pfeilvariante der Linien (Linienstärke in 2 Stufen bis ca. 2 kW), Animation auch bei offener Detailkarte pausieren.
5. Abschnitt 1.5 Cache: Karten-Cache 30 s / 2 min / 10 min je Bereich; Abschnitt 1.4: Min/Max aus `Min`/`Max`/`MinTime`/`MaxTime`.
6. Antippen eines Kreises (4.2: „später“) als konkrete Funktion mit Verlaufskarte planen; Summenbildung mehrerer Variablen je Rolle ergänzen.
7. Offene Punkte: Open-Meteo/Google-Felder (Sicht, Regenmenge), Standort-Variablen für Sonnenzeiten in Symcon 8.

---

## Quellen

- Tessera, Navigation (Lichter-Seite, Slugs): https://tessera-maxgramser.on-forge.com/docs/tiles/lights
- Tessera, History graphs: https://tessera-maxgramser.on-forge.com/docs/tiles/history
- Tessera, Energy: https://tessera-maxgramser.on-forge.com/docs/tiles/energy
- Tessera, Weather and clock: https://tessera-maxgramser.on-forge.com/docs/tiles/weather
- Symcon, AC_GetAggregatedValues: https://www.symcon.de/en/service/documentation/module-reference/core-instances/archive-control/ac-getaggregatedvalues/
- Symcon, AC_GetLoggedValues: https://www.symcon.de/en/service/documentation/module-reference/core-instances/archive-control/ac-getloggedvalues/
- Projekt: `docs/konzept-editor.md` (6, 6.1, 6.2), `docs/energie-kacheln.md`

Hinweis zur Belegbarkeit: Die Symcon-Angaben zu Sonnenzeiten, SNTP/Zeitzone in der ESP-IDF und zu den Feldern der Google Weather API wurden in dieser Recherche nicht an der Primärquelle geprüft (**zu prüfen**).
