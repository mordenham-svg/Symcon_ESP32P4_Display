# Kacheltypen: Info und Medien (Recherche nach Tessera)

Stand der Recherche: Dezember 2026. Grundlage sind die Tessera-Doku-Seiten (siehe Quellen am Ende). Tessera arbeitet mit Home Assistant; hier wird jeweils auf Symcon 8 übertragen. Einordnung in das Gesamtkonzept: [../konzept-editor.md](../konzept-editor.md), Abschnitt 6. Alle Seiten waren ladbar. Die Aufwandsangaben sind Schätzungen (Tage für einen Entwickler, inkl. Editor-Eigenschaften und Test auf dem Display, ohne Symcon-Modul-Grundgerüst).

## Übersicht

| Typ | Größen | Tippen | Halten | Symcon-Daten | Priorität | Aufwand (Tage) |
|---|---|---|---|---|---|---|
| Medien (Player) | 2×1 mit Tasten, 2×2 mit Titel mittig, ab ca. 3×3 Cover-Kachel | Karte öffnen (einstellbar) | Karte öffnen | Status, Titel, Interpret, Lautstärke, Cover-URL, Steuerskripte/Aktionen | hoch | 6–8 (ohne Cover 3–4) |
| Szene / Skript / Taster | 1×1, größere mit Knopf | auslösen | kleine Karte mit letztem Lauf | Skript-ID oder Variable mit Aktion; „Zuletzt“ aus Skriptobjekt | hoch | 1–2 (Szene/Taster gibt es teils schon) |
| Automation (Ereignis an/aus) | 1×1, größer mit Schalter | an/aus | Aktionen ausführen | Bool-Variable (Ereignis aktiv) bzw. Ereignis-Objekt | niedrig | 1 |
| Sensor (Wert) | 1×1, 2×1, 1×2, ab 2×2 | Verlaufskarte | Verlaufskarte | Variable + Archiv, Profil/Darstellung (Einheit, Nachkomma) | hoch | 3–4 (Stile Name/Groß/Verlauf/Anzeige) |
| Status (Binär) | 1×1 bis groß | Verlaufskarte | Verlaufskarte | Bool-Variable | hoch | 1 (gibt es schon als `status`) |
| Wert (Zahl einstellen) | 1×1, 2×1 mit −/+, 1×2 | Karte | Karte | Variable mit Min/Max/Schritt, Aktion | mittel | 2–3 |
| Auswahl | 1×1, größer mit Pfeilen | Karte mit Liste | Karte mit Liste | Variable mit Assoziationen (Aufzählung) | mittel | 2 |
| Timer | 1×1, größer mit Tasten | Start/Pause | Karte | Dauer-Variable, Skript oder Modul „Countdown“/Zeitgeber | niedrig | 2–3 |
| Template / Text | ab 2×2 | nichts | – | Text-Variable (Modul formatiert), siehe unten | mittel | 2–3 (Anzeige) |
| Texteingabe | 1×1, 2×1 und größer | Eingabeseite mit Tastatur | – | String-Variable mit Aktion | niedrig | 3–4 |
| Karte / Personen | 1×1 bis Vollseite | Vollbildkarte bzw. Person | Verlauf | Anwesenheitsvariablen statt Karte | Person: mittel, Karte: nicht empfohlen | Person 1–2, Karte >10 |

## 1. Medien (Music and media)

**Was die Kachel zeigt.** Symbol, Name und Zustand („Wiedergabe“, „Leerlauf“). Je nach Einstellung „Darstellung“: Name und Status, großer Zustandswert, Albumcover oder Favorit.

