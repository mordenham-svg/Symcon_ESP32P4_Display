# Steuer-Kacheln nach dem Vorbild von Tessera

Recherche zu den Kacheltypen Licht/Schalter/Lüfter, Heizung/Klima/Wasser, Rollläden/Tore, Schlösser/Alarm, Staubsauger und Fernbedienung. Ziel: Was Tessera zeigt und wie es bedient wird, wie sich das auf Symcon 8 übertragen lässt und was die Umsetzung in LVGL kostet. Einordnung in das Gesamtkonzept: [konzept-editor.md](../konzept-editor.md), Abschnitt 6.

Stand der Quellen: Dokumentationsseiten von Tessera, abgerufen am 07.12.2026. Alle sechs Seiten waren ladbar. Die Seite „Lights, switches and fans“ nennt keine festen Größen 1×1/2×1/2×2; Tessera unterscheidet nach Zellen in Breite und Höhe (eine Zelle, breiter als eine Zelle, eine Reihe hoch, zwei Reihen hoch). Die Größenangaben unten sind daher eine Übertragung auf unser Raster, keine Tessera-Angaben. Aufwandsschätzungen sind eigene Annahmen und bei Symcon-Namen (Profile, Darstellungen) vor der Umsetzung gegen die Symcon-8-Dokumentation zu prüfen.

## Übersicht

| Typ | Größen | Tippen | Halten | Symcon-Daten | Priorität | Aufwand (Tage) |
|---|---|---|---|---|---|---|
| Licht (inkl. Gruppe) | 1×1 Name + Symbol, Voreinstellungen unter dem Namen; 2×1 Schalter oder Regler oder Presets; 2×2 Regler + Presets | schaltet | Karte: Helligkeit, Farbe, Weißton, Presets | Bool-Schaltvariable, Integer/Float-Helligkeit (`~Intensity.100`), optional Farbe (`~HexColor`), Weißton | hoch | 5 |
| Schalter / Steckdose | 1×1, 2×1 | schaltet | Verlauf (1 h / 1 Tag / 1 Woche), sonst keine Karte | Bool mit `~Switch` bzw. Darstellung „Schalter“ | hoch | 1 (schon vorhanden, nur Kleinigkeiten) |
| Lüfter | 1×1, 2×1 mit Stufenregler | schaltet | Karte mit Stufenregler | Bool + Integer-Stufe/Prozent | niedrig | 1,5 |
| Heizung / Klima | 1×1 Ist/Soll; 2×1 −/+ oder Modustasten; 2×2 −/+ und Modi | öffnet Karte (oder Ein/Aus) | öffnet Karte | Soll (Float, Schrittweite), Ist (Float), Modus (Integer mit Assoziationen), ggf. Ventilstellung | hoch | 5 |
| Warmwasser | 1×1, 2×1 | öffnet Karte | öffnet Karte | Soll, Ist, Modus (wie Heizung) | mittel | 1 (auf Heizung aufgesetzt) |
| Luftbefeuchter | 1×1, 2×1 | öffnet Karte | öffnet Karte | Soll-/Ist-Feuchte, Ein/Aus, Modus | niedrig | 1 (auf Heizung aufgesetzt) |
| Rollladen / Jalousie / Vorhang | 1×1 Position; 2×1 Tasten auf/stopp/ab oder Regler; 1 Reihe mit schmalem Regler | öffnet Karte (oder Auf/Zu umschalten) | öffnet Karte | Float/Integer 0–100 mit Rollladen-Profil/-Darstellung, ggf. Stopp-Variable, Lamellenwinkel | hoch | 4 |
| Tor / Garagentor | 1×1, 2×1 | Karte oder Auf/Zu | Karte | Bool/Integer-Zustand, Tasten-Aktion | mittel | 1 (auf Rollladen aufgesetzt) |
| Schloss | 1×1, 2×1 | zu → sofort sperren; auf → zweites Tippen zum Entsperren | Karte | Bool oder Zustandsvariable (`~Lock`), Öffner-Aktion | mittel | 2 |
| Alarmanlage | 1×1, 2×1 | öffnet Karte | öffnet Karte | Zustandsvariable mit Assoziationen, Modus-Aktionen, Code | niedrig bis mittel | 3 |
| Staubsauger | 1×1 Status + Akku; 2×2 Räume/Routinen; 3×3 Karte | öffnet Karte | öffnet Karte | Zustand, Akku, Befehle, Saugstufe, Räume (modulabhängig) | niedrig | 4 (ohne Karte 2) |
| Fernbedienung | 1×1, 2×1 mit Ein/Aus | öffnet Karte | öffnet Karte | Tasten als Aktionen/Skripte, Ein/Aus | niedrig | 3 |

