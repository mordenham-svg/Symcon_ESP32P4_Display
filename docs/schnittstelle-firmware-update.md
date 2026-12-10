# Schnittstelle Firmware-Update aus Symcon (Etappe 8, Teil 1)

Verbindlicher Vertrag zwischen Display-Modul (`ESP32P4Display/module.php`, `form.json`), Editor (`ESP32P4Display/editor/`), Testserver (`firmware/werkzeuge/editor_testserver.py`) und Firmware (`firmware/main/`). Stand 8.12.2026.

**Grundidee:** Symcon *drückt* die Firmware nicht per HTTP auf das Display (dafür bräuchte Symcon IP und Web-Passwort jedes Displays), sondern sagt dem Display per MQTT „hol dir Version X“. Das Display lädt die `.bin` selbst über den WebHook des Moduls (gleicher Weg und gleiches Token wie Kamerabild/Spotify-Cover), prüft sie und startet neu. Der bestehende Rückfallschutz (Rollback) bleibt. Die Update-Webseite am Display (`POST /update`) bleibt unverändert erhalten.

## 1. Firmware-Ablage in Symcon

- Ein gemeinsamer Ordner für alle Instanzen: `IPS_GetKernelDir() . 'wanddisplay-firmware' . DIRECTORY_SEPARATOR` (wird bei Bedarf angelegt).
- Je Board **eine** Datei, Name = Projektname + `.bin`:

  | `modell` (aus `hallo`) | Projektname / Datei |
  |---|---|
  | `lcd5` | `wanddisplay.bin` |
  | `lcd4b` | `wanddisplay-4b.bin` |
  | `lcd7` | `wanddisplay-7.bin` |
  | `lcd8` | `wanddisplay-8.bin` |
  | `lcd10` | `wanddisplay-10.bin` |

- Dateien kommen über den Editor (Upload, Abschnitt 4) oder werden von Hand in den Ordner kopiert (die Build-Ausgabe heißt bereits so: `build/wanddisplay.bin` usw.).
- **Kopf der .bin lesen (PHP):** App-Beschreibung ab Byte 32 (24 Byte Image-Kopf + 8 Byte Segment-Kopf):
  - Byte 0 muss `0xE9` sein; ab 32: `uint32 magic` = `0xABCD5432` (little endian, `unpack('V')`).
  - `version` = 32 Byte ab Offset 48, `project_name` = 32 Byte ab 80, `time` = 16 Byte ab 112, `date` = 16 Byte ab 128, `idf_ver` = 32 Byte ab 144 (jeweils bis zum ersten `\0`).
  - Gültig nur, wenn Magic stimmt, Projektname in der Tabelle steht und Größe zwischen 64 KB und 8 MB liegt.
- Zusätzlich speichert das Modul nichts in Eigenschaften (keine Megabytes in IPS-Properties). SHA-256 der Datei wird beim Senden mit `hash_file('sha256', …)` berechnet.

## 2. MQTT

Basis-Topic wie bisher `<topic>` (Eigenschaft `Topic`, z. B. `wanddisplay/display1`).

### 2.1 Symcon → Display: `<topic>/update` (QoS 0, **nicht** retained)

Hinweis (Test 10.12.): Mit QoS 1 aus dem Symcon-Modul kam der Auftrag nicht beim Display an, daher QoS 0 wie alle anderen Nachrichten. Das Modul merkt sich den Auftrag als `angefordert`; meldet das Display binnen 30 s kein `start`, gilt das Update als fehlgeschlagen („Das Display hat nicht auf den Auftrag geantwortet“).

```json
{"pfad":"/hook/p4display_12345?firmware=1&k=<token>","port":3777,
 "version":"1.4.0-12-gabc","groesse":2561184,"sha256":"<64 hex klein>","erzwingen":false}
```

- `pfad` + `port`: Das Display baut die URL **selbst** als `http://<MQTT-Server aus der Einrichtung>:<port><pfad>` (wie `bild_basis_url`). Ein fremder Host kann so nicht untergeschoben werden. `pfad` muss mit `/hook/` beginnen, sonst Fehler.
- `version`: erwartete Version (Text aus dem .bin-Kopf). Ist sie gleich der laufenden Version und `erzwingen` false → Display meldet `fertig` mit Text „Version läuft bereits“, kein Download.
- `groesse`: erwartete Bytes (Content-Length muss passen). `sha256`: Prüfsumme der ganzen Datei; das Display rechnet beim Laden mit (mbedTLS) und bricht bei Abweichung ab (`esp_ota_abort`, alte Firmware bleibt).
- Läuft schon ein Update (MQTT oder Webseite), wird der Auftrag mit `fehler` „Update läuft bereits“ abgelehnt.

