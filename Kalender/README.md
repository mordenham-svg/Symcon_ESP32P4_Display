# Modul „Kalender“ (iCal)

Liest einen Kalender über seine geheime iCal-Adresse (z. B. Google „Privatadresse im iCal-Format“),
löst Wiederholungen auf und stellt die Termine für die Kachel `kalender` des Wanddisplays bereit
(Schnittstelle: [docs/schnittstelle-kacheln-2.md](../docs/schnittstelle-kacheln-2.md), Abschnitte 4.5 und 6;
Hintergrund: [docs/kacheln/kalender.md](../docs/kacheln/kalender.md)). Nur lesen, keine Bibliotheken.

## Einrichtung

1. Instanz „Kalender (iCal)“ anlegen (Präfix `KAL`, eine Instanz je Kalender).
2. **iCal-Adresse** eintragen (Passwortfeld; `webcal://` wird als `https://` abgerufen).
   Die Adresse ist wie ein Passwort: sie erscheint nie im Debug, in Meldungen, Variablen oder per MQTT.
3. **Kalenderfarbe** (optional, „transparent“ = keine → `f: -1`), **Abruf alle** (Minuten, Standard 15, mindestens 5),
   **Termine im Voraus** (Tage, Standard 31).
4. Im Display-Modul in der Kachel `kalender` unter `optionen.kalender.instanz` diese Instanz wählen.

## Variablen und Funktionen

| Ident | Typ | Inhalt |
|---|---|---|
| `NaechsterTermin` | String | z. B. „Heute, 14:00 – Zahnarzt“, „Morgen – Müllabfuhr“, „Jetzt – Besprechung“, „keine Termine“ |
| `LetzteAktualisierung` | Integer (`~UnixTimestamp`) | Zeit des letzten **erfolgreichen** Abrufs; wird bei jedem erfolgreichen Abruf gesetzt (auch ohne Änderung). Das Display-Modul beobachtet sie (`VM_UPDATE`) und sendet dann `<topic>/kalender/<id>`. |

- `KAL_Termine(int $InstanzID, int $Tage, int $Max): string` – JSON-Liste `[{"s","e","g","ti","o","f"}]` (Format 4.5):
  alle Termine, die jetzt laufen oder vor „heute 00:00 + `$Tage` Tage“ beginnen; laufende zuerst, sonst nach Beginn sortiert;
  höchstens `$Max`. `s`/`e` Unix-Zeit, `g` ganztägig, `ti`/`o` Titel/Ort (Emoji und Steuerzeichen entfernt,
  höchstens 47 Bytes UTF-8, ohne zerschnittene Zeichen), `f` = Kalenderfarbe oder -1.
  **Ganztägige Termine:** `s` = 00:00 Europe/Berlin des ersten Tages, `e` = 00:00 des Tages **nach** dem letzten Tag (exklusiv).
- `KAL_Abrufen(int $InstanzID): bool` – sofort abrufen (auch Timer und Knopf „Jetzt abrufen“).
- `KAL_TestAuswerten(int $InstanzID, string $Inhalt, string $Ab, int $Tage): string` – Parser-Test mit festem Zeitraum
  (ab `$Ab` = `JJJJ-MM-TT` 00:00 Europe/Berlin, `$Tage` Tage), eine Zeile je Vorkommen.

Status: 102 aktiv, 104 keine Adresse, 201 Abruf fehlgeschlagen (Netzwerk, Zeitüberschreitung 10 s, HTTP-Fehler),
202 Antwort ist kein iCal-Kalender. Bei Fehlern bleiben die zuletzt gelesenen Termine erhalten.

## Unterstützter Umfang (RFC 5545)

- Zeilenfaltung, Escapes `\\ \; \, \n`, Parameter in Anführungszeichen, Komponenten `VEVENT` (Eigenschaften in `VALARM` werden ignoriert).
- `DTSTART`/`DTEND`: UTC (`…Z`), `TZID=…` (IANA-Namen, gängige Windows-Namen wie „W. Europe Standard Time“, Pfadformen
  wie `/…/Europe/Berlin`; unbekannt → Europe/Berlin), „floating“ = Europe/Berlin, `VALUE=DATE` = ganztägig (`DTEND` exklusiv).
  Fehlt `DTEND`: `DURATION`, sonst ganztägig 1 Tag bzw. Dauer 0.
- `RRULE` `FREQ=DAILY/WEEKLY/MONTHLY/YEARLY` mit `INTERVAL`, `COUNT`, `UNTIL`, `BYDAY` (auch `1MO`, `-1FR`), `BYMONTHDAY`
  (auch negativ), `BYMONTH`, `BYSETPOS`, `WKST`. Wiederholungen werden in der Zeitzone des Termins gerechnet
  (gleiche Ortszeit über die Sommerzeitumstellung). `DTSTART` zählt immer als erstes Vorkommen, auch für `COUNT`.
- `EXDATE` (mehrere Zeilen, Listen, mit Zeit oder als Datum), `RECURRENCE-ID` ersetzt das jeweilige Vorkommen,
  `STATUS:CANCELLED` blendet aus (auch einzelne Vorkommen).
