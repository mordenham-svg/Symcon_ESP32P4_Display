# Kachel „Kalender“ (Google Kalender, To-do-Listen)

Stand: 7.12.2026. Planung, noch nichts umgesetzt. Ergänzt Abschnitt 6 von `docs/konzept-editor.md` (dort unter „Später/optional“ genannt). Muster wie bei 6.1 Wetter: eigenes Modul fragt die Quelle ab, ein Abruf gilt für alle Displays, Zugangsdaten liegen nur in Symcon.

„zu prüfen“ = aus der Recherche nicht sicher belegt, vor dem Bau am echten Konto testen.

## Entscheidung: nur lesen → iCal, Google API entfällt

Stand 7.12.2026: Der Kalender wird **nur gelesen** (keine Termine am Display anlegen oder ändern). Folgen:

- **Es gilt nur Stufe 1 (iCal):** Modul „Kalender“ liest die geheime iCal-Adresse; keine Google-Cloud, kein OAuth.
- **Stufe 2 (Google Calendar API, OAuth, Anlegen von Terminen) entfällt aus dem Plan** und bleibt nur als Option, falls sich die Anforderung später ändert (Abschnitte 2.3, 2.4 und Stufe 2 in 7 dienen dann als Material). Ebenso entfallen Google Tasks (2.5) und Service-Account (2.4) im Plan; To-do-Listen beginnen mit der Symcon-eigenen Liste.
- Ohne API bleibt die **Aktualität der geheimen Adresse** das Hauptrisiko (Minuten bis Stunden, zu prüfen mit einem Testtermin). Stört die Verzögerung, ist das Store-Modul „iCal-Calendar“ (3) kein Ausweg, nur die API – dann neu entscheiden.
- Die Kachel ist auf allen Displaytypen nutzbar; auf den großen Displays (lcd7/lcd8/lcd10, siehe [../displaytypen.md](../displaytypen.md)) passt die Wochenansicht schon bei kleinerem Raster.

## 1. Vorbild Tessera („Calendars and to-do lists“)

Seite: `/docs/tiles/calendar` (Navigation: Tile types > Calendars and to-do lists).

| Größe / Bereich | Tessera zeigt | Übernahme |
|---|---|---|
| 1 Zelle | aktueller Termin oder „Frei“ mit Endzeit, dünner Fortschrittsbalken | ja (1 × 1) |
| hoch / 2 × 2 | Kalendername + Datum, Termin in Kalenderfarbe mit großem Titel; zwischen Terminen der nächste mit Countdown | ja, vereinfacht |
| Platz für Liste | aktueller/nächster Termin, danach Termine nach Tagen gruppiert, Rest als „12 weitere diese Woche“ | ja (2 × 2 / 2 × 3) |
| breit | heute und Folgetage nebeneinander | ja (2 × 1, 4 × 1) |
| groß | Wochenansicht: Tage als Spalten, Stunden als Zeilen, rote Linie für „jetzt“; Ganztägige oben | ja, ab 4 × 3 (nur lcd5 / ab 4 × 4 lcd4b) |
| Sonderfälle | „+1 jetzt“ bei Überlappung; nichts im Zeitraum = nächster Termin mit Datum; Emoji im Titel als Symbol | Überlappung ja; Emoji nein (Font) |
| Tippen | öffnet Vollbild (Nächste / Tag / Woche / Monat); Termin antippen = Blatt mit Titel, Kalender, Tag, Zeiten, Ort, Notizen | Detailkarte mit Liste + Tag/Woche, Monat später |
| Halten | auf der Seite nicht beschrieben | nicht nötig; Halten = wie Tippen |
| Einstellungen | bis 6 Kalender mit Farbe, Ort-/Titelfilter, Ganztägige/Vorläufige an/aus, „Titel verbergen“ (nur Beschäftigt), Vorschau 1/3/7/14/31 Tage, Wochenstart, Stundenbereich | Auswahl siehe Abschnitt 5 |
| Buchungsmodus | Frei/Belegt + Tasten „15 min / 30 min / 1 h“ legen Termin an | nein (Stufe 2, nur wenn gewünscht) |
| Datenhaltung | Abruf alle 2 min, Filter in der App; Display speichert max. 48 Termine (80 mit PSRAM) | bei uns: Modul filtert, Obergrenze ca. 60 je Kachel |

**To-do-Kachel bei Tessera**

| Größe | Darstellung |
|---|---|
| 1 Zelle | Listenname + Anzahl offener Einträge |
| breit | Name, Zahl, erste Einträge zum Abhaken |
| ab Name + 2 Zeilen | Einträge mit Häkchen, Plus-Taste, Zähler verdeckter Einträge; erledigte darunter; Fälligkeit „Heute/Morgen/Wochentag/Datum“, überfällig rot |