**Größen.**
- 1×1: Symbol, Name, Zustand.
- Breit (2×1) mit Bedienung: aktueller Titel (sonst Zustand), Lautstärke sofern der Player sie meldet, direkte Tasten Zurück / Play-Pause / Weiter, wahlweise Lautstärkeregler mit Stumm-Taste.
- Zwei Zeilen hoch: Titel mittig, Tasten darunter.
- Einzeilig: dünner Lautstärkeregler möglich; bei zwei Zeilen und bei Favoriten nicht.
- Große Cover-Kachel (Tessera: ab etwa 3×3 auf 10 Zoll, nur bei 7 Zoll und mehr): helles Cover, oben links Lautsprechername, oben rechts Lautstärketasten, unten links Titel, unten rechts Wiedergabetasten, Fortschrittslinie am unteren Rand. Vollseiten-Kachel: Cover abgedunkelt. Auf 5 Zoll und kleiner gibt es das nicht – für uns relevant.
- Leerlauf mit Cover-Darstellung: abgedunkelte Cover aus der Bibliothek (bei Spotify „gelikte Titel“). Für Symcon überflüssig.

**Bedienung.** Tippen öffnet standardmäßig die Karte (alternativ nur anzeigen, Aktion, An/Aus). Halten öffnet ebenfalls die Karte. Der Lautstärkeregler sendet erst beim Loslassen. Favorit-Kachel: Tippen startet eine Playlist/ein Album, erneutes Tippen pausiert.

**Detailkarte.** Kopfzeile (zurück, Lautsprecher-Auswahl, Ein/Aus), Titel/Interpret/Album mit Cover und aus dem Cover abgeleiteter Farbe, Fortschrittsbalken mit Spulen (Radio: „Live“), Tasten Zurück/Play/Weiter/Zufall/Wiederholen, Lautstärkezeile (−, Regler, +; langes Drücken auf − schaltet stumm), Quellen (Eingänge, Sonos-Favoriten), Lautsprechergruppen, Bibliotheks-Browser. Auf Geräten ohne Bildspeicher gibt es kein Cover und keinen Browser.

**Übertragung auf Symcon.**
- Es gibt keinen einheitlichen „Media-Player“-Typ wie in Home Assistant. Pro Player-Modul unterschiedlich: Sonos-Modul (Variablen u. a. Status/Transportzustand, Titel, Interpret, Album, Lautstärke, Stumm, Cover-URL – genaue Ident-Namen vor der Umsetzung im installierten Modul prüfen), Spotify-Modul, Denon/HEOS, Kodi, Plex, Apple-TV usw.
- Lösung wie bei Wetter: **eigenes Symcon-Modul „Medien-Kachel“** pro Player. Im Editor wählt man die Variablen (Status, Titel, Interpret, Lautstärke, Cover) und die Steuerung (Play, Pause, Weiter, Zurück, Lautstärke) als Variable mit Aktion oder Skript. Das Modul sendet ein kleines JSON pro Player (Zustand, Titel, Interpret, Dauer/Position, Lautstärke, Cover-Version) über MQTT; die Bedienung kommt als Befehl zurück und das Modul führt `RequestAction` bzw. das Skript aus. Position nur alle paar Sekunden oder gar nicht senden; die Fortschrittslinie rechnet das Display selbst hoch.
- Profile/Darstellungen: Lautstärke braucht Slider-Darstellung (0–100); Status als Aufzählung (Wiedergabe/Pause/Stop). Das Modul sollte die Zustände auf eine feste Liste abbilden (playing, paused, stopped, idle), damit Display und Editor modulunabhängig bleiben.
- Quellen, Gruppen und Bibliotheks-Browser: nicht umsetzen. Das ist in Symcon pro Modul stark verschieden und der größte Kostentreiber.