- Nicht unterstützt: `RDATE`, `FREQ=HOURLY/MINUTELY/SECONDLY` (dann nur erstes Vorkommen), `RANGE=THISANDFUTURE`,
  eigene `VTIMEZONE`-Regeln (es zählt der Zonenname).

## Test mit `test/beispiel.ics`

In einer Symcon-Skriptkonsole (Pfad anpassen):

```php
echo KAL_TestAuswerten(12345, file_get_contents('/pfad/Kalender/test/beispiel.ics'), '2026-12-01', 151);
```

Erwartete Ausgabe (Zeiten Europe/Berlin; geprüft mit einer Python-Nachbildung des Parsers):

```
Sa 28.11.2026 00:00 – Do 03.12.2026 00:00 ganztägig | T21 Ragt in den Zeitraum
Di 01.12.2026 19:00 – Di 01.12.2026 20:30 | T06 Kurs Di+Do COUNT 6 mit EXDATE
Mi 02.12.2026 06:30 – Mi 02.12.2026 06:45 | T24 Täglich alle 3 Tage seit 2019
Mi 02.12.2026 18:00 – Mi 02.12.2026 19:30 | T16 Training
Do 03.12.2026 19:00 – Do 03.12.2026 20:30 | T06 Kurs Di+Do COUNT 6 mit EXDATE
Sa 05.12.2026 06:30 – Sa 05.12.2026 06:45 | T24 Täglich alle 3 Tage seit 2019
Mo 07.12.2026 10:00 – Mo 07.12.2026 11:00 | T09 Erster Montag alle 2 Monate
Di 08.12.2026 06:30 – Di 08.12.2026 06:45 | T24 Täglich alle 3 Tage seit 2019
Di 08.12.2026 14:00 – Di 08.12.2026 15:00 | T01 Zahnarzt mit einem sehr langen Titel, der | Praxis Dr. M., Hauptstr. 1; 2. OG Hinterhaus
Di 08.12.2026 19:00 – Di 08.12.2026 20:30 | T06 Kurs Di+Do COUNT 6 mit EXDATE
Mi 09.12.2026 10:00 – Mi 09.12.2026 11:00 | T02 UTC-Termin
Do 10.12.2026 18:00 – Do 10.12.2026 18:00 | T03 Floating ohne Ende
Do 10.12.2026 19:00 – Do 10.12.2026 20:30 | T16 Training (verschoben)
Fr 11.12.2026 00:00 – Sa 12.12.2026 00:00 ganztägig | T04 Ganztägig ein Tag
Fr 11.12.2026 06:30 – Fr 11.12.2026 06:45 | T24 Täglich alle 3 Tage seit 2019
Mo 14.12.2026 08:30 – Mo 14.12.2026 09:00 | T23 Outlook-Zeitzone
Di 15.12.2026 19:00 – Di 15.12.2026 20:30 | T06 Kurs Di+Do COUNT 6 mit EXDATE
Do 17.12.2026 19:00 – Do 17.12.2026 20:30 | T06 Kurs Di+Do COUNT 6 mit EXDATE
Fr 18.12.2026 17:00 – Fr 18.12.2026 22:00 | T18 Weihnachtsfeier | Büro
Di 22.12.2026 00:00 – So 27.12.2026 00:00 ganztägig | T05 Urlaub mehrtägig
Mi 23.12.2026 18:00 – Mi 23.12.2026 19:30 | T16 Training
Fr 25.12.2026 16:00 – Fr 25.12.2026 17:00 | T08 Letzter Freitag im Monat
Do 31.12.2026 00:00 – Fr 01.01.2027 00:00 ganztägig | T11 Monatsletzter ganztägig
Do 31.12.2026 12:00 – Do 31.12.2026 12:30 | T10 Monatlich am 31.
Do 31.12.2026 17:00 – Do 31.12.2026 17:30 | T22 Letzter Werktag (BYSETPOS)
Mo 04.01.2027 00:00 – Di 05.01.2027 00:00 ganztägig | T19 Täglich mit EXDATE-Liste
Mi 06.01.2027 00:00 – Do 07.01.2027 00:00 ganztägig | T19 Täglich mit EXDATE-Liste
Fr 08.01.2027 00:00 – Sa 09.01.2027 00:00 ganztägig | T19 Täglich mit EXDATE-Liste
Fr 15.01.2027 00:00 – Sa 16.01.2027 00:00 ganztägig | T12 Geburtstag seit 1980
Fr 29.01.2027 16:00 – Fr 29.01.2027 17:00 | T08 Letzter Freitag im Monat
Fr 29.01.2027 17:00 – Fr 29.01.2027 17:30 | T22 Letzter Werktag (BYSETPOS)
So 31.01.2027 00:00 – Mo 01.02.2027 00:00 ganztägig | T11 Monatsletzter ganztägig
So 31.01.2027 12:00 – So 31.01.2027 12:30 | T10 Monatlich am 31.
Mo 01.02.2027 10:00 – Mo 01.02.2027 11:00 | T09 Erster Montag alle 2 Monate
Fr 26.02.2027 16:00 – Fr 26.02.2027 17:00 | T08 Letzter Freitag im Monat
Fr 26.02.2027 17:00 – Fr 26.02.2027 17:30 | T22 Letzter Werktag (BYSETPOS)
So 28.02.2027 00:00 – Mo 01.03.2027 00:00 ganztägig | T11 Monatsletzter ganztägig
Fr 12.03.2027 14:00 – Fr 12.03.2027 14:30 | T15 New York täglich 8 Uhr
Sa 13.03.2027 14:00 – Sa 13.03.2027 14:30 | T15 New York täglich 8 Uhr
So 14.03.2027 13:00 – So 14.03.2027 13:30 | T15 New York täglich 8 Uhr
Mo 15.03.2027 07:30 – Mo 15.03.2027 08:00 | T07 Montag über Sommerzeit UNTIL
Mo 15.03.2027 13:00 – Mo 15.03.2027 13:30 | T15 New York täglich 8 Uhr
Di 16.03.2027 13:00 – Di 16.03.2027 13:30 | T15 New York täglich 8 Uhr
Mo 22.03.2027 07:30 – Mo 22.03.2027 08:00 | T07 Montag über Sommerzeit UNTIL
Fr 26.03.2027 16:00 – Fr 26.03.2027 17:00 | T08 Letzter Freitag im Monat
So 28.03.2027 00:00 – Mo 29.03.2027 00:00 ganztägig | T14 Uhren umstellen
Mo 29.03.2027 07:30 – Mo 29.03.2027 08:00 | T07 Montag über Sommerzeit UNTIL
Mi 31.03.2027 00:00 – Do 01.04.2027 00:00 ganztägig | T11 Monatsletzter ganztägig
Mi 31.03.2027 12:00 – Mi 31.03.2027 12:30 | T10 Monatlich am 31.
Mi 31.03.2027 17:00 – Mi 31.03.2027 17:30 | T22 Letzter Werktag (BYSETPOS)
Mo 05.04.2027 07:30 – Mo 05.04.2027 08:00 | T07 Montag über Sommerzeit UNTIL
Mo 05.04.2027 10:00 – Mo 05.04.2027 11:00 | T09 Erster Montag alle 2 Monate
Mo 12.04.2027 07:30 – Mo 12.04.2027 08:00 | T07 Montag über Sommerzeit UNTIL
Fr 30.04.2027 00:00 – Sa 01.05.2027 00:00 ganztägig | T11 Monatsletzter ganztägig
Fr 30.04.2027 16:00 – Fr 30.04.2027 17:00 | T08 Letzter Freitag im Monat
Fr 30.04.2027 17:00 – Fr 30.04.2027 17:30 | T22 Letzter Werktag (BYSETPOS)
```