- Antippen eines Eintrags hakt ab (sofort sichtbar, nach 2 s in „Erledigt“; ohne Bestätigung der Quelle nach 8 s zurück). Tippen daneben öffnet die volle Liste.
- Volle Liste: Feld „Eintrag hinzufügen“, offene, „Erledigt“ mit Papierkorb (nach Rückfrage), Umbenennen/Entfernen per Wischen oder Halten. Tastatur mit Vorschlägen aus zuletzt erledigten Einträgen. Max. 40 Einträge je Display, Rest als „+12 weitere“.
- Quellen dort: Einkaufsliste, Google Tasks, Todoist, CalDAV u. a.

## 2. Zugriffswege auf Google Kalender (PHP, ohne Composer)

### 2.1 Vergleich

| | (a) Geheime iCal-Adresse | (b) Calendar API v3 + OAuth 2.0 | (c) Service-Account |
|---|---|---|---|
| Rechte | nur lesen | lesen (`calendar.readonly`) oder lesen/schreiben (`calendar.events`) | wie (b), je nach Freigabe |
| Google Cloud nötig | nein | ja (Projekt, OAuth-Zustimmungsbildschirm, Client-ID) | ja (Projekt, Schlüsseldatei) |
| Einrichtung | Adresse kopieren und ins Modul einfügen (2 min) | aufwendig: Projekt, Client, einmalige Anmeldung im Browser, Token speichern | mittel: Konto anlegen, Kalender für die Service-Konto-E-Mail freigeben, JWT-Signierung (`openssl_sign`) im Modul |
| Mehrere Kalender | je Kalender eine Adresse | alle Kalender des Kontos per `calendarList` | nur freigegebene |
| Wiederholungen | Modul muss RRULE/EXDATE selbst auflösen | Server liefert mit `singleEvents=true` fertige Einzeltermine | wie (b) |
| Zeitzonen | im ICS (`TZID`, VTIMEZONE) selbst umrechnen | fertig in ISO-8601 mit Offset | wie (b) |
| Aktualität | Verzögerung möglich (siehe 2.2) | praktisch sofort; Änderungsabfrage per `syncToken`/`updatedMin` | wie (b) |
| Anlegen/Ändern von Terminen | nein | ja | ja (nur freigegebene, Bearbeitungsrecht) |
| Haltbarkeit | stabil, solange die Adresse nicht zurückgesetzt wird | Refresh-Token kann ablaufen (2.3) | sehr stabil, kein Ablauf durch Nutzer |
| Sicherheit | Adresse = Passwort (nie ins Log, nie ins MQTT, nie ins Repo) | Token in Symcon, Scope klein halten | Schlüsseldatei = Zugangsdaten |
| Kosten | keine | keine (Kontingent reicht weit) | keine |
| Weitere Quellen | Outlook-ICS, iCloud, Nextcloud, Synology über denselben Weg | nur Google | nur Google |

### 2.2 iCal im Detail (Weg a)

- **Adresse:** Google Kalender im Browser > Einstellungen des Kalenders > „Kalender integrieren“ > „Geheime Adresse im iCal-Format“. Form: `https://calendar.google.com/calendar/ical/<konto>/private-<geheimer-hash>/basic.ics`. Der Hash ist das Passwort; „Zurücksetzen“ macht die alte Adresse ungültig. Für Familien-/Gruppenkalender je Kalender eine eigene Adresse.
- **Format (RFC 5545):** `VEVENT` mit `UID`, `DTSTART`, `DTEND`, `SUMMARY`, `LOCATION`, `DESCRIPTION`, `RRULE`, `EXDATE`, `RECURRENCE-ID` (geänderte Einzeltermine einer Serie), `STATUS`. Zeilen sind bei 75 Zeichen gefaltet (Folgezeile beginnt mit Leerzeichen); Sonderzeichen `\n`, `\,`, `\;` müssen entschlüsselt werden; Datei ist UTF-8, also Umlaute unkritisch.
- **Zeitangaben:** drei Formen: UTC (`...Z`), mit `TZID=Europe/Berlin` (Zeit + Zonenname), „schwebend“ ohne Zone. Ganztägige Termine haben `DTSTART;VALUE=DATE:20261224` und ein exklusives `DTEND` (Folgetag). Google liefert eigene `VTIMEZONE`-Blöcke; sicherer ist, den `TZID`-Namen auf PHP-`DateTimeZone` abzubilden, statt die Regeln im Block zu parsen. Windows-Zonennamen (Outlook, z. B. „W. Europe Standard Time“) brauchen eine Zuordnungstabelle (zu prüfen).
- **Wiederholungen:** `RRULE` (FREQ, INTERVAL, COUNT, UNTIL, BYDAY, BYMONTHDAY, BYSETPOS, WKST), `EXDATE` (ausgelassene Tage, auch mehrere je Zeile), `RDATE`, geänderte Einzeltermine über `RECURRENCE-ID` (ersetzen den Serientermin an diesem Tag). Sommerzeitwechsel: Wiederholung in Ortszeit rechnen (Europe/Berlin), nicht in UTC. Eigenbau lohnt für den üblichen Umfang (täglich/wöchentlich/monatlich/jährlich, BYDAY, EXDATE, RECURRENCE-ID); Sonderfälle (BYSETPOS, mehrere BYxxx) sind der Hauptaufwand und gehören in Tests. Alternativ die Bibliothek RRULE for PHP (MIT-Lizenz, wird vom Store-Modul „iCal-Calendar“ genutzt) als einzelne Dateien ins Modul kopieren statt Composer (Lizenz und Anforderungen zu prüfen).
- **Aktualität:** Die oft genannten „bis 12 Stunden / 24 Stunden“ betreffen vor allem Google, wenn es *fremde* Feeds importiert. Wie schnell die eigene geheime Adresse Änderungen zeigt, ist in der Recherche nicht belegt; Berichte reichen von Minuten bis Stunden. **Zu prüfen** mit einem Testtermin. Ohne Abhilfe bleibt Stufe 2 (API) für Termine, die schnell erscheinen müssen. Abfrage selbst: HTTP GET (`file_get_contents` mit Stream-Context oder `curl`), `If-None-Match`/`ETag` und `Last-Modified` auswerten, Timeout 15–30 s, Antwort auf z. B. 5 MB begrenzen.
- **Größe:** Eine ICS enthält die gesamte Terminhistorie (bei alten Kalendern mehrere MB). Nur Termine im Fenster [heute − 1 Tag, heute + N Tage] behalten; Serien mit `UNTIL` in der Vergangenheit sofort verwerfen.
- **Weitere Quellen über denselben Weg:** Outlook/Microsoft 365 („Veröffentlichter Kalender“, ICS-Link), iCloud (öffentlicher Kalenderlink `webcal://` → `https://`), Nextcloud/ownCloud/Synology (ICS-Export-Link, ggf. mit Basic-Auth: Benutzer/Passwort-Felder im Modul). CalDAV direkt (`REPORT`) ist für Stufe 3 denkbar, nicht nötig.