Die Aufwände enthalten Zeichnen und Bedienen in LVGL, Konfigurationsfelder und Datenformat sowie die Zuordnung im Editor, aber nicht die Gesamtkosten für Test und Dokumentation. Wiederverwendbare Bausteine (Kartenrahmen, Regler, Tastenreihe, Ziffernblock) stehen unter „Gemeinsame Bausteine“ und senken die Einzelaufwände, sobald sie einmal gebaut sind.

---

## 1. Licht, Schalter, Lüfter

### Was Tessera zeigt

- Lichter (auch Gruppen), Schalter/Steckdosen/Hilfsschalter und Lüfter teilen sich eine Kachelfamilie. Gemeinsam sind Namenszeile, zweite Zeile, optional scrollender langer Name, Symbol, Farbe und ein pastellfarbener Hintergrund.
- Eine brennende Lampe nimmt ihre eigene Farbe auf der Kachel an.

### Größenvarianten

| Größe | Inhalt |
|---|---|
| 1×1 | Symbol und Name; Direktbedienung nur Voreinstellungen (unter dem Namen) oder nichts |
| 2×1 (eine Reihe hoch, doppelt breit) | rechts Voreinstellungstasten, oder Schalter, oder Regler; es erscheinen nur so viele Tasten, wie hineinpassen (Mindestbreite etwa 5 mm je Taste) |
| eine Reihe hoch, beliebig breit | optional dünner Helligkeitsregler (bei Lüftern Geschwindigkeit) auf der Kachel |
| 2×2 und höher | „Helligkeitsregler plus Voreinstellungen“: Regler oben, Tasten darunter |

### Bedienung

- **Tippen:** schaltet. **Halten:** Licht öffnet die Karte (Helligkeit, Farbe, Weißton, soweit die Lampe es kann); Schalter öffnen den Verlauf für 1 Stunde, 1 Tag oder 1 Woche; Lüfter öffnen die Karte, wenn sie Stufen haben. Hilfsautomatisierungen: Tippen schaltet, Halten führt aus.
- **Regler:** Helligkeit in Prozent, beim Lüfter Geschwindigkeit. Auf E-Paper-Displays wird daraus eine Stufenleiste mit −/+.
- **Voreinstellungen (Presets):** runde Tasten, bis zu vier je Kachel. Arten: Weiß (Kelvin plus Helligkeit), Farbe (Farbton, Sättigung, Helligkeit), nur Helligkeit (Farbe bleibt) und Effekt/Lampen-Preset (grau mit den ersten zwei Buchstaben des Namens). Bei einer Gruppe stellt ein Tippen alle Lampen ein. Ein neues Preset startet mit dem aktuellen Zustand der Lampe; Reihenfolge per Ziehen, Entfernen möglich. Die aktive Voreinstellung trägt einen Ring, ein wartender Tipp einen Drehkreis; optional steht die Helligkeit im Kreis.
- **Farben:** Farbton in Grad, Farbtemperatur in Kelvin, Helligkeit in Prozent. Auf E-Paper gibt es benannte Tasten (Rot bis Pink; Warm, Neutral, Kalt).

### Detailkarte

- Farblampe/Weißtonlampe: je eine Zeile Farbe, Farbtemperatur, Helligkeit mit Regler.
- Nur dimmbar: ein stehender Regler mit Prozentzahl, Ein/Aus-Taste in der Kopfzeile.
- Nur schaltbar: Symbol auf rundem Feld und Ein/Aus-Taste in der Kopfzeile.
- Voreinstellungen: Spalte rechts bei breiten Karten (mindestens 1,5-mal so breit wie hoch), sonst Zeile unter den Reglern.
- Kopfzeilentasten: Funken (Lampen mit Effekten: Palette, Preset, Geschwindigkeit, Intensität) und Lampen (Gruppen: je Lampe eine Karte mit Regler).
- Lüfterkarte: stehender Geschwindigkeitsregler, Prozentzahl, Ein/Aus. Schwenken, Richtung und Modi kann Tessera nicht.

### Übertragung auf Symcon