**Wie kommt das Cover aufs Display.**
- Quellen: Sonos liefert eine URL auf dem Player im lokalen Netz (HTTP), Spotify eine HTTPS-URL beim Spotify-CDN (meist JPEG, bis 640×640), andere Module ein Bild als Medienobjekt (Base64) oder eine URL.
- Das Display soll nicht selbst beliebige HTTPS-Adressen laden (TLS-Zertifikate, Speicher, Weiterleitungen). Besser: **das Symcon-Modul lädt das Bild, skaliert es auf die Kachelgröße (z. B. 240×240 oder 320×320, JPEG Qualität ca. 80) und stellt es bereit** – entweder als Medienobjekt (Bild) mit WebHook (`/hook/...`, das Display lädt per HTTP) oder als Binär-Nachricht über MQTT. Das Topic enthält eine Cover-Version (Hash der URL); das Display lädt nur bei Änderung neu. Skalieren in PHP geht mit GD (`imagecreatefromstring`, `imagecopyresampled`, `imagejpeg`); ob GD in der Symcon-Installation aktiv ist, ist vor Baubeginn zu prüfen.
- **JPEG-Dekodierung auf dem ESP32-P4 ist möglich**: Der Chip hat einen Hardware-JPEG-Codec (in ESP-IDF als Treiber `esp_driver_jpeg`), außerdem decodiert LVGL JPEG per TJpgDec/libjpeg-turbo in Software. Ein 320×320-Cover ist in Software nach grober Schätzung im Bereich einiger zehn Millisekunden machbar, mit Hardware schneller. Zielformat: RGB565 in PSRAM, als `lv_image` (Puffer mit `lv_draw_buf`). Wichtig: **progressive JPEGs** werden vom Hardware-Codec und TJpgDec nicht unterstützt; das Modul sollte deshalb immer baseline-JPEG neu kodieren (macht GD standardmäßig). PNG wäre größer und langsamer.
- Speicher: 320×320×2 Byte = 200 kB je Cover im PSRAM, unkritisch; höchstens ein bis zwei Cover im Speicher halten.
- Fallback ohne Cover: Symbol und Titel, wie Tessera es auf kleinen Geräten tut.

**Firmware (LVGL).** Basis-Kachel mit Tasten und Regler: mittel (3–4 Tage). Kartenseite mit Fortschrittsbalken: 1–2 Tage. Cover-Pipeline (Laden, Dekodieren, Anzeigen, Fehlerfälle) 2–3 Tage. Gesamt 6–8 Tage mit Cover, 3–4 ohne. Der Regler muss wie bei Tessera erst beim Loslassen senden (weniger MQTT-Verkehr, kein Gegenregeln durch Rückmeldungen).

**Priorität: hoch.** In deutschen Smart Homes mit Symcon sind Sonos (und HEOS/Denon) sehr verbreitet; Lautstärke und Play/Pause an der Wand sind häufig gewünschte Funktionen. Empfehlung: erst ohne Cover (Titel, Interpret, Tasten, Lautstärke), Cover als zweite Stufe. Das passt zum „Später/Optional“ in Abschnitt 6 des Konzepts, sollte aber vorgezogen werden, wenn ein Sonos vorhanden ist.

## 2. Szene, Skript, Taster (Scenes, scripts and buttons)

**Zeigt.** Symbol, Name und eine zweite Zeile mit dem letzten Lauf („heute 14:32“, „Gestern …“, Datum, „noch nie“). Während ein Skript läuft: „Läuft …“ und andere Farbe.

**Größen.** 1×1 nur Symbol und Name. Größere Kacheln bekommen einen eigenen Knopf (Aktivieren / Ausführen / Drücken); eine Vollseiten-Kachel wird ein einziger großer Knopf.

**Bedienung.** Tippen löst aus. Halten öffnet eine kleine Karte mit Name und letztem Lauf. Tessera bietet je Kachel „Beim Tippen“: automatisch, Karte öffnen, nur anzeigen, An/Aus (nur Skripte, bricht laufendes Skript ab), Aktion ausführen. Skripte mit Eingabefeldern gehen nicht direkt: man legt ein zweites Skript an, das das erste mit festen Werten aufruft.

**Automationen (eigener Typ).** Roboter-Symbol, bernstein „An“, grau durchgestrichen „Aus“, „Nicht verfügbar“. Tippen schaltet an/aus, Halten führt die Aktionen aus, ohne die Bedingungen zu prüfen.