### 2.3 Google Calendar API v3 mit OAuth 2.0 (Weg b)

- **Wichtig:** Der Geräte-Flow (`device/code`, Eingabe eines Codes am Fernseher) erlaubt laut Google-Dokumentation **keine** Kalender- oder Tasks-Scopes (nur `openid/email/profile`, `drive.file`, `drive.appdata`, YouTube). Für Symcon bleibt der Ablauf „installierte App / Desktop-Client“ mit Umleitung auf `http://127.0.0.1:<Port>` oder der Weg über eine Web-Client-ID mit Weiterleitung auf Symcon (siehe unten). Das alte Kopieren eines Codes („OOB“) ist abgeschaltet.
- **Machbarer Ablauf (zu prüfen):** Das Modul zeigt in der Konsole einen Knopf „Bei Google anmelden“. Der Browser wird auf die Zustimmungsseite geschickt, Google leitet auf `http://127.0.0.1:<Port>/?code=…` um. Der Browser auf dem Symcon-PC meldet „nicht erreichbar“, der Nutzer kopiert die Adresszeile in ein Modulfeld; das Modul tauscht den Code gegen Access- und Refresh-Token (`POST https://oauth2.googleapis.com/token`). Alternativ ein Hook im Modul (`/hook/kalender`) als Redirect-Ziel; Google verlangt für Web-Clients `https` bzw. `localhost`, im Heimnetz also nur über den Symcon-Rechner selbst (zu prüfen).
- **Token:** Refresh-Token verschlüsselt-nahe in einer Modul-Eigenschaft bzw. einem Attribut speichern (nie im Log, nie im MQTT). Access-Token (ca. 1 h) vor Ablauf per `grant_type=refresh_token` erneuern.
- **Haltbarkeit (wichtig):** Steht der OAuth-Zustimmungsbildschirm auf „Test“ und der Nutzertyp ist extern, läuft das Refresh-Token nach **7 Tagen** ab. Dauerhaft geht es nur mit Status „In Produktion“ (für den eigenen Gebrauch ohne Prüfung möglich, Google zeigt einen Warnhinweis „nicht überprüfte App“ und begrenzt auf 100 Nutzer; zu prüfen, ob für `calendar.readonly` zusätzlich eine Prüfung verlangt wird). Weitere Ablaufgründe: 6 Monate ungenutzt, Passwortänderung bei bestimmten Scopes, Widerruf, mehr als 100 Tokens je Konto und Client (ältestes wird ungültig). Das Modul muss deshalb „Anmeldung abgelaufen“ sichtbar melden (Statusvariable + Meldung in der Konsole).
- **Aufrufe:**
  - Kalenderliste: `GET https://www.googleapis.com/calendar/v3/users/me/calendarList` (Name, Farbe `backgroundColor`, Zugriff).
  - Termine: `GET .../calendars/{id}/events?singleEvents=true&orderBy=startTime&timeMin=…&timeMax=…&timeZone=Europe/Berlin&maxResults=250&fields=…` (Wiederholungen und Zeitzonen löst Google; `fields` hält die Antwort klein).
  - Anlegen: `POST .../calendars/{id}/events` (Scope `calendar.events`); Schnell-Anlegen `.../events/quickAdd`.
  - Änderungen: `syncToken` für effiziente Abfragen (zu prüfen, ob nötig; bei 15-min-Abruf reicht Vollabruf).