- **Art ableiten:** Bool-Variable mit Schaltaktion = `schalter`. Gibt es zusätzlich eine Integer/Float-Variable mit Profil `~Intensity.100` (oder Darstellung „Schieberegler“ 0–100) desselben Geräts, ist es ein `licht` mit Regler. Eine Variable mit `~HexColor` (oder Farbdarstellung) macht daraus ein Farblicht. Im Editor bleibt die Art überschreibbar, weil Symcon keine feste Geräteklasse kennt; die Zuordnung der Variablen erfolgt dort ohnehin ausdrücklich je Kachel (Schalt-, Helligkeits-, Farb-, Weißton-Variable).
- **Schalten:** `RequestAction(<Schaltvariable>, true/false)`; dasselbe für Helligkeit (Prozentwert) und Farbe (Integer `0xRRGGBB`). Das Display sendet nur den Befehl an Symcon (MQTT), Symcon ruft `RequestAction` auf; die Variablen und ihre Aktionen übernehmen Instanz bzw. Gerätemodul (HomeMatic, Hue, Zigbee, KNX usw.).
- **Presets:** Tessera speichert sie im Gerät/Panel. Bei uns gehören sie in die Kachelkonfiguration des Editors: Liste aus bis zu vier Einträgen mit Name, Helligkeit und Farbe oder Kelvin. Beim Antippen führt das Modul mehrere `RequestAction`-Aufrufe aus (Farbe, Weißton, Helligkeit; Reihenfolge ist wichtig, besonders bei Hue/Zigbee, die bei Helligkeit 0 aus bleiben). Alternative für fertige Szenen: Preset = Skript oder Szenenvariable.
- **Gruppen:** In Symcon als Variable einer Gruppeninstanz oder als Liste mehrerer Variablen in der Kachel; das Modul schaltet alle.
- **Rückmeldung:** Zustand kommt per Variablenänderung. Wie bei Tessera sollte die Kachel nach dem Tippen kurz den „wartet“-Zustand zeigen und nach etwa zehn Sekunden ohne Rückmeldung auf den echten Wert zurückfallen.

### Firmware-Aufwand und Priorität

- Schalter und Schaltkachel sind vorhanden. Neu: Regler auf der Kachel (`lv_slider`, Ziehen mit Entprellung, Senden erst beim Loslassen, dazwischen Rückmeldung unterdrücken), Preset-Tasten, Karte mit Reglern und Farbwähler.
- Farbwähler (Farbrad bzw. Farbton-Leiste plus Kelvin-Leiste) ist der größte Einzelposten, besser als zwei Leisten (Farbton, Sättigung) umsetzen statt als echtes Rad: 1 bis 1,5 Tage.
- **Priorität hoch** (Licht und Schalter), Lüfter niedrig.
- Aufwand: Licht 5 Tage (Regler 1, Presets 1, Karte 1,5, Farbe 1,5), Schalter 1, Lüfter 1,5.

---

## 2. Heizung, Klima, Warmwasser

### Was Tessera zeigt

- Thermostate, Klimageräte, Wärmepumpen: Symbol, Name, Statuszeile wie „Kühlen · Jetzt 23°“. Die Zeile kann Modus, Soll, Ist oder die aktuelle Aktion (heizt, kühlt, ruht) zeigen; „Automatisch“ bündelt diese Angaben.
- Warmwasserbereiter: Modus, Solltemperatur, Wassertemperatur.
- Luft- und Entfeuchter: aktuelle Aktion und Feuchte („Befeuchtet · 41 %“).

### Größenvarianten

- Doppelt breit: −/+ für die Temperatur, Modustasten oder nichts.
- Zwei Reihen hoch: −/+ und Modustasten zugleich. Was nicht auf die Leiste passt, verschwindet hinter einer Taste „···“. „Aus“ steht nie auf der Leiste.
- Luftbefeuchter alternativ mit Regler oder Ein/Aus-Schalter.
- Geräte mit Steuerung zeigen eine Ein/Aus-Taste auf dem runden Symbol.

### Bedienung

- **Tippen oder Halten:** öffnet die Karte (Tippen kann auf Ein/Aus umgestellt werden). Tippen auf das runde Symbol schaltet ein laufendes Gerät aus bzw. ein ausgeschaltetes mit dem gemerkten Modus wieder ein.
- **−/+ gehalten:** wiederholt die Änderung; die Kachel zeigt sofort den neuen Wert, gesendet wird erst nach dem Loslassen.
- **Modi:** je vom Gerät unterstützter Modus eine Taste, aktive gefüllt. Klimageräte zusätzlich Zeilen für Lüfter und Schwenk; Warmwasser eine Abwesenheitszeile; Befeuchter Modi wie normal, eco, schlafen, Boost.
- **Farben:** Heizen tieforange, Kühlen blau, Automatik grün, Aus grau.

### Detailkarte

- Kopfzeile mit Status, Ist-Temperatur (bzw. Feuchte) und Ein/Aus-Taste (nur wenn ausschaltbar).
- Temperaturring/Wählrad mit −/+ und Beschriftung „Soll“. Bei Geräten mit Bereich beide Enden, wählbar, welches Ende man ändert.
- Modustasten, aktiver Modus gefüllt; Lüfter-/Schwenkzeilen bei Klimageräten.
- Befeuchter: Feuchtering statt Temperaturring.

### Übertragung auf Symcon