**Symcon.**
- Szene = Skript (`IPS_RunScript`) oder Variable mit Aktion (Bool/Integer-Taster, Darstellung „Taster/Button“ in Symcon 8). Die bestehenden Typen `szene` und `taster` aus dem Konzept decken das ab.
- „Letzter Lauf“: das Skriptobjekt hat `LastExecute`; das Modul kann die Zeit bei Änderung senden. Optional, nur Mehrwert bei großen Kacheln.
- „Läuft“: `IPS_GetScript(...)['ScriptIsRunning']` bzw. besser eine Hilfsvariable, die das Skript selbst setzt.
- Automation: Symcon-Ereignisse (`IPS_SetEventActive`); die Kachel liest `Active` des Ereignisses. Deutsche Haushalte nutzen eher Ereignisse in Skripten; daher niedrige Priorität.

**Firmware.** Gering: Szene/Taster gibt es; neu sind die zweite Zeile mit Zeit, der Laufzustand und größere Knöpfe. 1–2 Tage; Ereignis-Schalter +1.

**Priorität: hoch** für Szene/Skript/Taster (zentrales Bedienmittel), niedrig für Automation.

## 3. Sensoren und Statuskacheln (Sensors and meters)

**Zeigt.** Wert mit Einheit und Nachkommastellen aus dem Profil, Name, Symbol. Binärsensoren (Tür, Fenster, Bewegung, Rauch) als Statuskachel mit passenden Worten (Offen/Geschlossen, Erkannt/Frei).

**Darstellungsstile.**
- Name und Status (Symbol, Name, Wert).
- Großer Wert (große Zahl, kleines Symbol und Name darüber).
- Verlauf: Wert plus geglättete Linie über 1, 6 oder 24 Stunden mit Füllung (nur Zahlen).
- Anzeige („Meter“): Ring, Skala/Band oder Balken über einem Bereich, Farbe wechselt in bis zu drei Abschnitten (nur Zahlen).
- Statuskacheln: nur die ersten beiden Stile. Symbol rot bei Gefahr-Arten (Rauch, Gas) wenn aktiv, sonst bernstein, aus grau.

**Größen.** Doppelt breit: Verlauf neben dem Wert. Hoch: Verlauf unter dem Wert. Lang mit Platz: Ring links, 24-h-Linie rechts. Groß: Balken mit mehr Segmenten (bis 60). Stehend: Balken senkrecht.

**Bedienung.** Tippen und Halten öffnen die Verlaufskarte (24 h, oder 1 h je Einstellung). Keine Regler. Tessera erlaubt alternativ: nur anzeigen oder Aktion.

**Detailkarte.** Verlaufsdiagramm des Werts; bei uns aus dem Symcon-Archiv (`AC_GetLoggedValues`), vom Modul verdichtet (wie `verlauf` im Konzept, Abschnitt 6).

**Symcon.**
- Variable (Float/Integer/Bool) mit Profil bzw. Symcon-8-Darstellung (Einheit „°C“, „%“, „W“, Nachkommastellen, Min/Max). Die Kachel liest Einheit und Nachkommastellen aus der Darstellung (`IPS_GetVariable`, `IPS_GetVariableProfile`/Presentation-Konfiguration), der Editor kann sie übersteuern.
- Bool-Wörter je Art (Tür offen/zu usw.) kommen aus dem Kachel-Symbol-Typ im Editor, nicht aus Symcon.
- Verlauf: Variable muss im Archiv geloggt sein; der Editor warnt sonst.
- Zähler (kWh) bleiben reine Werte, Energie-Auswertung siehe `energie-kacheln.md`.
- Schwellen für Farben im Editor, nicht in Symcon.

**Firmware.** Der Stil „Name und Status“ und „Großer Wert“ gibt es mit `wert`/`status`. Neu: Verlaufslinie (LVGL Chart oder eigenes Canvas) 1–2 Tage, Ring/Skala/Balken (`lv_arc`, `lv_bar`, Skala) 1–2 Tage. Zusammen 3–4 Tage.

**Priorität: hoch.** Temperatur, Feuchte, Fensterkontakte, Bewegung sind das Rückgrat jedes Wanddisplays.