- **Kontingent:** 10.000 Anfragen/min je Projekt, 600/min je Nutzer und Projekt (Google-Dokumentation); ein Tagesmaximum wird nicht genannt. Bei 15-min-Abruf und z. B. 5 Kalendern sind das ca. 480 Anfragen/Tag, also weit darunter. Bei Fehler 403/429 (`rateLimitExceeded`) Wartezeit mit Backoff.

### 2.4 Service-Account (Weg c)

- Eigener Google-Konto-Typ mit Schlüsseldatei (JSON). Kalender im Google-Konto für die E-Mail des Service-Accounts freigeben. Das Modul erzeugt ein JWT (RS256, `openssl_sign`), tauscht es gegen ein Access-Token (`urn:ietf:params:oauth:grant-type:jwt-bearer`).
- Vorteil: kein Ablauf durch Nutzer, kein Browser-Anmeldeschritt, nach Einrichtung wartungsarm. Nachteil: Freigabe je Kalender nötig (Familien-/Geteilte Kalender gehen, „Geburtstage“ und Feiertagskalender nicht immer), Tasks-API funktioniert **nicht** (Google Tasks gehören dem Nutzer, keine Freigabe an Service-Konten; zu prüfen), Schlüsseldatei muss sicher in Symcon liegen. Für „Anlegen“ braucht das Service-Konto Bearbeitungsrecht.
- Einschätzung: sinnvoller Ersatz für Weg b, wenn Weg b wegen des 7-Tage-Problems nicht in Produktion gehen soll; ansonsten nachrangig.

### 2.5 Google Tasks API (To-do-Listen)

- Eigene API mit eigenem Scope (`tasks` lesen/schreiben, `tasks.readonly` nur lesen). Endpunkte: `GET https://tasks.googleapis.com/tasks/v1/users/@me/lists`, `GET .../tasks/v1/lists/{liste}/tasks`, `POST .../lists/{liste}/tasks`, `PATCH .../lists/{liste}/tasks/{aufgabe}` (z. B. `status: completed`).
- Nur über OAuth (Weg b) erreichbar; es gibt keine ICS-Adresse für Tasks. Das Fälligkeitsdatum ist ein reines Datum (Uhrzeit wird ignoriert; zu prüfen).
- Alternative ohne Google: Symcon-eigene Liste (String-Variable/JSON) oder CalDAV-`VTODO` (Nextcloud). Für den Einkaufszettel meist der einfachere Weg und unabhängig von Google; als Quelle „Symcon-Variable“ in Stufe 3 vorsehen.

## 3. Gibt es etwas für Symcon?

| Baustein | Befund | Bewertung |
|---|---|---|
| Store-Modul **iCal-Calendar** (bumaas, Repo `github.com/bumaas/iCal-Calendar`, Symcon ≥ 8.0/8.1, Version 2.3) | liest ICS (getestet mit Google, iCloud, Office 365, ownCloud, Synology); löst Wiederholungen mit „RRULE for PHP“ auf, rechnet Zeitzonen um, Abruf alle 15 min, Cache 30 Tage zurück/voraus, Funktion `ICCR_GetCachedCalendar` liefert Termine als JSON, Ganztägige als 0:00–0:00 | gut als Quelle, aber nur lesen, nur ICS, **EXDATE-Behandlung nicht dokumentiert (zu prüfen)** |
| Ein Google-Calendar-/Tasks-Modul im Store | in der Recherche nicht gefunden (Store-Liste nur teilweise gelesen, zu prüfen; auch im Symcon-Forum nachsehen) | – |
| Almanac, Abfallkalender u. a. | nur Feiertage/Müllabfuhr | nicht passend |

**Empfehlung:** Eigenes Modul „Kalender“ in dieser Bibliothek, weil
1. das Display-JSON (kompakt, Farben, Umlaute, Filter, Zeitfenster) ohnehin im Modul gebaut werden muss;
2. Stufe 2 (API, Schreiben, To-do) ein eigener Zugriff ist, der im Fremdmodul nicht liegt;
3. ein Fremdmodul eine zusätzliche Abhängigkeit mit eigenem Updatezyklus wäre.

Der Weg „Store-Modul als Datenquelle“ bleibt als **Option** im Quellentyp: Kalender-Quelle = „Instanz iCal-Calendar“ (Modul ruft `ICCR_GetCachedCalendar($id)` auf). Damit könnte ein Nutzer, der es schon eingerichtet hat, ohne zweite Abfrage starten. Kosten: Abhängigkeit vom JSON-Format des Fremdmoduls (zu prüfen); deshalb nicht als Standardweg.

