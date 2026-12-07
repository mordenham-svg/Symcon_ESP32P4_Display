# Entwurf: Energiekacheln (`energie`, `summen`, `leistung`, `balken`)

Technischer Entwurf für vier neue Kacheltypen nach dem Vorbild eines Energie-Dashboards. Er ergänzt `docs/konzept-editor.md` (Abschnitt 6 und 6.2, dort ist nur der Energiefluss beschrieben) und hält sich an `docs/editor-schnittstelle.md` (0-basiert, Farbe als Ganzzahl `0xRRGGBB`, `-1` = Standard).

Kennzeichnung: **„zu prüfen“** = nicht verifiziert oder von der Hardware/Version abhängig.

## 0. Überblick

| Typ | Inhalt | Daten | Aktualisierung |
|---|---|---|---|
| `energie` | Kreise CO₂-neutral, PV, Gas, Netz, Haus (Mitte, Ring), Batterie, Wasser; Linien mit laufenden Punkten; Modus `leistung` (W) oder `tag` (kWh/m³) | Momentanwerte bzw. Tagessummen | 1× je Sekunde (nur bei Änderung) bzw. 60 s |
| `summen` | Tabelle „Quelle / Energie heute“ mit Farbfeld | Tagessummen | 60 s |
| `leistung` | Tageslinie in kW: PV-Fläche gelb (> 0), Batterie türkis (< 0 und > 0), Haus gestrichelt | Archiv, 15-min-Raster | 5 min + letzter Punkt 60 s |
| `balken` | Stundenbalken des Tages, gestapelt oder einfach, Tagessumme als Plakette | Archiv, Stundenwerte | 60 s (laufende Stunde), volle Neuberechnung zur vollen Stunde |

Grundsatz: **Das Symcon-Modul rechnet, die Firmware zeichnet.** Das Display bekommt fertige ganzzahlige Werte (W, Wh, Liter) und muss weder Archiv noch Vorzeichenlogik kennen. So bleibt die Firmware klein und Änderungen an Zuordnung/Zählerlogik brauchen kein Firmware-Update.

---

## 1. Symcon-Archiv

### 1.1 Archiv-Instanz finden

```php
// Archive Control ist eine Kerninstanz und genau einmal vorhanden
$archiv = IPS_GetInstanceListByModuleID('{43192F0B-135B-4CE7-A0A7-1475603F3060}')[0];
```

Im Modul einmal in `ApplyChanges()` bestimmen und im Attribut/Buffer halten. Prüfungen je Quelle: `AC_GetLoggingStatus($archiv, $vid)` (muss `true` sein) und `AC_GetAggregationType($archiv, $vid)` (0 = Standard, 1 = Zähler; Rückgabewerte zu prüfen, Seite dazu hat sich beim Abruf nicht öffnen lassen).

### 1.2 `AC_GetAggregatedValues`

```php
array AC_GetAggregatedValues(int $InstanceID, int $VariableID, int $Aggregationsstufe,
                             int $Start, int $Ende, int $Limit)
```

| Parameter | Bedeutung |
|---|---|
| `InstanceID` | Archiv-Instanz |
| `VariableID` | Variable |
| Stufe | 0 stündlich, 1 täglich, 2 wöchentlich (Mo–So), 3 monatlich, 4 jährlich, 5 = 5 min und 6 = 1 min (beide aus Rohdaten berechnet), 8 = 15 min (aus Rohdaten, ab Symcon 8.1) |
| `Start` / `Ende` | Unix-Zeit; `0` = von Anfang / bis jetzt. Es werden **ganze Perioden** abgefragt: `Start` wird auf den Beginn der Stunde/des Tages usw. gerundet |
| `Limit` | Maximalzahl; `0` = unbegrenzt, **harte Grenze trotzdem 10 000** |

Rückgabe: Array, **neuester Eintrag zuerst**, ohne Lücken bis zur aktuellen Zeit (die laufende, unvollständige Periode ist enthalten).

| Feld | Standard-Aggregation | Zähler-Aggregation |
|---|---|---|
| `TimeStamp` | Beginn der Periode (Unix) | gleich |
| `Duration` | Länge der Periode in s | gleich |
| `Avg` | Mittelwert | **Summe der positiven Deltas** der Periode (= Verbrauch) |
| `Min` / `Max` | kleinster/größter Wert | kleinstes/größtes positives Delta |
| `MinTime` / `MaxTime` | Zeitpunkt von Min/Max | gleich |

Zähler-Aggregation: Der erste archivierte Wert dient als Bezugspunkt, nur positive Deltas zählen (Beispiel der Doku: 500, 505, 520, 521 ergibt 0, 5, 15, 1). Ein Zählerreset oder Rückwärtssprung wird dadurch nicht als negativer Verbrauch gewertet.

Folgerungen für den Entwurf:

- **Zählervariablen (kWh, m³)** müssen am Archiv auf Aggregationstyp **Zähler** stehen (`AC_SetAggregationType($archiv, $vid, 1); AC_ReAggregateVariable($archiv, $vid);`). Dann liefert Stufe 0 direkt Wh/Stunde und Stufe 1 die Tagessumme im Feld `Avg`. Bei Typ Standard wäre `Avg` der Mittelwert des Zählerstands und damit falsch. Das Modul prüft das und zeigt im Editor eine Warnung („Variable X ist nicht als Zähler archiviert – Verbrauch wird falsch berechnet“) mit Schaltfläche „Korrigieren“.
- **Leistungsvariablen (W/kW)** bleiben Standard; Energie je Intervall = `Avg` × `Duration` / 3600. Bei vorzeichenbehafteten Leistungen (Netz, Akku) mittelt sich Bezug und Einspeisung innerhalb des Intervalls weg; für genaue Tageswerte deshalb getrennte Zähler (Bezug/Einspeisung, Laden/Entladen) bevorzugen. Mit Stufe 6 (1 min) lässt sich der Fehler verkleinern, kostet aber Rechenzeit.
- Stufe 5/6/8 werden aus Rohdaten berechnet und belasten das System bei vielen Rohdaten; deshalb Ergebnisse cachen (1.5).