## 4. Werte, Auswahl, Timer (Timers, values and selects)

### Wert (einstellbare Zahl)
- **Zeigt:** Symbol, Name, Wert mit Einheit.
- **Größen:** 1×1 ohne Bedienung (bei einer Zeile kleiner Regler unter dem Namen möglich). Doppelt breit: Bedienung neben dem Namen. Zwei Zeilen hoch: Bedienung unter dem Namen (kein kleiner Regler).
- **Bedienung:** −/+ in Schrittweite, halten wiederholt etwa dreimal je Sekunde; Anzeige sofort, Senden nach dem Loslassen. Oder Regler über den gesamten Bereich, sendet beim Loslassen. Oder keine Bedienung. Tippen und Halten öffnen die Karte.
- **Karte:** große Zahl, Regler, Verlauf 1 h / 24 h / 1 Woche.
- **Symcon:** Variable mit Aktion und Slider-Darstellung/-Profil (Min, Max, Schritt). Alles vorhanden. Der Dimmer-Regler aus Konzept Abschnitt 6 ist derselbe Baustein; `wert` aus dem Konzept ist dagegen nur anzeigend, hier kommt „einstellbar“ dazu.
- **Aufwand:** 2–3 Tage (Regler, −/+ mit Wiederholung, Karte); teilt sich viel mit `dimmer`/`heizung`.
- **Priorität:** mittel (Sollwerte, Lüfterstufe, Zeitdauer).

### Auswahl
- **Zeigt:** Symbol, Name, aktuelle Auswahl.
- **Größen:** größer als 1×1 mit Pfeiltasten Zurück/Weiter (blättert in der Reihenfolge, springt am Ende an den Anfang; bei weniger als zwei Einträgen grau). Tessera zeigt höchstens 16 Einträge.
- **Bedienung:** Tippen oder Halten öffnet die Liste (aktueller Eintrag mit Haken, auf breiten Displays zwei Spalten); Auswahl wirkt sofort sichtbar, danach kommt die Bestätigung vom System.
- **Symcon:** Integer/String-Variable mit Assoziationen (Profil bzw. Symcon-8-Darstellung „Aufzählung“/„Auswahl“) und Aktion. Das Modul sendet die Liste der Assoziationen (Wert + Text + optional Symbol) einmal bei der Konfiguration; Obergrenze 16 übernehmen. Klassische Fälle: Betriebsmodus, Lüfterstufe, Quelle am AV-Receiver, Anwesenheitsmodus.
- **Aufwand:** 2 Tage (Listenkarte mit LVGL-Roller/Liste). Gleiche Karte lässt sich für Medien-Quellen, Szenenlisten und Heizungsmodus nutzen.
- **Priorität:** mittel.

### Timer
- **Zeigt:** Symbol (bernstein beim Laufen), Name, zweite Zeile: Restzeit, „Pausiert“ mit Restzeit oder volle Dauer.
- **Größen:** größer als 1×1 mit Start/Pause und Abbrechen; zwei Zeilen hoch mit großer Restzeit über den Tasten.
- **Bedienung:** Tippen startet bzw. pausiert; Halten öffnet die Karte (Name, Restzeit, Status Läuft/Pausiert/Gestoppt, Pause/Start, Abbrechen). Dauer ändert man nur im Timer selbst, nicht auf dem Display.
- **Symcon:** keine einheitliche Timer-Entität. Möglichkeiten: Variable mit Ablaufzeit (Unix-Zeit oder Sekunden) plus Start-/Stopp-Skript, oder ein Countdown-/Zeitgeber-Modul. Das Display rechnet die Restzeit lokal herunter (kein Sekundentakt über MQTT); gesendet wird nur Endzeit und Zustand.
- **Aufwand:** 2–3 Tage inklusive Modul-Seite, weil es ein festes Datenformat braucht.
- **Priorität:** niedrig (Küchenwecker ist ein netter Zusatz, im Smart-Home-Alltag selten gebraucht).