## 4. Architektur

```
Google (ICS / API)  --HTTP-->  Modul „Kalender“ (Timer 15 min)
                                  |  holt, parst, filtert, expandiert N Tage
                                  |  (Europe/Berlin, UTF-8)
                                  v
                          Attribut „Termine“ (JSON, alle Kalender)
                                  |  pro Ansicht kompaktes JSON
                                  v
                    MQTT retained: Topic gemeinsam für alle Displays
```

- **Modul „Kalender“** (neue Instanz, Bibliotheksordner wie „Wetter“): Eigenschaften = Liste der Quellen (Name, Typ iCal-URL/API/Store-Instanz, Farbe, Kürzel, Sichtbarkeit), Abrufintervall (Standard 15 min, 5–60), Tage voraus (Standard 14, höchstens 31), Zeitzone fest `Europe/Berlin` (aus Symcon-Einstellung ableiten, zu prüfen).
- **Ablauf je Abruf:** Quelle laden (ETag beachten) → parsen → Wiederholungen auf [heute 00:00 − 1 Tag, heute + N Tage] auflösen → Duplikate (gleiche `UID` + Beginn) entfernen → sortieren → Obergrenze (z. B. 60 Termine nach Nähe) → JSON bauen → nur bei Änderung senden (Hash vergleichen).
- **Zusätzlich:** Minutentimer, der „jetzt/als Nächstes“ ohne neuen Abruf neu berechnet (Fortschrittsbalken, Countdown); alternativ rechnet die Firmware aus der Uhrzeit (SNTP) selbst. Empfehlung: Firmware rechnet, Modul sendet nur Termine mit absoluten Zeiten (weniger Verkehr).
- **Variablen in Symcon:** „Nächster Termin“ (Text), „Beginn nächster Termin“ (Zeitstempel), „Termine heute“ (Zahl), „Fehlerstatus“; damit auch für Ereignisse/Szenen nutzbar.
- **Fehler:** Quelle nicht erreichbar → alte Daten behalten, Status „veraltet seit …“, im JSON `"alter":<Minuten>`, damit die Kachel einen Hinweis zeigen kann. Instanzstatus 2xx bei dauerhaftem Fehler, Meldung einmalig loggen (URL nie mitloggen).
- **Geheimnisse:** ICS-Adresse und Tokens nur als Instanz-Eigenschaft; Debug-Ausgaben kürzen auf Host + „…“.

### 4.1 MQTT

| Topic (Vorschlag) | Inhalt | retained | Anmerkung |
|---|---|---|---|
| `wanddisplay/kalender/<kennung>` | Termine einer Kalendergruppe (siehe Beispiel) | ja | gemeinsam für alle Displays; `<kennung>` = Name der Modulinstanz (a–z, 0–9, `-`) |
| `wanddisplay/kalender/<kennung>/aufgaben/<liste>` | To-do-Liste (Stufe 3) | ja | |
| `wanddisplay/<display>/cmd/kalender` | Befehl vom Display: Aufgabe abhaken, Termin anlegen (Stufe 2/3) | nein | über das bestehende Display-Topic (Basis aus Eigenschaft „Topic“); Modul Display leitet an Modul Kalender |

Die Displays abonnieren das Topic nur, wenn eine Kachel es nutzt (das Display-Modul meldet die benötigten Topics in der Konfiguration; wie bei Wetter, genauer Mechanismus zu klären in `docs/editor-schnittstelle.md`). Größenbegrenzung: ein Telegramm sollte unter ca. 8 KB bleiben (MQTT-Puffer der Firmware, zu prüfen).

**Beispiel (Termine, kompakt, Zeiten als Unix-Sekunden, Zeitzone Berlin im Feld `tz`)**

```json
{
  "v": 1,
  "stand": 1796640000,
  "tz": "Europe/Berlin",
  "kal": [
    {"id": 0, "n": "Familie", "f": "#4F8DF7"},
    {"id": 1, "n": "Müll",    "f": "#7CB342"}
  ],
  "t": [
    {"k": 0, "s": 1796662800, "e": 1796666400, "ganz": 0, "ti": "Zahnarzt Müller", "o": "Hauptstr. 5, Köln", "b": "Bitte Versichertenkarte"},
    {"k": 1, "s": 1796680000, "e": 1796766400, "ganz": 1, "ti": "Biotonne"}
  ],
  "mehr": 0
}
```

| Feld | Bedeutung |
|---|---|
| `kal[]` | Kalender mit Index `id`, Name `n`, Farbe `f` (Hex) |
| `t[]` | Termine sortiert nach Beginn; `k` = Kalender-Index, `s`/`e` Beginn/Ende (Unix, UTC), `ganz` = Ganztägig (dann `s`/`e` = 0:00 Berliner Zeit des Tages bzw. des Folgetags), `ti` Titel, `o` Ort, `b` Beschreibung |
| `mehr` | Anzahl weiterer Termine, die wegen der Obergrenze fehlen |