- **Art ableiten:** Eine Float-Variable mit Profil `~Temperature.Room` (oder Temperaturdarstellung) und Schaltaktion ist die Solltemperatur; eine zweite ohne Aktion ist die Ist-Temperatur. Eine Integer-Variable mit Assoziationen (Auto, Komfort, Absenkung, Frostschutz usw.) ist der Modus. Meistens heißen die Variablen je Gerätemodul unterschiedlich (HomeMatic `SET_POINT_TEMPERATURE` / `ACTUAL_TEMPERATURE` / `CONTROL_MODE`, KNX-Thermostat, Homematic IP), deshalb im Editor ausdrücklich zuordnen und nur als Vorschlag ableiten. Schrittweite und Min/Max kommen aus Profil bzw. Darstellung der Soll-Variable (bei uns 0,5 K).
- **Aktionen:** `RequestAction(Soll, 21.5)`; Modus: `RequestAction(Modus, <Assoziationswert>)`. Die Modusnamen und -farben kommen aus den Assoziationen; „Aus“ erkennt das Modul an einem Namen/Wert oder an einer eigenen Ein/Aus-Variable (im Editor festlegen).
- **Aktion/Ventilstellung:** Optional eine Variable „heizt“ (Bool) oder Ventilstellung in Prozent für Farbe und Statuszeile. Ohne sie nur Soll/Ist (Ist < Soll − Schwelle kann als Hinweis „heizt“ genügen, besser aber keine geratene Anzeige).
- **Klima (Luft/Luft):** Zusätzlich Modus, Lüfter und Schwenk als Integer-Variablen mit Assoziationen; im Haushalt eher selten, daher zunächst nur Modus.
- **Warmwasser:** Soll, Ist und Modus wie oben; im Editor als Variante der Heizkachel.
- **Verlauf:** Die Karte kann (spätere Stufe) den Verlauf aus dem Archiv zeigen.
- **Entprellen:** Wegen Funkthermostaten (Duty-Cycle) nach dem Loslassen etwa eine Sekunde warten, bevor gesendet wird, und nur den letzten Wert schicken.

### Firmware-Aufwand und Priorität

- Kachel: großer Ist-Wert, kleiner Soll-Wert, −/+ (Auto-Wiederholen beim Halten, `LV_EVENT_LONG_PRESSED_REPEAT`), Modustasten mit Überlauf. Karte: Wählring (`lv_arc`) mit −/+, Modustasten, Kopfzeile.
- **Priorität hoch** für Heizung (Kern im deutschen Haushalt), mittel für Warmwasser, niedrig für Luftbefeuchter und Klimazeilen.
- Aufwand: Heizung 5 (Kachel 2, Karte 2, Modi/Zuordnung 1), Warmwasser +1, Befeuchter +1.

---

## 3. Rollläden, Jalousien, Vorhänge, Türen und Tore

### Was Tessera zeigt

- Rollläden, Jalousien, Vorhänge, Markisen, Türen, Garagentore, Tore und Gruppen. Symbol je Art, Name, Statuszeile mit Zustand und Position. Lila Kachel, solange nicht geschlossen. Der Balken füllt sich mit dem geschlossenen Teil.
- Während der Fahrt „Öffnet“/„Schließt“; bewegt sich nichts innerhalb von etwa zehn Sekunden, fällt die Anzeige zurück.

### Größenvarianten

- Direktbedienung wählbar: drei Tasten (auf, stopp, zu), Positionsregler oder nichts; es werden nur Funktionen angeboten, die das Gerät kann.
- Eine Reihe hoch: dünner Positionsregler statt Direktbedienung.
- Bei Raffstores mit Lamellen: Schalter „Lamellenwinkel“ ergänzt Winkelbedienung, wenn Platz ist. Einstellung „Lamellen offen bei“ 100 % oder 50 %.

### Bedienung

- **Tippen oder Halten:** öffnet die Karte; „Beim Tippen“ kann auf Umschalten gestellt werden (wie Toggle).
- **Gruppen:** Karte fährt alle Behänge zugleich; eine Taste öffnet eine Seite mit je einer Karte pro Behang (nur auf Boards mit mindestens 8 MB Flash).

### Detailkarte

- Kopfzeile: Zustand, Position, Lamellenwinkel.
- Positionsregler, Lamellenregler (bei Raffstores), Tasten auf/stopp/zu; beim Fahren ist die aktive Richtung gefüllt. Vorhänge, Markisen, Türen und Tore bekommen Seitwärtspfeile.
- Garagentor ohne Position: großes Symbol mit Auf/Zu.
- Akkustand oben rechts, unter 20 % rot.

### Übertragung auf Symcon