### 1.3 `AC_GetLoggedValues`

```php
array AC_GetLoggedValues(int $InstanceID, int $VariableID, int $Start, int $Ende, int $Limit)
```

Rohwerte, neueste zuerst, Felder `TimeStamp`, `Value`, `Duration` (wie lange der Wert galt). Archiv speichert nur bei Wertänderung. Limit 10 000 hart. Doku warnt vor hoher Systemlast und empfiehlt für Mittel/Summen `AC_GetAggregatedValues`. Verwendung hier nur für: letzter Wert vor Mitternacht (`AC_GetLoggedValues($archiv,$vid,0,$mitternacht,1)`) als Zählerstand-Bezug, falls eine Zählervariable nicht als Zähler archiviert ist (Rückfall: Delta aus Stand jetzt minus Stand 00:00).

### 1.4 Typische Aufrufe

```php
$heute0 = strtotime('today 00:00');
$jetzt  = time();

// Tagessumme aus Zähler (Aggregationstyp Zähler): genau 1 Datensatz
$r = AC_GetAggregatedValues($archiv, $vid, 1, $heute0, $jetzt, 1);
$tagWh = isset($r[0]) ? (int) round($r[0]['Avg'] * 1000) : 0;   // Zähler in kWh -> Wh

// 24 Stundenwerte von heute, Index = Stunde
$h = array_fill(0, 24, null);
foreach (AC_GetAggregatedValues($archiv, $vid, 0, $heute0, $jetzt, 0) as $s) {
    $std = (int) date('G', $s['TimeStamp']);          // Zeitumstellung: 23/25 Stunden -> über TimeStamp, nicht Position
    $h[$std] = (int) round($s['Avg'] * 1000);          // Wh
}

// Leistungskurve in 15-min-Schritten (Stufe 8, ab Symcon 8.1; sonst Stufe 5 und je 3 Werte mitteln)
$p = AC_GetAggregatedValues($archiv, $vidPV, 8, $heute0, $jetzt, 0);   // höchstens 96 Sätze
$p = array_reverse($p);                                 // älteste zuerst
```

Einheiten: Variable in kWh → Faktor 1000 (Wh), in Wh → 1; Leistung in kW → 1000 (W). Der Faktor kommt aus der Quellenkonfiguration (3.).

Grenzen: 24 Stunden × 5 Rollen = 120 Sätze, 96 Punkte × 3 Rollen = 288 Sätze – weit unter 10 000. Erst Stufe 6 über viele Tage käme in die Nähe.

### 1.5 Neuberechnung und Cache

| Daten | Wann neu berechnen | Wie |
|---|---|---|
| Momentanwerte (`jetzt`) | bei `VM_UPDATE` der Quellvariablen, gesendet mit Drossel (2.3) | aus `GetValue`, kein Archiv |
| Tagessumme | alle 60 s und bei Wertänderung eines Zählers (höchstens alle 60 s) | Stufe 1, `Start` = 00:00, `Limit` 1 |
| Stunden (`balken`) | volle Neuberechnung zur vollen Stunde + 5 s und nach Mitternacht (leert Tag); laufende Stunde alle 60 s | Stufe 0 mit `Start` = Stundenbeginn: ein Satz, Rest aus Cache |
| Leistungslinie | abgeschlossene 15-min-Intervalle einmal berechnen und cachen; offenes Intervall alle 60 s | Stufe 8 nur ab letztem Cache-Ende |
| Alles | beim Hallo des Displays (`<topic>/hallo`) aus Cache senden, nicht neu rechnen | |

Cache: Modul-Attribut (`SetBuffer`, nicht persistent genügt; nach Neustart einmal komplett rechnen) mit Tagesdatum als Schlüssel; Tageswechsel (00:00:05) verwirft ihn. Alle Timer in **einem** Modul-Timer (`EnergieTick`, 1 s) bündeln, der intern Zähler führt, damit nicht je Kachel und Quelle ein Timer läuft. Bei mehreren Displays mit gleicher Zuordnung (bis ca. 50) sollte die Berechnung **einmal** je Quellensatz erfolgen: Cache-Schlüssel = Hash der `quellen`, oder ein eigenes Modul „Energiedaten“, das auf einem gemeinsamen Topic veröffentlicht (2.4). Entscheidung offen, siehe 6.

---

## 2. MQTT-Datenformat

### 2.1 Ausgangslage im Code

- Modul: `veroeffentlichen($unterthema, $payload)` sendet über `MQTT_TX` (PacketType 3) mit `Retain = true`, QoS 0, auf `<Topic>/<unterthema>`. Wertepakete sind heute `{"t":..,"v":..,"an":..}` je Kachel auf `<Topic>/wert/<id>`.
- Firmware `mqtt_anbindung.c`: abonniert `config`, `kopf`, `wert/#`. Gesamte Nachrichten werden in einen 96-KiB-Puffer im PSRAM (`MAX_NACHRICHT`) zusammengesetzt, Clientpuffer `buffer.size = 8192`, Task-Stack 8192. Gestückelte Nachrichten sind also kein Problem; jedes Paket der Energiekacheln bleibt aber ohnehin unter 8 KiB und passt in einem Stück.
- `nachricht()` parst mit cJSON außerhalb der Anzeigesperre und nimmt `anzeige_sperren(1000)` nur zum Setzen. Das beibehalten.

### 2.2 Topics und Pakete (je Display, Standardvariante)

Neues Unterthema `energie/<kachel-id>` (Kachel-ID = Index in der Kachelliste, wie bei `wert/<id>`). Abonnement in der Firmware: `<topic>/energie/#`, QoS 0. Der Inhalt hängt vom Kacheltyp ab; Kürzel kurz halten, alles Ganzzahlen.