## 5. Template und Text (Templates and texts)

### Template-Kachel
- **Zeigt:** frei formulierten Text mit eingesetzten Werten (Tagesbriefing, Aufgabenlisten, zusammengehörende Zahlen). Ist das Ergebnis leer, verschwindet die Kachel. Minimum 2×2; bis 24 Zeilen, Überlänge endet mit „…“. Ergebnisgröße begrenzt (2048 Byte bei ESP32-S3, 3584 Byte bei ESP32-P4). Maximal acht Template-Kacheln je Display. Einfache Formatierung: Überschrift, Aufzählung, Fett, Farbmarken, Tabellen mit bis zu vier Spalten; keine Bilder, Links, Emoji.
- **Bedienung:** keine; bearbeitet wird im Editor (mit Vorschau und Liste der gelesenen Entitäten, die Aktualisierung auslösen).
- **Symcon:** hier ist die Vorlagen-Sprache von Home Assistant nicht übertragbar. Symcon kann Texte per PHP oder mit der HTML-Box erzeugen. Praktischer Weg: **Textvariable (String), die ein Skript oder Modul füllt**; die Kachel zeigt den Text, optional mit dem kleinen Formatierungsvorrat (Überschrift `#`, Aufzählung `-`, Farbmarken, Tabellenzeilen). Der Editor bietet Platzhalter `{Variable-ID}` mit Formatierung, das Modul setzt sie ein und sendet bei Änderung. Damit bleibt die Logik in Symcon-PHP, das Display bekommt nur Text.
- **Firmware:** Textlabel mit Mini-Markdown (LVGL-Label mit `recolor` oder Spans), Tabellen als einfache Zeilen. 2–3 Tage. Ohne Tabellen und Farben 1 Tag.
- **Priorität:** mittel. Sehr flexibel, ersetzt viele Sonderkacheln (Müllabfuhr, Termine, Tagesinfo), ist aber auf Display einfach.

### Text-Eingabe-Kachel
- **Zeigt:** Wert einer Text-Variable unter dem Namen; Passwörter als Punkte. Einzeilig mit Auslassung, ab zwei Zeilen bis ca. acht Zeilen.
- **Bedienung:** Tippen öffnet eine Eingabeseite mit Wert, Tastatur, Bestätigen und Abbrechen; Länge und Muster werden geprüft. Auf Geräten mit nur 4 MB Flash nur Anzeige.
- **Symcon:** String-Variable mit Aktion (Darstellung „Eingabefeld“). Maximallänge im Modul begrenzen.
- **Firmware:** `lv_keyboard` mit deutschem Layout (Umlaute, ß, Sonderzeichen), Cursor, Übernehmen. 3–4 Tage wegen Tastaturlayout und Zeichensatz.
- **Priorität:** niedrig. Eine Wandkachel dient selten der Texteingabe; vielleicht für Gästenamen oder Notizzettel.

## 6. Karte und Personen (Map and people)

**Was Tessera macht.** Die Karten-Kachel zeigt alle verfolgten Personen oder bis zu acht ausgewählte (je mit Farbe), als Bild vom Server gerendert (Straßen von OpenStreetMap, abschaltbar); das Display bekommt nie Koordinaten. Ansicht: alle einpassen oder um die Wohnung zentriert; Personen außerhalb am Rand als Pfeile. Marker mit Foto oder Initialen, Namen bei Platz, Zonen sichtbar. Neuzeichnen erst bei etwa 25 m Bewegung. Tippen öffnet Vollbild mit Pfeilen zum Verschieben und +/−; Tippen auf eine Person zoomt hin und zeigt unten Ort, Dauer, Batterie und die Wege des letzten Tages. Person-Kachel: Symbol, Name, Status (Zuhause/Unterwegs/Zone); Tippen öffnet die Karte, Halten den Verlauf (1 h/24 h/1 Woche); Darstellung „Karte“ möglich. Geräte-Tracker (Handy, Auto, Tag) werden zur Karte hinzugefügt, nicht einzeln dargestellt.