- **Art ableiten:** Variable mit Profil `~Shutter` bzw. `~Shutter.Reversed` (Integer-Stufen), `~Intensity.100` mit Rollladen-Bezug oder die Symcon-8-Darstellung für Rollladen/Jalousie. Bei Homematic/KNX/Shelly: Position als Float 0–1 oder Integer 0–100, dazu oft Stopp als eigene Variable oder `STOP`-Aktion. Wichtig ist die **Richtung**: 0 = auf oder 0 = zu unterscheidet sich je Modul; deshalb im Editor „Umkehren“ pro Kachel (Tessera: 100 % = offen).
- **Aktionen:** Position setzen per `RequestAction(Pos, Wert)`. Auf/Ab/Stopp je nach Modul: Integer-Variable mit Assoziationen (Hoch/Stopp/Runter, Profil `~ShutterMoveStop`) oder Bool-Variable (auf/zu) plus Stopp-Variable. Im Editor: Variablen für Position, Bewegung, Stopp und Lamellen getrennt wählbar.
- **Fahrtrichtung:** Nur wenn eine Zustandsvariable (fährt auf/ab) existiert; sonst aus Positionsänderung ableiten (Position steigt/fällt) mit Zeitablauf.
- **Garage/Tor:** Meist ein Taster (Impuls) und ein Kontakt (Bool, offen/zu): Kachel mit Zustand aus dem Kontakt, Taste löst Impuls aus; besser mit Rückfrage.
- **Gruppen:** Liste mehrerer Rollläden pro Kachel („Alle Rollläden“, „Erdgeschoss“), der Editor zählt, `RequestAction` wird je Mitglied aufgerufen, Anzeige = Durchschnitt oder „gemischt“.

### Firmware-Aufwand und Priorität

- Kachel: Symbol je Art, Füllbalken, Tastenreihe oder Regler. Karte: stehender Regler (senkrecht, oben = offen), Lamellenregler, Tastenreihe. Rollladenbalken im Symbol (animiert nach Position) ist ein Zusatz, der gut ankommt, aber nicht nötig ist.
- **Priorität hoch** für Rollläden, mittel für Tore (Sicherheit: Rückfrage vor „Zu/Auf“ bei Garagentoren einplanen).
- Aufwand: Rollladen 4 (Kachel 1,5, Karte 1,5, Zuordnung/Umkehren 1), Raffstore-Lamellen +0,5, Tor +1.

---

## 4. Schlösser und Alarmanlagen

### Was Tessera zeigt

**Schloss**

- Farben: grün = abgeschlossen, rot = offen/entriegelt/klemmt, orange = in Bewegung. Zweite Zeile mit Zustandstext.

**Alarmanlage**

- Schild: grau = unscharf, grün = scharf, orange = wird scharf/Verzögerung, rot = Alarm. Die Zustandszeile kann Restzeit zeigen („Wird scharf · 0:24“). Ringanimation: langsam beim Scharfschalten, schnell bei Anwesenheit, einmal pro Sekunde bei Alarm.

### Bedienung

- **Schloss, Tippen:** Ist das Schloss entriegelt, sperrt ein Tippen sofort zu. Ist es verriegelt, wird die Kachel orange mit „Bestätigen“, ein zweites Tippen innerhalb von fünf Sekunden entriegelt. Ein einzelner Fehltipp entriegelt nie. **Halten:** öffnet die Karte. Einstellung „Beim Tippen“: automatisch, Steuerung öffnen, nur anzeigen, Aktion ausführen. Einstellung „Hier entriegeln“: „nach Bestätigung“ (Standard) oder „nie“ (nur Zusperren, sinnvoll für Eingangsbereich, Garage, Kinderzimmer).
- **Alarm:** Tippen oder Halten öffnet die Karte.

### Detailkarte

- **Schloss:** großer Schlüssel zum Sperren bzw. (zweites Tippen) Entsperren; Taste „Tür öffnen“ für Schlösser mit Falle, mit Rückfrage „Wirklich öffnen?“ (zweites Tippen innerhalb von fünf Sekunden); bei Klemmen eine Taste „Entsperren“ mit Rückfrage; Kopfzeile mit Zustand und, wenn bekannt, wer zuletzt geändert hat.
- **Code:** Verlangt das Schloss einen Code und ist kein Standardcode hinterlegt, ersetzt ein Ziffernblock das zweite Tippen. Nur Ziffern; falsche Codes sperren den Ziffernblock vorübergehend. Tessera meldet fehlgeschlagene Eingaben als Ereignis (mit Entität und Zähler, aber ohne den Code).
- **Alarm:** je unterstütztem Modus eine Taste (Zuhause, Abwesend, Nacht, Urlaub, Benutzerdefiniert, Unscharf). Bei Eingangsverzögerung nur eine Taste „Unscharf“. Bei Codepflicht öffnet sich der Ziffernblock mit Titel wie „Zuhause scharf“; Löschen, OK, optional automatisches Senden nach N Ziffern. Rückmeldung „Falscher Code“; ändert sich nach zehn Sekunden nichts: „Nichts geändert. Code prüfen.“ Drei falsche Codes sperren 30 Sekunden, dann verdoppelt, bis 15 Minuten; die Sperre überlebt einen Neustart. Bei offener Tür/Fenster beim Scharfschalten (Alarmo) listet die Karte sechs Sekunden lang, was offen ist. Bei Alarm weckt das Display, öffnet den Ziffernblock in Rot (oder bei codelosen Anlagen eine Karte mit „Unscharf“).
- **Sicherheit:** Der Code wird gesendet und sofort verworfen, nie gespeichert oder protokolliert.