Worauf es ankommt:

| Fall | Erwartung |
|---|---|
| T01 | Gefaltete Zeile zusammengesetzt, Titel auf 47 Bytes gekürzt (vor „über“), Escapes `\,` `\;` `\n` aufgelöst, `SUMMARY` im `VALARM` ignoriert |
| T02 / T03 / T23 | UTC 09:00Z → 10:00; floating 18:00 = Berlin, ohne Ende Dauer 0; Windows-Zonenname → Europe/Berlin |
| T04 / T05 / T21 | ganztägig, `DTEND` exklusiv (T05 = 22.–26.12.); T21 beginnt vor dem Zeitraum und ragt hinein |
| T06 | COUNT=6 zählt `DTSTART` und das per `EXDATE` gestrichene 10.12. mit → 5 Vorkommen, Dauer aus `DURATION` |
| T07 | gleiche Ortszeit 07:30 vor und nach der Umstellung (28.3.), `UNTIL` 05:30Z = 12.4. 07:30 MESZ eingeschlossen |
| T08 / T09 / T22 | `-1FR`, `INTERVAL=2;BYDAY=1MO` (7.12., 1.2., 5.4.), letzter Werktag per `BYSETPOS=-1` |
| T10 / T11 | `BYMONTHDAY=31` nur in Monaten mit 31 Tagen; `BYMONTHDAY=-1` = Monatsletzter (28.2.) |
| T12 / T13 / T14 | jährlich seit 1980; 29.2. erscheint 2027 nicht; `BYMONTH=3;BYDAY=-1SU` = 28.3.2027 |
| T15 | 08:00 New York: 14:00 bis 13.3., ab 14.3. (US-Sommerzeit, Europa noch Winterzeit) 13:00; COUNT=5 |
| T16 | Vorkommen 9.12. durch `RECURRENCE-ID` auf 10.12. 19:00 verschoben, 16.12. (`RECURRENCE-ID` in UTC) abgesagt |
| T17 / T20 | abgesagt bzw. vergangen: fehlen |
| T18 | Emoji in Titel und Ort entfernt |
| T19 | `EXDATE;VALUE=DATE` mit Liste (5. und 7.1. fehlen) |
| T24 | `INTERVAL=3` seit 2019 (Perioden vor dem Zeitraum werden übersprungen), `UNTIL` 12.12. → letztes 11.12. |