- Titel auf 60 Zeichen, Ort 60, Beschreibung auf 200 Zeichen kürzen (UTF-8-sicher: `mb_strimwidth`, nie mitten im Zeichen schneiden); `JSON_UNESCAPED_UNICODE`.
- Beschreibungen können HTML (`<br>`, Links) enthalten: Tags entfernen, Zeilenumbrüche erhalten.
- Firmware zeichnet Umlaute und `€` mit der vorhandenen Schrift (Glyphen-Abdeckung der LVGL-Fonts prüfen, Emoji nicht darstellbar: im Modul entfernen).
- Zeitzonenumrechnung steckt in den Unix-Zeiten; die Firmware zeigt mit der eigenen Zone (SNTP, `Europe/Berlin` mit Sommerzeit). Ganztägige Termine werden nicht in UTC „verschoben“, sonst landen sie am falschen Tag.

## 5. Kachel `kalender`

### 5.1 Größen (Raster 2–8 × 2–8, siehe 4.6/5.4 des Konzepts)

Zellen sind auf dem lcd4b (720 × 720) niedriger als auf dem lcd5 (720 × 1280). Die Regel gilt je **tatsächlicher Pixelgröße**: reicht der Platz nicht, zeigt die Kachel die kleinere Darstellung (wie 6.2).

| Größe | Darstellung | Notiz |
|---|---|---|
| 1 × 1 | Nächster Termin: Uhrzeit groß, Titel 2 Zeilen, Kalenderfarbe als Streifen; läuft gerade ein Termin: Fortschrittsbalken; nichts mehr heute: „Frei“ + nächster Termin mit Tag | Kürzel „Heute“/„Morgen“/„Mi 9.12.“ |
| 2 × 1 | **Heute / Morgen**: zwei Spalten, je 2–3 Termine mit Uhrzeit | Überlappung: „+1 jetzt“ |
| 1 × 2 / 2 × 2 | **Liste**: aktueller/nächster Termin hervorgehoben, darunter Termine nach Tag gruppiert; Rest „12 weitere“ | Standardgröße |
| 2 × 3 und größer | wie 2 × 2, mehr Zeilen, Ganztägige als Bänder oben | |
| 4 × 2 | **3-Tage-Spalten** (heute + 2 Tage) | optional |
| ab 4 × 3 (lcd5) bzw. 4 × 4 (lcd4b) | **Wochenansicht**: Tage als Spalten, Stunden als Zeilen, rote „Jetzt“-Linie, Ganztägige oben | nur auf Breite ab ca. 480 px sinnvoll; 7 Spalten × ~68 px bei 720 px, Titel nur Kürzel |
| Monat | zunächst nicht; Kandidat für die Detailkarte (Punkte je Kalender) | Stufe 3 |

- Kopfzeile der Kachel: Kalendername oder „Kalender“ + Datum; Symbol bei „veraltet“.
- Ohne Daten (noch nicht empfangen): „–“ statt Fehler.

### 5.2 Bedienung und Detailkarte

| Geste | Wirkung |
|---|---|
| Tippen auf Kachel | öffnet die Detailkarte (Vollbild-Karte wie bei Wetter) |
| Tippen auf Termin in der Liste | Detail dieses Termins |
| Halten | wie Tippen (kein eigener Zweck); später „Termin anlegen“ (Stufe 2) |

**Detailkarte**

| Teil | Inhalt |
|---|---|
| Kopf | Schließen, Titel „Kalender“, Umschalter Liste / Tag / Woche, „Heute“, vor/zurück (auf schmalem Display nur Wischen) |
| Liste „Nächste Termine“ | wie 2 × 2, aber alle Termine im Fenster, scrollbar |
| Tag | Stundenraster eines Tages, Wochenstreifen oben mit Punkten je Kalender |
| Termin-Blatt | Titel, Kalendername mit Farbpunkt, Datum, Zeit „10:00 – 11:00“ bzw. „Ganztägig“, Ort, Beschreibung (scrollbar, max. 200 Zeichen), später Knöpfe „Bearbeiten/Löschen“ (Stufe 2) |
| Kalenderfilter | Knopf zum Ein-/Ausblenden einzelner Kalender bis zum Schließen der Karte |

Die Detailkarte benötigt nur die Daten aus dem MQTT-Telegramm (Fenster der „Tage voraus“). Was darüber hinausgeht, gibt es nicht.

### 5.3 Darstellung auf beiden Displays