### Übertragung auf Symcon

- **Schloss:** Bool-Variable mit Profil `~Lock` (bzw. `~Lock.Reversed`; Darstellung „Schloss“ in Symcon 8, bitte Namen prüfen) oder Integer-Zustandsvariable (verriegelt, entriegelt, offen, klemmt). Aktion `RequestAction(Var, true/false)`, Öffnen über eigene Taster-Variable oder Skript. Zwei-Tipp-Bestätigung und Zeitfenster liegen im Display, nicht in Symcon.
- **Code:** Ein Code darf **nicht** auf dem Display liegen oder im MQTT-Verkehr im Klartext stehen, wenn das Netz nicht abgesichert ist. Empfehlung: Anlagen mit Code (Alarm) über MQTT-TLS betreiben oder den Code am Display gar nicht abfragen und die Bedienung auf „nur ansehen“ beschränken; Entriegeln mit Bestätigung statt Code. Wird ein Code verlangt: Display sendet ihn einmalig als Aktionsparameter, Modul übergibt ihn an das Gerätemodul (z. B. Skript mit Code-Parameter) und protokolliert ihn nie (auch nicht im Debug).
- **Alarm:** Integer-Variable mit Assoziationen (z. B. 0 unscharf, 1 Zuhause, 2 Abwesend, 3 Nacht), Alarmzustand als Bool/Integer, Verzögerungsrest als Zahl (optional). Aktionen: `RequestAction(Modus, Wert)`; manche Systeme brauchen Skripte (Ajax, Alarm-Panel via Modul, KNX-Zentrale). Zuordnung im Editor je Modus: Name, Wert, Farbe.
- **Alarmauslösung:** Ein eigenes Ereignis (Topic), das Seite/Karte aufdrängt, ist eine Zusatzfunktion (Phase 2).

### Firmware-Aufwand und Priorität

- Schloss: Kachel mit Zustandsfarbe, Zwei-Tipp-Logik (Timer 5 s), Karte mit großer Taste. Ziffernblock als eigener Baustein (auch für Alarm). Alarm: Schild mit Ringanimation (`lv_arc`/`lv_anim`), Modustasten, Ziffernblock mit Sperrlogik, Aufwachen bei Alarm.
- **Priorität:** Schloss mittel (nur wenn smarte Schlösser vorhanden), Alarm niedrig bis mittel (viele Haushalte haben eine eigene Zentrale, deren Bedienung man nicht auf ein Wanddisplay ziehen will). Anzeige des Zustands als einfache Statuskachel (`status`, siehe konzept-editor 6) kann vorab genügen.
- Aufwand: Schloss 2 (ohne Code), Ziffernblock 1, Alarm 3 inklusive Ziffernblock-Nutzung.

---

## 5. Staubsauger

### Was Tessera zeigt

- Symbol, Name, Zustand (Angedockt, Reinigt, …) und Akku. Türkis bei der Arbeit, rot bei Fehler.

### Größenvarianten

- Ab zwei Reihen Höhe: Karte der Wohnung, Räume zum Auswählen, Routinen oder Karte plus Räume (Einstellung „Direktbedienung auf der Kachel“). Nur, was der Roboter kann.
- Eine Leiste unten zeigt Symbol, Name, Akku, Zustand und Tasten, beim Reinigen mit Fortschrittslinie.
- Schmale Kachel: „Nach Räumen“ steht vorn; weitere Räume und Routinen klappen in einen Sammelpunkt mit Anzahl.
- Kleine 4-MB-Boards: einfache Kachel nur mit Start, Stopp, Dock.

### Bedienung

- **Tippen/Halten:** öffnet die Karte.
- **Tasten richten sich nach dem Zustand:** angedockt = Start; Reinigen = Pause, Dock; pausiert = Fortsetzen, Dock; auf Rückfahrt = Stopp. Nicht erreichbar = keine Tasten.
- **Räume:** in der gewünschten Reihenfolge antippen, jeder zeigt seine Nummer; die Taste „Reinigen“ zeigt die Anzahl. Mehrere Etagen: je Etage eine Ansicht. Räume müssen im Hausautomations-System Bereichen zugeordnet sein.
- **Saugen und Wischen:** Ansicht mit Reinigungsmodus (Saugen, Saugen+Wischen, Wischen), Saugstufen (Leise, Normal, Turbo, Max) und Wasserstufen (Mild, Standard, Intensiv); nur die zum Modus passenden Zeilen.