Zahlenformat: **Ganzzahlen** – Leistung in W, Energie in Wh, Wasser/Gas-Volumen in Liter (dm³), SoC in %. Die Firmware wandelt für die Anzeige (`23400 Wh` → „23,4 kWh“, `1250 W` → „1,25 kW“, ab 10 000 W eine Nachkommastelle). Dadurch keine Gleitkommazahlen im JSON und keine Rundungsfehler in `cJSON`/`float`. Vorzeichen: Netz + = Bezug, − = Einspeisung; Akku + = Entladen, − = Laden (Umkehr schon im Modul).

**`energie`, Modus `leistung`** (≈ 120 Byte):

```json
{"v":1,"ts":1733500000,"pv":4210,"netz":-1520,"akku":-800,"soc":64,"haus":1890,
 "gas":0,"wasser":120,"co2":87}
```

`haus` kann das Modul ergänzen: Haus = Netz + PV + Akku (mit den obigen Vorzeichen), wenn keine Haus-Variable zugeordnet ist. `wasser` in l/h (oder l/min × 10; zu prüfen, je nach Zähler). `gas` in W thermisch (aus m³/h × Brennwert), nur wenn ein Momentanwert vorhanden ist, sonst Kreis ohne Wert/ausgeblendet. `co2` = Anteil CO₂-neutral in % (Definition siehe 2.5). Fehlende Rollen = Feld fehlt = Kreis nicht zeichnen.

Ring-Anteile für den Haus-Kreis rechnet das Modul mit, damit die Firmware nicht nachrechnen muss: `"r":[netzW,pvW,akkuW]` mit `pv_direkt = max(0, pv − einspeisung − akku_laden)`, `netz_bezug = max(0, netz)`, `akku_entl = max(0, akku)`.

**`energie`, Modus `tag`** (≈ 150 Byte):

```json
{"v":1,"ts":1733500000,"pv":23400,"bezug":8200,"einsp":15100,"laden":3100,"entl":2400,
 "haus":14800,"gas":12300,"wasser":412,"co2":71,"r":[8200,9100,2400]}
```

Gas in **Liter** (m³ × 1000; Anzeige „12,3 m³“; Alternative `gas_wh` mit Brennwertfaktor), Wasser in Liter.

**`summen`** (Zeilen in fester Reihenfolge laut Konfiguration; ≈ 100 Byte):

```json
{"v":1,"ts":1733500000,"z":[["pv",23400],["bezug",8200],["einsp",15100],["haus",14800],["gas",12300,"l"]]}
```

Farben und Beschriftungen stehen in der Konfiguration (`config`), nicht im Paket; das Paket enthält nur Rolle und Wert, dritte Stelle = Einheitenart (`l`, sonst Wh).

**`leistung`** (96 Punkte × 3 Reihen ≈ 1,6 KB):

```json
{"v":1,"t0":1733439600,"dt":900,"n":42,
 "pv":[0,0,12,85,240,610,1240,2100,3350, "…"],
 "akku":[-0,-0,0,-300,-1200, "…"],
 "haus":[430,410,390,"…"]}
```

`t0` = 00:00 des Tages (Unix), `dt` = Intervall in s, `n` = Anzahl gefüllter Punkte (Zukunft bleibt leer). Leistung in W (Mittelwert je Intervall). Punkt `n−1` ist das offene Intervall und wird alle 60 s neu gesendet; dafür genügt ein kurzes Teilpaket `{"v":1,"upd":41,"pv":2300,"akku":-120,"haus":510}`; die Firmware ersetzt den Wert im Array (Variante, spart Bandbreite; für den Anfang reicht das Vollpaket, es sind 1,6 KB je Minute).

**`balken`** (24 Stunden × bis zu 5 Reihen ≈ 600 Byte):

```json
{"v":1,"t0":1733439600,"n":15,
 "bezug":[300,280,260,"…"],"pv":[0,0,0,50,"…"],"entl":[0,0,120,"…"],
 "einsp":[0,0,0,"…"],"laden":[0,0,0,"…"],"sum":9820}
```

Einfach (Gas/Wasser): `{"v":1,"t0":…,"n":15,"w":[120,95,…],"sum":2410}` (Liter; Anzeige in m³). `sum` = Tagessumme in Wh bzw. Liter als Plakette. `n` = Stunden bis einschließlich der laufenden.

### 2.3 Drosselung

| Paket | Auslöser | Drossel |
|---|---|---|
| `jetzt` (Leistung) | `VM_UPDATE` einer Quelle merkt nur „geändert“ im Buffer; 1-s-Timer sendet | höchstens 1/s; nur wenn sich mindestens ein Wert um ≥ Schwelle geändert hat (Standard 10 W oder 2 % des Werts, größerer Wert gilt; einstellbar), spätestens alle 30 s als Lebenszeichen |
| `tag`, `summen`, `balken` | Timer | alle 60 s, nur bei geänderter Summe (Vergleich der Zahlen) |
| `leistung` | Timer | Vollpaket 5 min, Teilpaket 60 s |
| alles | Display offline (`<topic>/status` = offline) oder im Ruhemodus ohne Anwesenheit | gar nicht senden; beim `hallo` einmal komplett |

Zusätzlich: nur senden, wenn mindestens eine Kachel dieses Typs konfiguriert ist; nur Rollen senden, die der Kachel zugeordnet sind. Retain: Momentanwerte **nicht** retained (QoS 0, ändern sich pro Sekunde, würden den Broker mit Persistenz-Schreibvorgängen belasten; das Display bekommt beim `hallo` ohnehin alles); `tag`, `summen`, `leistung`, `balken` retained (ändern sich selten, überleben Display-Neustart). Dazu `veroeffentlichen()` um einen Parameter `$retain` erweitern.

### 2.4 Gemeinsames Topic für alle Displays (optional, ab ca. 5 Displays sinnvoll)

Statt je Display eigene Berechnung/Pakete: eigene Instanz „Energiedaten“ (oder ein Modul-Singleton) veröffentlicht auf `<energie-basis>/<profil>/jetzt|tag|stunden|verlauf` (z. B. `wanddisplay/energie/haus/jetzt`). Die Kachel trägt in der Konfiguration `"profil":"haus"`; die Firmware abonniert beim `config` zusätzlich `<energie-basis>/<profil>/#`. Vorteile: einmal rechnen, ein Paket für 50 Displays. Nachteil: Rollen-Zuordnung je Display entfällt, Firmware braucht zweite Topic-Basis (aus `config`, Feld `energie_basis`). Empfehlung: **zuerst je Display** (einfacher, passt zum bestehenden Modul), Paketformat so wählen, dass es 1:1 auf das gemeinsame Topic übertragbar ist; das gemeinsame Topic in Etappe 3 nachrüsten, wenn mehrere Displays dieselbe Zuordnung haben.