| | lcd5 (720 × 1280) | lcd4b (720 × 720) |
|---|---|---|
| Raster-Zelle | hoch | niedriger |
| Wochenansicht | ab 4 × 3 gut lesbar | erst ab 4 × 4 oder in der Detailkarte |
| Liste | 2 × 2 zeigt ca. 5–6 Zeilen | 2 × 2 zeigt ca. 3–4 Zeilen, sonst Umschalten auf 2 × 1-Darstellung |
| Detailkarte | Liste und Termin untereinander möglich | Liste und Termin nacheinander |

Schriftstufen sind für beide gleich (Breite 720); die Editor-Vorschau und die Firmware benutzen dieselben Größenregeln (4.6).

### 5.4 Editor-Felder (Eigenschaften der Kachel `kalender`)

| Feld | Typ / Werte | Standard |
|---|---|---|
| Quelle | Instanz „Kalender“ (Auswahl) | – |
| Kalender | Mehrfachauswahl der Kalender dieser Instanz (bis 6) | alle |
| Farben | je Kalender Farbfeld (Standard aus Google, überschreibbar) | von Google bzw. Palette |
| Tage voraus | 1 / 3 / 7 / 14 / 31 | 14 (ICS-Cache entsprechend) |
| Ganztägige zeigen | an/aus | an |
| Vorläufige zeigen | an/aus | an |
| Titel verbergen | an/aus (nur „Beschäftigt“) | aus |
| Filter | Wörter im Titel enthalten / ausschließen (kommagetrennt) | leer |
| Wochenstart | Heute / Montag | Montag |
| Stundenbereich (Woche) | automatisch (8–18 Uhr, wächst bei Bedarf) oder von/bis | automatisch |
| Beginn der Detailkarte | Liste / Tag / Woche / automatisch | automatisch |

Das Modul „Kalender“ liefert `kal[]` für die Auswahl; „Tage voraus“ und Filter werden bereits im Modul angewendet und nur einmal je Kombination gesendet (zu prüfen, ob eine gemeinsame Obermenge je Instanz reicht und die Firmware filtert – einfacher, weniger Topics).

## 6. To-do-Listen (eigene Kachel `aufgaben`)

| Größe | Darstellung |
|---|---|
| 1 × 1 | Listenname + Zahl offener Einträge |
| 2 × 1 | Name, Zahl, erste 2 Einträge zum Abhaken |
| 2 × 2 | Einträge mit Häkchen, Fälligkeit (Heute/Morgen/Wochentag/Datum, überfällig rot), „+n weitere“ |
| Karte | volle Liste, Erledigte darunter; Eintrag hinzufügen (Tastatur), Abhaken |

Quellen: Google Tasks (Stufe 2, OAuth, Scope `tasks`), Symcon-Variable/JSON (Stufe 3, ohne Google), Nextcloud-`VTODO` per CalDAV (später). Abhaken geht per Befehl `wanddisplay/<display>/cmd/kalender` ans Modul, das ändert die Quelle und sendet das Topic neu; ohne Bestätigung nach ca. 8 s springt das Häkchen zurück (wie bei Tessera). Eingabe von Text braucht die Bildschirmtastatur der Firmware (Umlaute per langem Druck); Aufwand getrennt schätzen.

## 7. Stufen, Aufwand, Risiken

Aufwand in Personentagen (grobe Schätzung, ohne Tests am Gerät mit zwei Display-Typen).

| Stufe | Inhalt | Tage |
|---|---|---|
| 1 | Modul „Kalender“ mit ICS-Quellen (mehrere, Farben, Basic-Auth optional), ICS-Parser mit Faltung, TZID, Ganztägige; RRULE/EXDATE/RECURRENCE-ID; Fenster, Filter, MQTT-Topic, Variablen, Fehlerstatus; Editor-Feldern; Tests mit Beispiel-Dateien (Google, Outlook, iCloud) | 4–6 (Parser/RRULE 2–3, Modul 1–2, Tests 1) |
| 1 | Firmware-Kachel `kalender`: Größen 1 × 1, 2 × 1, 2 × 2, Detailkarte (Liste + Termin-Blatt), beide Displays, Editor-Vorschau | 4–5 |
| 2 | Google-API: OAuth-Anmeldung, Token-Speicherung/Erneuerung, `calendarList`, Termine (`singleEvents`), Fehlerfälle (Ablauf), Anlegen von Terminen, Firmware: Eingabeblatt | 4–6 (Anmeldung 2, Termine 1, Anlegen 1–2, Fehlerbehandlung 1) |
| 2 | Wochenansicht und Tag in der Firmware | 2–3 |
| 3 | To-do (Google Tasks und/oder Symcon-Liste), Kachel `aufgaben`, Tastatur | 4–6 |
| 3 | Service-Account als Alternative, CalDAV (Nextcloud), Monatsansicht | 3–5 (je nach Auswahl) |

**Summe:** Stufe 1 ≈ 8–11 Tage (**geplant**). Stufe 2 (≈ 6–9 Tage, Google API) **entfällt** (Entscheidung „nur lesen“), Stufe 3 (≈ 7–11) nur To-do mit Symcon-Liste, ohne Google Tasks.