### Detailkarte

- Status mit Zustand und Akku; beim Reinigen aktueller Raum, Fortschritt, gereinigte Fläche; bei Fehler die gemeldete Ursache.
- Karte in den Display-Farben mit Raumfarben und Wänden (die meisten Roboter aktualisieren sie nur beim Reinigen, zuletzt gezeigter Lauf bleibt).
- Tasten: Reinigen, Dock, Pause, Fortsetzen, Stopp, Orten.
- Routinen: Tasten für in der Hersteller-App angelegte Abläufe.

### Übertragung auf Symcon

- Es gibt kein einheitliches Staubsauger-Modul in Symcon; die Daten hängen am Gerätemodul (Roborock, Dreame, Valetudo per MQTT, Ecovacs usw.). Abbildung über vier Variablen: Zustand (Integer mit Assoziationen: angedockt, reinigt, pausiert, zurück, Fehler), Akku (`~Battery.100`), Fehlertext, Befehl (Integer-Variable mit Aktionen Start/Pause/Dock oder getrennte Tastenvariablen). Saugstufe als Integer mit Assoziationen.
- **Räume und Karte:** gerätespezifisch (Segmente, Kartenbild). Für ein Wanddisplay nicht allgemein ableitbar; pragmatisch: Räume als Liste von „Taste + Skript/Variable“ im Editor, keine Kartendarstellung.
- **Art ableiten:** nicht möglich; nur über ausdrückliche Zuordnung im Editor.

### Firmware-Aufwand und Priorität

- Einfache Variante (Zustand, Akku, Start/Pause/Dock): 2 Tage. Räume, Saugstufen +1,5. Kartendarstellung (Bild oder Vektoren übertragen, 480×480 und mehr Speicher): +2 oder mehr, **nicht empfohlen**.
- **Priorität niedrig.**

---

## 6. Fernbedienung

### Was Tessera zeigt

- Symbol und Name. Ein: Kachel amber, zweite Zeile nennt die laufende Aktivität (z. B. „Fernsehen“) oder „An“. Aus: Symbol durchgestrichen, „Aus“.
- Auf Kacheln größer als eine Zelle optional Ein/Aus-Schalter zur Direktbedienung; weitere Größenunterschiede nennt die Seite nicht.

### Bedienung

- **Tippen/Halten:** öffnet die Karte. „Beim Tippen“: automatisch/Steuerung öffnen, nur anzeigen, Ein/Aus oder einzelnen Befehl senden.

### Detailkarte (je nach Gerät)

- **Tastenfeld:** Ring aus vier Pfeilen um OK, links Zurück, Home, Wiedergabe/Pause, rechts Lautstärke und Stumm; bei größerem Ring wandern die Tasten in Reihen darunter. Nur unterstützte Tasten erscheinen; Ein/Aus in der Kopfzeile.
- **Aktivitäten** (Hubs wie Harmony): je Aktivität eine Zeile, laufende markiert, Ein/Aus in der Kopfzeile.
- **Sonstige:** eine große Ein/Aus-Taste mit Zustand.
- Einzelbefehle: Kachel auf „Aktion ausführen“ stellen, Befehl eintragen.

### Übertragung auf Symcon

- Symcon kennt keine Fernbedienung als Typ. Möglichkeiten: Tasten-Variablen (Integer mit Assoziationen für Pfeile, OK, Zurück, Home, Lautstärke), ein Skript je Taste oder Medien-Module (Harmony, Samsung, LG, Sonos über eigene Module). Im Editor als Liste „Taste (Symbol) → Variable/Skript“ pflegen, ein Standardlayout (Tastenfeld) wird aus der Liste befüllt.
- Aktionen per `RequestAction` auf die Tastenvariable oder Skriptstart (`IPS_RunScriptEx`); gedrückt halten für Wiederholen (Lautstärke) gehört in den Display-Ablauf.

### Firmware-Aufwand und Priorität

- Tastenfeld (Ring mit vier Pfeilen, runde Tasten, optional Aktivitätenliste): 3 Tage. Priorität **niedrig**; für den Alltag reicht oft eine Szenen- oder Tasterkachel pro Befehl (vorhanden) plus eine Medien-Kachel (siehe konzept-editor, „Später/optional“).

---

## Gemeinsame Bausteine (für alle Kacheln)