### 2.5 Längenbudget

| Paket | Größe | Pufferprüfung |
|---|---|---|
| `energie` | 120–200 B | weit unter 8192 B Clientpuffer |
| `summen` | ~150 B | dito |
| `balken` (gestapelt) | 0,6–0,8 KB | dito |
| `leistung` Vollpaket (96 × 3) | 1,5–2 KB | dito (96 × 4 Reihen ≈ 2,5 KB) |
| `config` mit 512 Kacheln | bis ≈ 96 KB | `MAX_NACHRICHT` 96 KiB; Zuordnungen `quellen` je Energiekachel ≈ 0,3–0,6 KB, ändert die Grenze nicht |

Für Pakete < 8 KB muss in `sdkconfig` nichts geändert werden. Das Modul sollte Pakete > 32 KB nie erzeugen; MQTT-Server von Symcon begrenzt laut Erfahrung nicht, **Obergrenze des Symcon-MQTT-Servers zu prüfen**.

CO₂-neutral (`co2`): Annahme = Anteil des Hausverbrauchs aus PV direkt und Akku (Akku-Entladung zählt als neutral, weil überwiegend PV geladen): `(pv_direkt + akku_entl) / haus × 100`. Tagesmodus analog mit Wh. Definition ist eine **Festlegung, keine Norm**; im Editor als Hinweistext anzeigen. Alternative: Netzstrom-Mix aus externer Variable (zu prüfen).

---

## 3. Konfiguration je Kachel

### 3.1 Zusätzliche Felder im Editor-Layout

Die Kachelfelder aus `editor-schnittstelle.md` bleiben; `typ` bekommt vier Werte, dazu kommen optionale Felder (unbekannte Felder werden von älteren Firmwares ignoriert, `v` bleibt 1):

```json
{
  "seite": 0, "x": 0, "y": 0, "b": 2, "h": 2,
  "typ": "energie", "text": "Energie", "variable": 0, "skript": 0,
  "symbol": "", "symbol_aktiv": "", "farbe": -1, "farbe_aktiv": -1, "min": 0, "max": 100,

  "energie": {
    "modus": "leistung",
    "schwelle_w": 10,
    "umschalten": true,
    "quellen": [
      {"rolle": "pv",         "variable": 41234, "art": "leistung", "einheit": "W",   "faktor": 1,    "umkehren": false, "farbe": 16105789, "name": "Solar"},
      {"rolle": "netz",       "variable": 41235, "art": "leistung", "einheit": "kW",  "faktor": 1000, "umkehren": true,  "farbe": 3439329,  "name": "Netz"},
      {"rolle": "netz_bezug", "variable": 41240, "art": "zaehler",  "einheit": "kWh", "faktor": 1000, "umkehren": false, "farbe": -1},
      {"rolle": "netz_einsp", "variable": 41241, "art": "zaehler",  "einheit": "kWh", "faktor": 1000, "umkehren": false, "farbe": -1},
      {"rolle": "akku",       "variable": 41250, "art": "leistung", "einheit": "W",   "faktor": 1,    "umkehren": true,  "farbe": -1},
      {"rolle": "akku_soc",   "variable": 41251, "art": "wert",     "einheit": "%",   "faktor": 1,    "umkehren": false},
      {"rolle": "haus",       "variable": 0},
      {"rolle": "gas",        "variable": 41260, "art": "zaehler",  "einheit": "m3",  "faktor": 1000, "kwh_je_m3": 10.3},
      {"rolle": "wasser",     "variable": 41270, "art": "zaehler",  "einheit": "m3",  "faktor": 1000}
    ]
  }
}
```

Felder der Quelle:

| Feld | Werte | Bedeutung |
|---|---|---|
| `rolle` | `pv`, `netz`, `netz_bezug`, `netz_einsp`, `akku`, `akku_laden`, `akku_entladen`, `akku_soc`, `haus`, `gas`, `wasser`, `quelle1`…`quelle4` (freie Zeilen für `summen`) | Rolle in der Kachel |
| `variable` | Variablen-ID, `0` = nicht belegt | |
| `art` | `leistung` (W/kW, Momentan), `zaehler` (kWh/m³, wächst), `wert` (Prozent o. ä.) | steuert Archivabfrage (1.2) |
| `einheit` | `W`, `kW`, `Wh`, `kWh`, `l`, `m3`, `%` | Vorbelegung aus Variablenprofil-Suffix |
| `faktor` | Zahl | Multiplikator auf Basiseinheit Wh/W/Liter; aus `einheit` abgeleitet, überschreibbar |
| `umkehren` | bool | Vorzeichen drehen (Netz: viele Zähler liefern − für Bezug) |
| `farbe` | Ganzzahl `0xRRGGBB`, `-1` = Standard der Rolle | Standardfarben: PV `#f2b33d`, Netz `#3b82f6`, Akku `#2dd4bf`, Einspeisung `#a855f7`, Akku laden `#f472b6`, Gas `#7f1d3a`, Wasser `#7dd3fc` |
| `name` | Text | optionale Beschriftung, sonst Standard der Rolle |
| `kwh_je_m3` | Zahl | Brennwert × Zustandszahl für Gas (≈ 10,3; zu prüfen mit Abrechnung) |

Kachelabhängige Felder:

| Typ | Felder |
|---|---|
| `energie` | `modus` (`leistung`/`tag`), `umschalten` (Antippen wechselt Modus), `schwelle_w`, Quellen für alle gewünschten Kreise; nicht belegte Kreise entfallen |
| `summen` | `zeilen`: Liste von Rollen/Quellen in Anzeigereihenfolge (Farbfeld aus `farbe`), Spalte „Energie heute“ |
| `leistung` | `reihen`: `pv`, `akku`, `haus` (je mit Quelle, `umkehren`), `skala_kw` (`0` = automatisch), `intervall_min` (5/15) |
| `balken` | `ansicht`: `strom` (gestapelt) oder `einfach`; bei `einfach` genau eine Quelle (`gas` oder `wasser`) und `farbe`; Strom: Rollen `netz_bezug`, `pv`, `akku_entladen`, `netz_einsp`, `akku_laden` |

Im **Symcon-Modul** (Listeneigenschaft `Kacheln`) kommt eine **zusätzliche Spalte `Optionen`** (String, JSON mit dem Block `energie` bzw. künftig allgemein „Zusatzoptionen“) hinzu. Sie wird in der Konsolen-Tabelle ausgeblendet/als „Bearbeiten im Editor“ markiert; das Backend schreibt sie in `config` als `"energie":{…}` je Kachel. Das passt zu den bestehenden Spalten (`Seite, Spalte, Zeile, Breite, Hoehe, Typ, Text, Variable, Skript, …`), ohne bestehende Konfigurationen zu verändern (fehlende Spalte = leer).

Im `config` für das Display reduziert das Modul `quellen` auf das, was die Firmware braucht (Rolle, Farbe, Name, Einheitenart); **Variablen-IDs, Faktoren und Archivdaten bleiben in Symcon**:

```json
{"typ":"energie","energie":{"modus":"leistung","umschalten":true,
  "rollen":[{"r":"pv","f":16105789,"n":"Solar"},{"r":"netz","f":3439329},{"r":"akku","f":-1},{"r":"gas","f":8334906},{"r":"wasser","f":-1}]}}
```

### 3.2 Bedienung im Editor

1. Kachel wird aus der Palette („Energie“, „Summen“, „Leistung“, „Balken“) auf die Seite gezogen; Mindestgröße wird beim Ziehen und Skalieren erzwungen (5.).
2. Eigenschaftenfeld rechts zeigt je Kachel die **Rollenliste** (Zeilen siehe Tabelle oben). Jede Zeile: Rollenname mit Farbfeld, **Variablenauswahl**, Einheit, Umkehren-Haken. Die Variablenauswahl ist dieselbe wie für andere Kacheln: Feld akzeptiert **Ziehen aus der Bibliothek** (rechte Seite) auf die Zeile oder öffnet eine Auswahl mit Suche, gefiltert auf Variablen mit `vtyp` Integer/Float.
3. **Vorbelegung:** Beim Ablegen einer Variable bestimmt der Editor `einheit` und `faktor` aus dem Profil-Suffix (`~Watt`, `~Electricity`, `~Gas`, eigene Profile mit „W“, „kW“, „kWh“, „m³“) und rät `art` (`zaehler`, wenn Profil auf „kWh“/„m³“ endet). Vorschlagsliste: „Rolle `pv`“ zeigt zuerst Variablen, deren Name oder Pfad „PV“, „Solar“, „Photovoltaik“ enthält (reine Heuristik, zu prüfen).
4. **Prüfhinweise** im Feld: „nicht archiviert“, „nicht als Zähler archiviert“ (Schaltfläche *Korrigieren*), „Einheit unbekannt“, „Rolle doppelt“. Dafür neue API-Funktion `GET <hook>?api=energiepruefung&ids=…` → `{"ids":{"41234":{"archiv":true,"zaehler":false}}}` (Ergänzung zu `editor-schnittstelle.md`, bisher nicht vorhanden).
5. **Vorschau** im Editor zeichnet die Kachel mit Beispielwerten (feste Zahlenreihen) displaygetreu in Canvas/SVG; Echtwerte optional per vorhandener `?api=werte`.
6. Farbe je Rolle: Farbwähler wie bei Kacheln, `-1` = Standard der Rolle.

---

## 4. LVGL 9.5 auf dem ESP32-P4

### 4.1 Befund zu den LVGL-Mitteln

| Anforderung | LVGL 9 | Entscheidung |
|---|---|---|
| Linie | `lv_chart` Typ `LINE`/`CURVE` (`CURVE` braucht `LV_USE_VECTOR_GRAPHICS`) | – |
| Fläche unter Linie | nicht eingebaut; Beispiel in der Doku füllt per Draw-Task (Dreiecke + Rechtecke, `LV_EVENT_DRAW_TASK_ADDED`) | eigene Zeichnung |
| Gestapelte Balken | In der aktuellen Doku gibt es `LV_CHART_TYPE_STACKED`, **aber nur für positive Werte**; Verfügbarkeit in genau 9.5 und Layout zu prüfen | wegen negativer Anteile (Einspeisung, Laden unter der Nulllinie) **eigene Zeichnung** |
| Gestrichelte Linie | `lv_draw_line_dsc_t.dash_width/dash_gap` | wird genutzt |
| Bögen | `lv_arc` oder `lv_draw_arc` | Ring per `lv_draw_arc` im Zeichen-Event |
| Laufende Punkte | `lv_anim` je Punkt oder ein Timer | **ein Timer**, Punkte im Zeichen-Event |
| Leinwand | `lv_canvas` (Puffer RGB565/ARGB8888, `lv_canvas_init_layer`, `lv_draw_*`) | nur falls Zwischenbild nötig, sonst nicht |

Empfehlung: **ein eigenes Objekt je Kachel** (`lv_obj`, transparent, Größe = Kachelfläche) mit Event `LV_EVENT_DRAW_MAIN`/`DRAW_POST` und Zeichnung per `lv_draw_rect`, `lv_draw_line`, `lv_draw_arc`, `lv_draw_triangle` auf `lv_event_get_layer(e)`. Daten liegen in einer kleinen Struktur am Objekt (`user_data`), das MQTT-Paket schreibt hinein und ruft `lv_obj_invalidate`. Beschriftungen (Zahlen, Namen, Achsen) sind normale `lv_label`-Kinder (bestehende Schriften aus `schrift.c`, Symbole aus `fa_symbole.h`), damit Schriftwahl nach `n = max(spalten, zeilen)` (wie in `ui.c`) wiederverwendet wird. Kein `lv_canvas`: ein Canvas in 720 × 720 ARGB8888 wären 2 MB je Kachel.