**Größen.** Karte funktioniert in allen Größen von 1×1 bis Vollseite; ändert sich praktisch nur, ob Namen Platz haben.

**Empfehlung für Symcon: keine Karte, sondern Anwesenheit.**
- Symcon hat keine eingebaute Ortsverfolgung. Typische Quellen: Anwesenheits-Module (FRITZ!Box-Gerätestatus/Netzwerk-Präsenz, Ping, Bluetooth), die Symcon-App oder die Home-Assistant-Companion-Anwendung (Standort an Symcon weiterleiten), Tasker/Shortcuts per WebHook. Das liefert meist nur Bool „zu Hause“ oder eine Zone, selten Koordinaten.
- Eine gerenderte Karte würde Karten-Kacheln (OSM-Nutzungsbedingungen, Rechenzeit in PHP, Bildübertragung wie bei Cover) erfordern, ist fehleranfällig und für ein Wanddisplay im Haushalt wenig nützlich.
- **Kachel „Person“ / „Anwesenheit“** ist stattdessen sinnvoll: Foto oder Initialen (kleines JPEG, einmalig vom Modul geladen, siehe Cover-Pipeline), Name, Status „Zuhause“, „Unterwegs“ oder Zonenname (Variable mit Assoziationen: z. B. 0 unterwegs, 1 zu Hause, 2 Arbeit), optional Batterie und „seit“ (Zeit der letzten Änderung, `VariableChanged` aus `IPS_GetVariable`). Tippen: nichts oder Verlaufskarte (Archiv, Bool-Verlauf als Balken „zu Hause“); Halten: Verlauf.
- Variante „Wer ist da?“: 2×1 oder 2×2 Reihe aus Foto-Kreisen mit Farbrand (grün zu Hause, grau unterwegs) für alle Familienmitglieder; das ist die nützlichste Form dieses Typs.
- **Aufwand:** Person 1–2 Tage (ohne Fotos 1), Familienreihe +1; echte Karte nicht empfohlen (mehr als 10 Tage, Tile-Server, Zoom/Pan, Vollbild).
- **Priorität:** Person/Anwesenheit mittel, Karte niedrig/nicht umsetzen.

## Empfehlung zur Reihenfolge (für Symcon-Haushalt)

1. Sensor-Stile (Verlauf, Groß, Anzeige) und Statuskacheln – größter Nutzen, wenig Risiko.
2. Szene/Skript/Taster mit „Zuletzt“ und Laufzustand.
3. Medien ohne Cover (Sonos/HEOS), danach Cover-Pipeline.
4. Wert (Regler), Auswahl (Liste), Person/Anwesenheit.
5. Template-Text als Textvariable.
6. Timer, Texteingabe, Automation: nur bei Bedarf.
7. Karte: nicht bauen.

Alle Kacheln sollten wie im Konzept auf kleinen Displays (5 Zoll) bewusst nur die kleinen Varianten anbieten: Tessera lässt Cover-Kacheln erst ab 7 Zoll zu, und auch Tabellen/Template-Text brauchen mindestens 2×2.

## Quellen

- https://tessera-maxgramser.on-forge.com/docs/tiles/lights (Navigation)
- https://tessera-maxgramser.on-forge.com/docs/tiles/media
- https://tessera-maxgramser.on-forge.com/docs/tiles/scenes
- https://tessera-maxgramser.on-forge.com/docs/tiles/sensors
- https://tessera-maxgramser.on-forge.com/docs/tiles/values
- https://tessera-maxgramser.on-forge.com/docs/tiles/text
- https://tessera-maxgramser.on-forge.com/docs/tiles/map

Hinweis: Die Aussagen zu Symcon-Modulen (Sonos, Spotify, Anwesenheit), zu GD und zur JPEG-Leistung des ESP32-P4 stammen aus eigenem Wissen, nicht aus den Quellen; vor der Umsetzung gegen die installierten Module und mit einem Test auf dem Gerät prüfen.