1. **Kachelgrundlage** (vorhanden/zu erweitern): Symbol, Name, zweite Zeile, Farbe/Pastellhintergrund, scrollender langer Name, Zustandsfarbe.
2. **Kartenrahmen:** Kopfzeile mit Zustand, Hauptwert und Ein/Aus-Taste, Schließen, Inhaltsbereich; breite Karten legen Voreinstellungen rechts als Spalte, schmale unter die Regler.
3. **Regler:** waagerecht (Kachel), senkrecht (Karte), Stufenleiste mit −/+ (Alternative für schwache Displays); Senden erst nach dem Loslassen, eigene Rückmeldung unterdrücken, solange der Finger auf dem Regler ist.
4. **Tastenreihe/Modustasten** mit Überlaufpunkt „···“; aktive Taste gefüllt.
5. **Ziffernblock** (Schloss, Alarm) mit Sperrlogik.
6. **Wartezustand:** Drehkreis nach dem Befehl, Rückfall auf den echten Wert, wenn nach etwa zehn Sekunden keine Rückmeldung kommt.

## Allgemeine Bedienmuster (gelten für alle Kacheln)

- **Tippen schaltet oder löst die Hauptaktion aus; Halten öffnet die Steuerung (Karte).** Bei Heizung, Rollladen, Alarm und Staubsauger öffnet bereits Tippen die Karte, weil ein einzelner Schaltvorgang dort nicht sinnvoll ist; je Kachel einstellbar („Beim Tippen: Karte / Schalten / nur anzeigen / Aktion“).
- **Gefährliche Aktionen brauchen eine Bestätigung** (zweites Tippen innerhalb von 5 Sekunden): Entriegeln, Tür öffnen, Garagentor, Alarm aus. Optional „nie am Display entriegeln“.
- **Direktbedienung wächst mit der Größe:** 1×1 nur Zustand und höchstens Voreinstellungen; eine Reihe hoch ein dünner Regler; zwei Reihen hoch Regler plus Voreinstellungen bzw. −/+ plus Modi. Nur anbieten, was das Gerät kann.
- **Voreinstellungen** als runde Tasten, höchstens vier je Kachel, aktive mit Ring.
- **Farbsprache:** Licht = eigene Lampenfarbe; Heizen orange, Kühlen blau, Auto grün, Aus grau; Rollläden lila, solange nicht zu; Schloss grün zu, rot offen, orange in Bewegung; Alarm grau/grün/orange/rot; Staubsauger türkis bei der Arbeit, rot bei Fehler; Fernbedienung amber, wenn an.
- **Sofortige Rückmeldung:** Die Kachel zeigt den neuen Wert sofort (Regler, −/+), gesendet wird gesammelt nach dem Loslassen; bei ausbleibender Rückmeldung springt die Anzeige zurück.
- **Seitenpunkte** unten für mehrere Seiten, Wischen zwischen Seiten, Kachel `seite` für feste Sprünge.
- **Kopfzeile** mit Uhr, Außentemperatur/Wettersymbol und ggf. Symbolen für offene Fenster/Alarm; antippen führt zu Wetterkarte.
- **E-Paper bzw. einfache Displays:** Regler werden zu Stufenleisten mit −/+ (für unser Farb-Display nicht nötig, aber ein Muster für schwächere Hardware).
- **Gruppen:** eine Kachel bedient mehrere Geräte, die Karte bietet eine Einzelansicht.
- **Unbekannte Typen:** ältere Firmware zeigt neue Kachelarten nur an (`anzeige`) und bedient sie nicht (siehe konzept-editor, 6).

## Empfohlene Reihenfolge

1. Licht mit Regler und Presets, Schalter (hoch).
2. Rollladen mit Tasten und Regler (hoch).
3. Heizung mit −/+ und Modi, danach Warmwasser (hoch/mittel).
4. Ziffernblock plus Schloss, danach Alarm (mittel/niedrig).
5. Tor, Lüfter, Befeuchter (niedrig).
6. Staubsauger (einfach) und Fernbedienung (niedrig, nur bei Bedarf).

Summe grob: hoch (Licht, Schalter, Rollladen, Heizung) etwa 15 Tage; mittel (Warmwasser, Tor, Schloss, Alarm) etwa 8 bis 9 Tage; niedrig (Lüfter, Befeuchter, Staubsauger, Fernbedienung) etwa 7 bis 10 Tage.

## Quellen

- https://tessera-maxgramser.on-forge.com/docs/tiles/lights (Licht, Schalter, Lüfter)
- https://tessera-maxgramser.on-forge.com/docs/tiles/climate (Heizung, Klima, Wasser)
- https://tessera-maxgramser.on-forge.com/docs/tiles/covers (Rollläden, Vorhänge, Türen)
- https://tessera-maxgramser.on-forge.com/docs/tiles/security (Schlösser, Alarm)
- https://tessera-maxgramser.on-forge.com/docs/tiles/vacuum (Staubsauger)
- https://tessera-maxgramser.on-forge.com/docs/tiles/remote (Fernbedienungen)
- Weitere Kacheltypen laut Navigation, hier nicht ausgewertet: media, scenes, sensors, history, energy, text, weather, calendar, map, values (jeweils unter /docs/tiles/…), Kameras unter /docs/cameras.