### 4.2 Umsetzung je Kachel

**`energie`** (Objekt `energie_t`):

- Kreise: `lv_obj` mit Radius = halbe Breite, Rahmen in Rollenfarbe, Symbol (FA: `sun`, `bolt`, `fire`, `house`, `battery-half`, `droplet`, `leaf`) und Wert als Labels. Haus-Kreis (Mitte) größer; Ring mit drei `lv_draw_arc`-Segmenten (Netz blau, PV gelb, Akku türkis) – Winkel = Anteil × 360°, Hintergrundring dunkel. Bei Summe 0 nur Hintergrundring.
- Linien: gerade `lv_draw_line` (Breite 3, 40 % Deckkraft) von Kreisrand zu Kreisrand; Richtung nach Vorzeichen (PV→Haus, Netz↔Haus, Haus↔Akku, Gas→Haus, Wasser→Haus).
- Punkte: Phase `ph` (px) je Linie; ein `lv_timer` mit 50 ms (20 fps) erhöht `ph += v * dt`, wobei Geschwindigkeit `v = 18 + 90·(log10(P)−1)/3` px/s (begrenzt 18…120; P in W; logarithmisch, damit 50 W und 5 kW unterscheidbar bleiben); Punktabstand 28 px; Radius 4 px; unter 20 W keine Punkte. Gezeichnet als `lv_draw_rect` mit Radius `LV_RADIUS_CIRCLE`. Nur Linien-Bereiche invalidieren (`lv_obj_invalidate_area`), nicht die ganze Kachel.
- Modus `tag`: keine Punkte, Linien statisch, Werte in kWh/m³; der Timer wird angehalten.
- Antippen: wechselt Modus (wenn `umschalten`); Kreis antippen = Verlauf (optional, Detailkarte aus Konzept 6.2, später).

**`summen`:** reine Labels in einem Grid (`lv_obj` mit Flex/Grid): je Zeile Farbfeld (`lv_obj` 14 × 14, Radius 4), Name, rechtsbündig Wert; Kopfzeile „Quelle“ / „Energie heute“. Keine Eigenzeichnung nötig.

**`leistung`:** Eigenzeichnung: Achsenraster (3–4 waagerechte Linien, Beschriftung kW, Zeitachse 0/6/12/18/24 h), Nulllinie mittig, wenn Batterie vorhanden (sonst unten). PV-Fläche: je Segment (zwei benachbarte Punkte) ein Trapez = 2 `lv_draw_triangle` (Rolle Gelb, Deckkraft 50 %) plus Linie in voller Farbe; Batterie ebenso türkis um die Nulllinie (positiv = Entladen oberhalb, negativ = Laden unterhalb); Haus als gestrichelte Linie (`dash_width` 6, `dash_gap` 4, Breite 2). 96 Segmente × (2 Dreiecke + 2 Linien) ≈ 400 Zeichenaufträge: unkritisch, weil nur beim neuen Paket (alle 60 s) gezeichnet wird.

**`balken`:** Eigenzeichnung: 24 Slots, Balkenbreite = (Innenbreite − 23·Lücke)/24 (≥ 6 px bei 332 px Kachelbreite: 10,2 px Slot, Lücke 2 px, Balken 8 px). Gestapelt: von der Nulllinie nach oben Bezug (blau), PV (gelb), Entladung (türkis); nach unten Einspeisung (lila), Laden (rosa); Skalierung auf Maximum der positiven bzw. negativen Stapel (symmetrisch, wenn beide Seiten vorkommen). Laufende Stunde optional heller. Achse 0/6/12/18; Plakette (`lv_obj` Radius, Textfarbe nach Helligkeit wie `text_farbe_fuer`) oben rechts mit Tagessumme („9,8 kWh“, „2,4 m³“). Einfach: ein Balken je Stunde in Rollenfarbe. Maximal 24 × 5 = 120 `lv_draw_rect`.

### 4.3 Speicher und CPU (Abschätzung, **zu messen**)

| Posten | Größe |
|---|---|
| Zeichenstrukturen je Kachel (Arrays `int32 pv[96]`, `akku[96]`, `haus[96]`; `balken` 5 × 24) | `leistung` ≈ 1,2 KB, `balken` ≈ 0,5 KB, `energie` < 0,3 KB |
| LVGL-Objekte (Kreise, Labels, Linien-Objekt) je `energie`-Kachel | ca. 30 Objekte × 150–250 B ≈ 6 KB (zzgl. Style-Daten) |
| Framebuffer 720 × 1280 RGB565 | 1,8 MB im PSRAM (bereits vorhanden), teilweise Neuzeichnung |
| Draw-Buffer / Canvas | **nicht** erforderlich |
| 512 Kacheln ausschließlich Energie | unrealistisch; pro Seite sind es höchstens wenige |

PSRAM-Bedarf der Energiekacheln insgesamt unter 100 KB bei 10 Kacheln, interner RAM nicht belastet, solange Arrays per `lv_malloc`/`heap_caps_malloc(MALLOC_CAP_SPIRAM)` angelegt werden (`CONFIG_LV_USE_CLIB_MALLOC=y` und `CONFIG_SPIRAM=y` sind gesetzt; ob LVGL-Objekte intern oder im PSRAM landen, steuert `CONFIG_SPIRAM_USE_MALLOC`, **zu prüfen** in der sdkconfig).

CPU: Die Punktanimation invalidiert pro Tick die Linienbereiche einer Kachel (z. B. 340 × 340 px ≈ 116 kpx). Bei 20 fps ≈ 2,3 Mpx/s Neuzeichnung in RGB565; mit Software-Rendering des P4 (400 MHz, kein Shader) liegt das im Bereich einiger Prozent bis 15 % einer Kern-Auslastung (**zu messen**); PPA-Beschleunigung des P4 hilft nur beim Blit/Füllen, ob sie von LVGL 9.5 hier genutzt wird, ist **zu prüfen**. Gegenmaßnahmen:

- Timer **nur laufen lassen**, wenn die Kachel sichtbar ist (Seite aktiv, nicht in `HIDDEN`) und Display nicht im Ruhemodus/gedimmt.
- Bei mehr als 2 sichtbaren `energie`-Kacheln auf 10 fps drosseln; bei Gesamtleistung 0 gar keine Animation.
- Statische Teile (Kreise, Labels) nicht neu zeichnen: Punkte in einem eigenen transparenten Kind-Objekt `fluss` ohne Hintergrund über den Linien; nur dieses wird invalidiert.
- Zählerwert-Labels nur bei Änderung `lv_label_set_text` (kein Neuzeichnen bei gleichem Text).

---

## 5. Mindestgrößen und Layout

### 5.1 Zellgrößen der Displays (aus den Regeln in `editor-schnittstelle.md`)

Annahmen: Innenabstand 20 px, Kopfzeile ≈ 54 px + 12 px Abstand, Lücke 16 px (8 px bei > 5 Spalten oder > 5 Zeilen), Radius 28 px, Innenabstand der Kachel 8 px. 4"-Display 720 × 720 ist in der aktuellen Firmware (`ui.c`) **nicht** abgebildet (fest 720 × 1280); die Rasterlogik muss aus der echten Auflösung rechnen (**zu prüfen**).

| Display | Raster | Zelle (B × H px) | 2 × 2 Zellen |
|---|---|---|---|
| 5" 720 × 1280 | 2 × 3 | 332 × 380 | 680 × 776 |
| 5" | 4 × 6 (Lücke 8) | 164 × 189 | 336 × 386 |
| 5" | 4 × 4 | 158 × 281 | 332 × 578 |
| 4" 720 × 720 | 2 × 2 | 332 × 299 | 680 × 614 |
| 4" | 3 × 3 | 216 × 194 | 448 × 404 |
| 4" | 4 × 4 | 158 × 141 | 332 × 298 |

### 5.2 Mindestgrößen