### 2.2 Display → Symcon: `<topic>/update/status` (QoS 0, nicht retained)

```json
{"zustand":"laedt","prozent":40,"text":"Firmware wird geladen …"}
```

- `zustand`: `start` | `laedt` | `fertig` | `fehler`. `prozent` 0–100 (bei `laedt` höchstens alle 10 % senden). `text` deutsch, kurz.
- `fertig` wird **vor** dem Neustart gesendet (Text „Update erfolgreich, Neustart …“), danach ca. 1,5 s warten, dann `esp_restart()`.
- Nach dem Neustart meldet das Display wie immer `hallo` mit der neuen `version` – daran erkennt das Modul den Erfolg endgültig.
- Fehlertexte (Beispiele): „Update läuft bereits“, „Download fehlgeschlagen (HTTP 403)“, „Größe passt nicht“, „Firmware gehört zu <Display>“ (Projektname-Prüfung wie Webseite, `board_projekt_display`), „Prüfsumme falsch“, „Schreiben in den Flash fehlgeschlagen“, „Keine Update-Partition“.

## 2.3 Stückweiser Download (Ergänzung 10.12.)

Der Auftrag enthält zusätzlich `"teil":131072`. Das Display holt die Datei dann in Stücken: `<pfad>&ab=<start>&n=<laenge>` (jeweils höchstens `teil` Byte, letzter Rest kürzer), jedes Stück als eigener HTTP-Abruf, die Prüfsumme über alles. Grund: Eine 2,5-MB-Antwort des Symcon-WebHooks kam im Test nicht an (nur 62 Byte), Antworten in Kamerabild-Größe schon. Fehlt `teil` (ältere Module), lädt das Display die ganze Datei in einem Abruf. Das Modul begrenzt `n` auf 256 KB.

## 3. WebHook `?firmware=1&k=<token>`

- Gleicher Schutz wie `?kamera=`/`?cover=`: nur Heimnetz, Token `k` = `kameraToken()` ersetzt das Editor-Passwort.
- Liefert die Datei passend zum **gemeldeten** Modell dieser Instanz (aus `hallo`; ersatzweise Eigenschaft `Displaytyp`) mit `Content-Type: application/octet-stream` und `Content-Length`. Fehlt die Datei → 404.
- Ausgabe mit `echo file_get_contents(…)` wie beim Kamerabild, **ohne** eigenen `Content-Length`-Kopf (setzt der Symcon-WebHook selbst). Test 10.12.: `readfile()` mit eigenem `Content-Length` lieferte die Länge, aber keinen Inhalt.

## 4. Modul `ESP32P4Display`

### 4.1 Neue öffentliche Funktionen (Präfix `P4D_`)

- `P4D_FirmwareAktualisieren(int $id, bool $erzwingen): bool` – prüft Online-Status, gemeldetes Modell, passende Datei; sendet 2.1. Rückgabe false + `echo`-Meldung (für den Konsolen-Knopf) bei Problem: „Display offline“, „Keine Firmware für lcd5 im Ordner …“, „Version x läuft bereits“ (wenn nicht erzwingen).
- `P4D_FirmwareAlleAktualisieren(int $id): string` – nimmt **alle** Instanzen dieses Moduls (`IPS_GetInstanceListByModuleID('{43E31D45-9BEB-4475-A6C4-9B0094E01AA6}')`), die online sind und für die eine **andere** Version im Ordner liegt, in eine Warteschlange und arbeitet sie **nacheinander** ab. Rückgabe: Text „n Displays in der Warteschlange“.
- `P4D_FirmwareZustand(int $id): string` – JSON `{"modell":"lcd5","version":"…","verfuegbar":"…","zustand":"…","prozent":0,"text":"…","zeit":<unix>}` für Warteschlange und Editor.

### 4.2 Warteschlange

- Liegt in einem Attribut der Instanz, auf der `FirmwareAlleAktualisieren` aufgerufen wurde; Timer `FirmwareTakt` (10 s, nur aktiv solange die Schlange nicht leer ist).
- Je Takt: Ist das aktuelle Display fertig (gemeldete `version` == Zielversion), mit `fehler` gemeldet, oder seit Start > 6 min ohne Erfolg (Zeitüberschreitung) → Ergebnis im Log (`LogMessage`, KL_MESSAGE bzw. KL_WARNING) und nächstes Display starten. Am Ende Zusammenfassung im Log („Firmware-Update: 3 erfolgreich, 1 Fehler (Küche: Prüfsumme falsch)“).
- Nie zwei Displays gleichzeitig.