| Risiko | Folge | Gegenmaßnahme |
|---|---|---|
| Aktualität der geheimen Adresse unklar (Minuten bis Stunden) | neue Termine erscheinen spät | früh mit Testtermin messen; wenn zu langsam, neu über die Google API entscheiden (derzeit aus dem Plan) |
| Geheime Adresse gelangt in Log/Repo/MQTT | Fremdzugriff auf den Kalender | nur Instanz-Eigenschaft, Logs kürzen, bei Verdacht „Zurücksetzen“ in Google |
| RRULE-Sonderfälle, Sommerzeit, `RECURRENCE-ID` | falsche/doppelte Termine | Testdateien, Vergleich mit der Google-Ansicht; ggf. RRULE-Bibliothek einkopieren |
| OAuth: Refresh-Token läuft ab (Testmodus 7 Tage, 6 Monate unbenutzt) | Kalender „leer“ nach Tagen | Zustimmungsbildschirm „In Produktion“; Ablauf deutlich melden; Service-Account als Ausweg |
| Device-Flow für Kalender nicht erlaubt | Anmeldung umständlicher | Weg über Loopback-Adresse + Code kopieren (zu prüfen am echten Konto) |
| Kein Cloud-Projekt gewünscht | Stufe 2 entfällt | Stufe 1 + Symcon-eigene To-do-Liste |
| Speicher/Telegrammgröße im Display | abgeschnittene Daten | Obergrenze Termine und Textlängen, Telegramm < 8 KB (zu prüfen) |
| Umlaute/Zeichen in Schrift fehlen | Kästchen im Titel | Emoji/Unbekanntes im Modul entfernen |
| Mehrere Displays zeigen verschiedene Fenster | mehrere Topics nötig | gemeinsames Obermengen-Topic je Instanz, Firmware filtert |
| Rechenzeit der Wiederholungen im Timer | Symcon-Skript hängt | Zeitfenster klein, Obergrenzen, Abruf im eigenen Timer, nicht im Empfangsweg |
| Datenschutz (Termine im Klartext per MQTT) | nur im Heimnetz | Broker nur lokal, wie das übrige Projekt |

## 8. Empfehlung

Entschieden (7.12.): nur lesen. Daher:

1. **Nur Stufe 1: ICS-Adresse**, eigenes Modul „Kalender“, Kachel in Größen 1 × 1 bis 2 × 2 mit Detailkarte. Keine Cloud-Einrichtung nötig, läuft auch mit Outlook/iCloud/Nextcloud. Als Erstes die Aktualität am echten Konto messen.
2. **Google API: entfällt aus dem Plan** (nur Option). Käme sie später doch, dann OAuth mit `calendar.readonly`, für Anlegen `calendar.events`, für To-do `tasks`, Zustimmungsbildschirm auf „In Produktion“.
3. **Eigenes Modul** statt Abhängigkeit vom Store-Modul „iCal-Calendar“; dessen Cache optional als Quelle zulassen.
4. To-do mit **Symcon-eigener Liste** beginnen (ohne Google); Google Tasks entfällt mit der API.
5. Offen für den Nutzer: Wie viele Kalender (Familie, Müll, Feiertage) und welche geheimen iCal-Adressen?

## Quellen

- Tessera, Kalender und To-do: <https://tessera-maxgramser.on-forge.com/docs/tiles/calendar>
- Tessera, Navigation: <https://tessera-maxgramser.on-forge.com/docs/tiles/lights>
- Symcon Module Store, iCal-Calendar: <https://www.symcon.de/en/module-store/de-bumaas-ical>
- Repo/Doku iCal-Calendar: <https://github.com/bumaas/iCal-Calendar/blob/master/README.en.md>
- Symcon Module Store (Liste): <https://www.symcon.de/en/module-store/modules>
- Google, Kalender mit Programmen synchronisieren (geheime Adresse): <https://support.google.com/calendar/answer/37648>
- Google OAuth, Geräte-Flow (erlaubte Scopes): <https://developers.google.com/identity/protocols/oauth2/limited-input-device>
- Google OAuth, installierte Apps (Loopback, OOB eingestellt): <https://developers.google.com/identity/protocols/oauth2/native-app>
- Google OAuth, Ablauf von Refresh-Tokens: <https://developers.google.com/identity/protocols/oauth2#expiration>
- Google Calendar API, Kontingente: <https://developers.google.com/workspace/calendar/api/guides/quota>
- Google Tasks API, REST-Referenz: <https://developers.google.com/workspace/tasks/reference/rest>
- Hinweise zur Aktualisierung von Feeds (nicht amtlich, zu prüfen): <https://knowledge.cheqroom.com/helpcenter/how-often-does-google-update-its-calendar-feeds>
- RFC 5545 (iCalendar): <https://www.rfc-editor.org/rfc/rfc5545>