| Typ | Mindestgröße in px (Innenfläche) | Entspricht (Beispiele) | Verhalten darunter |
|---|---|---|---|
| `energie` | 300 × 280 (volle Darstellung mit 5–7 Kreisen) | 5": 2 × 2 im 4 × 6; 4": 2 × 2 im 4 × 4 (332 × 298, knapp) | der Editor lässt kleiner nicht zu |
| `energie` kompakt | 200 × 150 | 4": 3 × 3 je 1 × 1 knapp zu klein (216 × 194 ok) | nur Haus-Kreis (Ring) + Netz + PV als drei Kreise ohne Gas/Wasser/CO₂, ohne Punkte (nur Pfeile) |
| `summen` | 220 × 150 für 4 Zeilen (je 28 px) | 2 × 1 im 4 × 4 / 1 × 1 im 2 × 3 | Zeilen > Platz werden abgeschnitten, Editor warnt |
| `leistung` | 300 × 180 | 2 × 1 im 4 × 4 (5") ok | ab 180 px Höhe nur Kurve, keine Achsenbeschriftung |
| `balken` | 300 × 160 | 2 × 1 im 4 × 4 (5") | ab 200 px Breite 12-Stunden-Ansicht (jede 2. Stunde zusammengefasst) |

### 5.3 Layouts (ASCII)

`energie`, Modus `leistung`, volle Größe (≈ 340 × 380):

```
┌──────────────────────────────┐
│  Energie             [W | kWh]│
│                              │
│  (CO₂-neutral)    (Solar)    │
│     87 %         4,21 kW     │
│        \          /          │
│         \  ●  ●  /           │
│       ╭──────────╮           │
│  (Gas)│   Haus   │(Netz)     │
│   ──● │ 1,89 kW  │ ●──  ←Einsp│
│       │ [Ring]   │           │
│       ╰──────────╯           │
│         /  ●  ●  \           │
│  (Wasser)         (Akku)     │
│  120 l/h     −0,80 kW · 64 % │
└──────────────────────────────┘
```

Reihenfolge der Kreise im Raster 3 × 3: oben links CO₂, oben rechts PV; Mitte links Gas, Mitte Haus, Mitte rechts Netz; unten links Wasser, unten rechts Batterie. Fehlende Kreise entfallen, der Platz wird nicht verschoben (stabiles Layout).

`energie` kompakt (Raute):

```
        (PV)
          |  ●
 (Netz)──(Haus)
          |  ●
       (Akku)
```

`summen` (3 Zeilen, ≈ 330 × 200):

```
┌──────────────────────────────┐
│ Quelle              Energie heute │
│ ▇ Solar               23,4 kWh│
│ ▇ Netzbezug            8,2 kWh│
│ ▇ Einspeisung         15,1 kWh│
│ ▇ Gas                 12,3 m³ │
└──────────────────────────────┘
```

`leistung` (≈ 330 × 200):

```
┌──────────────────────────────┐
│ kW                    Leistung│
│  4 ┤        ▄▄▇▇▇▄▄          │
│  2 ┤    ▄▇▇▇▇▇▇▇▇▇▇▇▄   (gelb)│
│  0 ┼━━━━━━━┯━━━━━━━━━━━━━━━━━│
│ -2 ┤  ░░░░░░░ ... (Batterie türkis)│
│    0    6    12    18    24  │
│  - - - Haus (gestrichelt)    │
└──────────────────────────────┘
```

`balken` gestapelt (≈ 330 × 200, Plakette oben rechts):

```
┌──────────────────────────────┐
│ Strom heute         [ 9,8 kWh]│
│       ▇▇                      │
│    ▃▃▇▇▇▇▃    ▇  (Bezug blau, PV gelb,│
│ ▃▃▇▇▇▇▇▇▇▇▇▃▃▃▇▇  Entladung türkis oben)│
│ ───────────────────────────  │
│      ▒▒▒▒▒                    │
│      ▒▒▒▒   (Einspeisung lila, Laden rosa unten)│
│ 0     6     12     18       │
└──────────────────────────────┘
```

---

## 6. Umsetzung: Reihenfolge und Aufwand

Aufwand in Personentagen inkl. Test am echten Display; deckt sich im Rahmen mit „Energiefluss 4–6“ und „Verlaufsgrafik 3–5“ aus dem Konzept, ist hier aber für vier Kacheltypen ausgearbeitet.

| Schritt | Inhalt | Modul | Editor | Firmware |
|---|---|---|---|---|
| 1 | Datenmodell: Spalte `Optionen`, `quellen`/`rollen`, Umrechnung `faktor`/`umkehren`, Rollen-Logik (Haus-Berechnung, Ring-Anteile, CO₂), `veroeffentlichen(..., $retain)`, Topic `energie/<id>` | 1,5 | – | – |
| 2 | Firmware-Grundlage: Subscribe `energie/#`, `ui_energie_setzen(id, json)`, Typ-Erkennung, Fallback `anzeige` für unbekannte Typen, Kachel-Gerüst, Skalierung nach Auflösung (4"/5") | – | – | 1,5 |
| 3 | `summen` (einfachste Kachel, Archivabfrage Tagessumme, Zählerprüfung) | 1 | 1,5 | 0,5 |
| 4 | `energie` Modus `tag` und `leistung`: Kreise, Ring, Linien, Punkte-Timer, Drosselung, `VM_UPDATE`-Sammler | 1,5 | 2 | 3,5 |
| 5 | `balken` (gestapelt/einfach, Stundenabfrage, Cache, Plakette) | 1,5 | 1,5 | 2 |
| 6 | `leistung` (15-min-Aggregation, Fläche, gestrichelte Linie, Teilpakete) | 1,5 | 1 | 2 |
| 7 | Editor: Rollenliste mit Variablenauswahl/Drag aus Bibliothek, Vorbelegung Einheit/Art, Prüfhinweise (`api=energiepruefung`), Vorschau mit Beispielwerten für alle vier Typen | – | 4 (zusätzlich zu 3–6, enthält gemeinsame Teile) | – |
| 8 | Test, Feinschliff, Zeitumstellung (23/25 Stunden), Mitternacht, Zählerreset, Display offline, Lastmessung (CPU/fps) | 1 | 0,5 | 1,5 |
| 9 | Optional: gemeinsames Topic/„Energiedaten“-Instanz für viele Displays (2.4), Verlauf per Antippen | 2 | 0,5 | 1 |
| **Summe** | ohne Schritt 9 | **≈ 8** | **≈ 11** | **≈ 11** | 
| Gesamt | | **≈ 30 Tage** (mit Schritt 9 ≈ 33,5) | | |

Hinweise zur Reihenfolge: Schritt 1–3 liefern früh etwas Sichtbares und prüfen die Archivlogik (häufigster Fehlerort); Schritt 4 ist der teuerste und riskanteste Teil (Zeichnung + Performance), deshalb vor `balken`/`leistung`, deren Zeichenroutinen ähnlich sind und viel wiederverwenden (Achsen, Farben, Skalierung). Die Editor-Aufwände überschneiden sich mit der allgemeinen Editor-Etappe 2 aus dem Konzept (Eigenschaftenfeld, Bibliothek); die genannten Tage sind der Mehraufwand für die Energiekacheln.

### Offene Punkte / zu prüfen

1. Gemeinsames Topic („Energiedaten“-Instanz) von Anfang an oder später (2.4)?
2. `LV_CHART_TYPE_STACKED` in genau 9.5 vorhanden und für uns brauchbar? Wegen negativer Anteile aber ohnehin eigene Zeichnung vorgesehen.
3. `AC_GetAggregationType`/`AC_SetAggregationType`-Rückgabewerte (0 Standard, 1 Zähler) in der Symcon-Doku gegenprüfen; Seite ließ sich beim Abruf nicht öffnen.
4. Stufe 8 (15 min) nur ab Symcon 8.1; Projekt nutzt Symcon 8, Version prüfen, sonst Stufe 5.
5. Gas-/Wasser-Momentanwerte (m³/h, l/min) sind selten vorhanden; Modus `leistung` blendet Kreise ohne Momentanwert aus oder zeigt „–“.
6. Auflösung des 4"-Displays (720 × 720) in Firmware und Editor-Vorschau; `DISPLAY_BREITE/HOEHE` in `module.php` sind heute fest.
7. CPU-Last der Punktanimation und PPA-Nutzung am echten P4 messen.
8. Obergrenze der Nachrichtengröße im Symcon-MQTT-Server.
9. Definition „CO₂-neutral“ (Annahme in 2.5) mit dem Auftraggeber abstimmen.

---

## Quellen

- Symcon, AC_GetAggregatedValues: https://www.symcon.de/en/service/documentation/module-reference/core-instances/archive-control/ac-getaggregatedvalues/
- Symcon, AC_GetLoggedValues: https://www.symcon.de/en/service/documentation/module-reference/core-instances/archive-control/ac-getloggedvalues/
- Symcon, Archive Control (Aggregationstypen Standard/Zähler, Archiv-Handler): https://www.symcon.de/en/service/documentation/module-reference/archive-control/
- Symcon, AC_GetAggregationType (nicht geöffnet, zu prüfen): https://www.symcon.de/en/service/documentation/module-reference/archive-control/ac-getaggregationtype
- Symcon-Forum, Energieberichte (Beispiel Stufen 1–4 mit Stromzähler): https://community.symcon.de/t/energieberichte/46164
- LVGL, Chart (Typen LINE/CURVE/BAR/STACKED/SCATTER, Draw-Task-Events): https://lvgl.io/docs/open/widgets/chart
- LVGL, Canvas (Puffer, Layer-Zeichnen): https://lvgl.io/docs/open/widgets/canvas
- Projekt: `docs/konzept-editor.md`, `docs/editor-schnittstelle.md`, `ESP32P4Display/module.php`, `firmware/main/mqtt_anbindung.c`, `firmware/main/ui.c`, `firmware/sdkconfig.defaults`