### 4.3 Status in der Instanz

- Neue Variable `FirmwareUpdate` (String, Name „Firmware-Update“, Position 3): letzter Text aus 2.2 bzw. „Version x installiert“ nach erfolgreichem `hallo`.
- `update/status` wird im bestehenden MQTT-Empfang ausgewertet (Topic-Rest `update/status`), Zustand im Attribut gemerkt.

### 4.4 Konsolen-Formular (`form.json` / `GetConfigurationForm`)

Neuer Abschnitt (ExpansionPanel) „Firmware“:
- Label: „Installiert: <version> (<modell>) · Im Ordner: <version oder ‚keine Datei‘>“
- Label mit dem Ordnerpfad.
- Knöpfe „Firmware aktualisieren“ (`P4D_FirmwareAktualisieren($id, false)`), „Erneut installieren“ (`…, true`), „Alle Displays aktualisieren“ (`P4D_FirmwareAlleAktualisieren`).

### 4.5 Editor-API (WebHook, mit Editor-Anmeldung wie die übrigen `?api=`)

- `GET ?api=firmware` → `{"ordner":"…","dateien":[{"datei":"wanddisplay.bin","modell":"lcd5","version":"…","datum":"Dec  8 2026","zeit":"…","groesse":2561184}],"displays":[{"id":12345,"name":"Flur","modell":"lcd5","version":"…","online":true,"zustand":"…","prozent":0,"text":"…"}]}` (`displays` = alle Instanzen dieses Moduls).
- `POST ?api=firmware_hochladen` – Rohdaten der .bin im Body (kein multipart). Prüfen wie Abschnitt 1, sonst 400 mit deutschem Text. Gespeichert unter dem Namen aus dem Projektnamen (alte Datei wird ersetzt; erst in Temp-Datei schreiben, dann `rename`). Antwort `{"ok":true,"datei":"…","modell":"…","version":"…"}`.
- `POST ?api=firmware_starten` mit JSON `{"id":12345,"erzwingen":false}` bzw. `{"alle":true}` → ruft 4.1 auf, Antwort `{"ok":bool,"text":"…"}`.

## 5. Editor

- In der Werkzeugleiste ein Knopf „Firmware“ → Dialog im Konsolen-Stil:
  - Datei wählen (`.bin`) → Upload mit Fortschrittsbalken (XMLHttpRequest, `upload.onprogress`) an `firmware_hochladen`.
  - Tabelle Dateien (Modell, Version, Datum, Größe).
  - Tabelle Displays (Name, Modell, installiert, verfügbar, Zustand/Prozent) mit Knopf „Aktualisieren“ je Zeile (nur wenn Version abweicht; sonst „Erneut“) und oben „Alle aktualisieren“.
  - Während der Dialog offen ist: alle 3 s `?api=firmware` neu laden.
- Testserver: `?api=firmware*` nachbilden (Dateien in einem Temp-Ordner, zwei Beispiel-Displays, simulierter Fortschritt), damit der Dialog ohne Symcon testbar ist.

## 6. Firmware

- `mqtt_anbindung.c`: `<topic>/update` abonnieren (QoS 1), Nutzlast an neues Modul `fw_update.c/.h` weitergeben; Funktion zum Senden von `update/status` bereitstellen.
- `fw_update.c`: eigener Task (Stack ≥ 8 KB), `esp_http_client` (Timeout 15 s, Puffer 4–8 KB), Ablauf wie `web.c`-Handler: Kopf prüfen (Magic, Projektname = laufender Projektname, sonst Fehlertext mit `board_projekt_display`), `esp_ota_begin/write/end`, SHA-256 mitrechnen (`mbedtls_sha256`), Größe prüfen, `esp_ota_set_boot_partition`, Status senden, Neustart.
- Gemeinsame Sperre mit `web.c` (z. B. `bool update_belegen(void)` / `update_freigeben(void)` in `fw_update.h`, atomar), damit Webseite und MQTT nicht gleichzeitig flashen.
- Fortschritt auch am Display als Meldung (`ui_meldung` unter `anzeige_sperren`, wie `web.c`), Display dabei wach halten.
- Version in `hallo` bleibt wie heute (`esp_app_get_description()->version`).
- Rückfallschutz unverändert (`web_ota_pruefen`/`web_ota_bestaetigen`).
