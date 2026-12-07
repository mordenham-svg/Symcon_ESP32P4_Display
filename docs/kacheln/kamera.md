# Entwurf: Kamera-Kachel (`kamera`)

Planung für eine Kamera-Kachel auf allen Displaytypen (ESP32-P4-WIFI6-Touch-LCD-5, 720 × 1280, -4B, 720 × 720, und die größeren LCD-X-Displays lcd7/lcd8/lcd10, siehe [../displaytypen.md](../displaytypen.md)). Ergänzt `docs/konzept-editor.md` (Abschnitt 6 „Später/optional: Kamera“, Abschnitt 7 „Kamera live 8–15 Tage“) und hält sich an `docs/editor-schnittstelle.md` (Felder 0-basiert, unbekannte Felder werden ignoriert, `v` bleibt 1).

Kennzeichnung: **„zu prüfen“** = nicht verifiziert oder von Hardware, Firmware-Version oder Kameramodell abhängig.

Grundsatz wie bei den Energiekacheln: **Symcon holt, skaliert und schützt – das Display lädt nur fertige JPEGs und zeigt sie an.** Zugangsdaten der Kameras verlassen Symcon (bzw. den Stream-Umsetzer, siehe 4.3) nie.

---

## Entscheidung des Nutzers: RTSP

Stand 7.12.2026: Die Kameras liefern einen „normalen Stream“ per **RTSP** (vermutlich H.264; H.265 ist zu prüfen). Eine Snapshot-URL ist **nicht bekannt**. Folgen:

- **go2rtc als Brücke (Voraussetzung):** Der P4 dekodiert H.264 nur in Software (ca. 720p bei 10 fps), H.265 gar nicht, und das WLAN über den C6 ist begrenzt. RTSP geht deshalb nicht direkt ans Display, sondern an **go2rtc** im Heimnetz (Docker oder Windows-Dienst). go2rtc holt jeden Stream einmal und liefert
  - **Standbild** über die Snapshot-API (`api/frame.jpeg?src=<name>&width=…`; alternativ ffmpeg-Aufruf im Modul) – ersetzt die unbekannte Snapshot-URL (Stufe 1),
  - **Live** als MJPEG (`api/stream.mjpeg?src=<name>`, Stufe 2).
- **Konfiguration:** Die RTSP-URL (mit Benutzer und Passwort) steht **nur in go2rtc bzw. in Symcon** (Kameraliste im Modul, Quelle `go2rtc`), **nie auf dem Display** und nie in `config`. Das Display kennt nur den Symcon-Hook und den go2rtc-Namen.
- **Quelle in der Kameraliste (5.1):** Standard wird `go2rtc`; die Quellen `url` (Snapshot) und `medium` (Image Grabber) bleiben als Alternative für Kameras mit Snapshot-Adresse.
- **Stufe 3 (RTSP direkt am Display)** bleibt nicht empfohlen; für die großen Displays (lcd7/lcd8/lcd10) mit Software-H.264 ggf. später prüfen.
- **Offen:** Kameramodelle und RTSP-Adressen (Haupt-/Unterstream, Codec), ob go2rtc im Heimnetz in Ordnung ist (Annahme: ja), wo es läuft.

---

## 1. Vorbild Tessera („Cameras and pictures“, Slug `/docs/cameras`)

Die Seite steht in der Navigation unter „Tile types“, aber – anders als die übrigen Kachelseiten (`/docs/tiles/…`) – unter `/docs/cameras`. Ergänzend: `/docs/doorbell`.

| Punkt | Tessera |
|---|---|
| Quelle | Home-Assistant-Kamera oder Bild-Entität (z. B. letztes Klingelbild); gleiche Technik für Albumcover und Karten |
| Darstellung | „Name und Status“ (Symbol, Name, „Live“/„Recording“/„Tap to view“) oder „Live picture“ (Bild füllt die Kachel) |
| Bildanpassung | „Fill the tile“ (beschnitten, Standard) oder „Whole picture“ (ganz, mit schwarzen Rändern); Beschriftung: Name oder nichts |
| Aktualisierung Kachel | Live, alle 5 / 10 / 15 / 30 s. Standard: Live auf Geräten mit Live-Fähigkeit, sonst 15 s. Bild-Entitäten nur 5–30 s. Läuft **nur, solange die Seite sichtbar ist** (Karte, Einstellungen, Alarm oder Bildschirmschoner pausieren) |
| Tippen | öffnet die Kamera im Vollbild („On tap“: Automatisch / Karte); Zurück-Taste oben links. „Nur ansehen“ und „Aktion ausführen“ wie bei anderen Kacheln |
| Halten | auf der Seite nicht beschrieben (zu prüfen) |
| Vollbild | auf live-fähigen Geräten live, sonst Standbild alle 4 s |
| ESP32-P4 | bis zu **4 Live-Kacheln** gleichzeitig, je bis **10 Bilder/s**; Vollbild im Takt der Kamera, ca. 0,1 s Verzögerung, mit Ton |
| ESP32-S3 (RGB) | 1 Live-Kachel, ca. 6 Bilder/s, Vollbild bis 8 |
| Weitere Kameras | über die Live-Grenze hinaus Standbild alle 15 s; insgesamt max. 8 Live-Streams über alle Displays |
| Technik | Live über WebRTC von Home Assistant; die Tessera-App auf dem HA-Rechner dekodiert jede Kamera **einmal** und liefert an die Displays über Port 8098 (unverschlüsselt, zufällige kurzlebige Links). Das Display spricht also nie direkt mit der Kamera |
| Klingel (`/docs/doorbell`) | Automation löst Ereignis aus → P4-Display wacht aus dem Standby auf, schließt offene Karten, spielt Gong, zeigt Kamera live im Vollbild; Standby pausiert. Zeitlimit 60 s (10–600 s), spätestens nach 5 min ohne Berührung zu; unbeantwortet = „verpasstes Klingeln“ in der Kopfzeile (Standard 30 min). Tasten: Schließen, Tür (2× tippen in 5 s, nur bis 15 min nach dem Klingeln), Sprechen, Ton |

**Übernahme für uns:** Aufteilung Kachel = Standbild, Karte = live; Aktualisierung nur bei sichtbarer Seite; Darstellung „füllen/ganz“; ein zentraler Umsetzer, der die Kameras einmal abholt und für alle Displays verkleinert (bei uns Symcon bzw. go2rtc statt Tessera-App). Gegensprechen, Ton und Türöffner im Bild lassen wir weg (Türöffner geht über eine normale Taster-Kachel auf der Karte, siehe 4.2).

---

## 2. Quellen im Haushalt

### 2.1 Kameras und Türklingeln

| Quelle | Standbild (JPEG) | MJPEG | RTSP | Hinweise |
|---|---|---|---|---|
| Generische IP-Kamera | meist `/snapshot.jpg`, `/cgi-bin/snapshot.cgi` o. ä. | oft, häufig nur im Unterstream | H.264/H.265 | Auth Basic oder Digest |
| DoorBird | `/bha-api/image.cgi` | `/bha-api/video.cgi` (`multipart/x-mixed-replace`, niedrige Auflösung) | ja | Berechtigung: gültiger Benutzer mit „watch always“ **oder** Klingeln in den letzten 5 min. Klingel-Ereignis per HTTP-Aufruf aus dem Zeitplan der DoorBird (alte `notification.cgi` veraltet) |
| Reolink | `/cgi-bin/api.cgi?cmd=Snap&channel=0&rs=…&user=…&password=…` | nein (zu prüfen, modellabhängig) | H.264/H.265 | Zugangsdaten **in der URL** → nur in Symcon; bei manchen Modellen stimmt die angefragte Auflösung nicht |
| Hikvision | `/ISAPI/Streaming/channels/101/picture` (Kanal 1, Hauptstream; `102` Unterstream) | über HTTP möglich, wenn der Unterstream auf MJPEG steht (Hikvision-Anleitung, zu prüfen) | H.264/H.265 | Verhalten je Firmware unterschiedlich, Kanalliste vorher mit `GET /ISAPI/Streaming/channels` |
| UniFi Protect | `http://<kamera-ip>/snap.jpeg`, wenn „Anonymous Snapshot“ in den **lokalen** Kameraeinstellungen aktiviert ist | nein | RTSP(S) über Protect | ohne Anmeldung → nur im Kamera-VLAN/Heimnetz; Auflösung je Firmware unterschiedlich (zu prüfen) |
| 2N, TP-Link VIGI u. a. | `/api/camera/snapshot?width=…&height=…` (2N), `/snapshot` Port 8800 Digest (VIGI) | teils | ja | VIGI sperrt die IP nach 10 Fehlanmeldungen |

### 2.2 Symcon-Seite

| Baustein | Nutzen für die Kachel |
|---|---|
| **Image Grabber** (Kernmodul) | holt ein Standbild im Intervall (Basic/Digest), legt es als Medienobjekt (Bild) ab; mit In-Memory-Cache. Viele Nutzer haben das schon eingerichtet → als Quelle direkt nutzbar |
| `IPS_GetMedia($id)` | liefert u. a. `MediaType` (0 Formular, **1 Bild**, 2 Ton, **3 Stream**, 4 Chart, 5 Dokument), `MediaUpdated` (Zeitstempel), `MediaFile`, `MediaCRC` |
| `IPS_GetMediaContent($id)` | Inhalt als **Base64**; für Bild-Medien das aktuelle JPEG/PNG aus dem Speicher |
| Stream-Medien (Typ 3) | enthalten nur die Stream-URL (MJPEG/RTSP), meist mit Zugangsdaten → nur in Symcon auswerten, nie an das Display geben |
| WebHook (`/hook/<name>`, im Modul per `RegisterHook`/`ProcessHookData`) | liefert dem Display das verkleinerte JPEG; dieselbe Technik wie der Editor (Konzept Abschnitt 3) |
| PHP-GD | `imagecreatefromstring`, `imagescale`/`imagecopyresampled`, `imagejpeg` – Verkleinern und Zuschneiden auf Kachelgröße (GD in Symcon 8 vorhanden: zu prüfen) |
| Ereignisse | Klingel-Variable (DoorBird-, Reolink-, Hikvision-Modul oder eigener Hook) → Modul reagiert per `RegisterMessage` (VM_UPDATE) |

---

## 3. Fähigkeiten des ESP32-P4

### 3.1 Hardware

| Baustein | Fähigkeit | Bedeutung für uns |
|---|---|---|
| JPEG-Codec (`esp_driver_jpeg`) | DCT, Quantisierung, Huffman in Hardware; CPU parst nur den Kopf. Dekodieren laut IDF-Doku: **720 × 1280 ≈ 109 fps**, 1080 × 1920 ≈ 48 fps, 480 × 800 ≈ 253 fps (360 MHz, PSRAM 200 MHz, nur JPEG läuft). Ausgabe RGB565/RGB888 u. a. | Dekodieren ist **nicht** der Engpass. Ausgabebreite wird bei YUV420/422 auf Vielfache von 16 aufgefüllt (1080 → 1088) → Puffer mit `jpeg_alloc_decoder_mem` und Stride beachten. Codec arbeitet entweder als En- oder Decoder, nicht beides gleichzeitig. Nur Baseline-JPEG (progressive nicht): zu prüfen → Symcon liefert immer Baseline |
| H.264 | **Hardware nur Encoder** (bis 1080p > 30 fps). Dekodieren nur in Software (`esp_h264`, TinyH264-basiert): **ca. 1280 × 720 bei 10 fps** auf dem P4. H.265: kein Decoder | Live-RTSP direkt am Display ist teuer (Stufe 3) |
| PPA | Skalieren (Schritte 1/16, bilinear), Drehen 90/180/270°, Spiegeln, Mischen, Füllen; je Task ein eigener Client | Anpassen an Kachel/Karte ohne CPU. Leistung sinkt deutlich, wenn viele Teilnehmer gleichzeitig auf PSRAM zugreifen (Display-Bildspeicher liegt dort) |
| PSRAM 32 MB | genug für mehrere Vollbildpuffer | s. 3.3 |
| WLAN über ESP32-C6 (SDIO, `esp_hosted`) | gemessen (Community, Waveshare P4+C6): **ca. 30 Mbit/s TCP**, 40 Mbit/s UDP; offizielle Zahlen fehlen | Der eigentliche Engpass für Live-Bilder. Am eigenen Gerät mit dem iperf-Beispiel von `esp_hosted` messen (zu prüfen) |
| CSI-Kameraanschluss (4B) | eigene Kamera am Display (Gegensprechen) | außerhalb dieses Entwurfs |

### 3.2 Bildraten über WLAN (Schätzung)

JPEG-Größe Qualität ~75, typische Szene; Durchsatz konservativ 15–20 Mbit/s nutzbar (C6 im Alltag, Störungen, MQTT läuft parallel).

| Auflösung | JPEG je Bild | Datenrate bei 10 fps | realistische fps am Display | Bemerkung |
|---|---|---|---|---|
| 480 × 270 (Kachel 2 × 1) | 15–30 KB | 1,2–2,4 Mbit/s | 15–25 | Standbild alle 2–10 s reicht |
| 640 × 480 MJPEG | 35–60 KB | 3–5 Mbit/s | **10–20** | gut für Karte auf dem 4B |
| 720 × 405 (Vollbreite 16:9 hochkant) | 40–70 KB | 3–6 Mbit/s | **10–15** | Zielformat für die Klingel-Karte |
| 1280 × 720 MJPEG | 100–200 KB | 8–16 Mbit/s | **5–10** | lohnt nicht: Display ist nur 720 breit, PPA müsste verkleinern |

Alle Werte **zu prüfen** am Gerät. Folgerung: Nie größer anfordern als angezeigt; Symcon bzw. go2rtc verkleinert vorher.

### 3.3 Speicherbedarf (PSRAM)

| Puffer | Größe | Anzahl |
|---|---|---|
| Empfang JPEG | max. 256 KB (Grenze; größere Bilder ablehnen) | 1 je Ladevorgang (ein Lade-Task für alle Kacheln) |
| Kachel RGB565, z. B. 2 × 2 auf 5" (≈ 350 × 350) | ≈ 245 KB | 2 je sichtbarer Kamera-Kachel (Doppelpuffer) |
| Karte 720 × 405 RGB565 | ≈ 583 KB | 2 |
| Karte 720 × 1280 RGB565 (Hochkant-Vollbild, nur falls gewünscht) | ≈ 1,84 MB | 2 |
| `esp_h264` SW-Decoder 720p (nur Stufe 3) | mehrere MB (zu prüfen) | 1 |

Bei 4 Kamera-Kacheln + Karte < 5 MB – unkritisch. Puffer erst anlegen, wenn eine Kamera-Kachel auf der sichtbaren Seite liegt, beim Seitenwechsel freigeben (Fragmentierung vermeiden: feste Pools, zu prüfen).

### 3.4 Anzeige in LVGL 9.5

- **`lv_image` mit eigenem `lv_image_dsc_t`** (Farbformat `LV_COLOR_FORMAT_RGB565`, `stride` = aufgefüllte Breite × 2). Neues Bild: in den hinteren Puffer dekodieren, unter `anzeige_sperren()` den `data`-Zeiger tauschen, `lv_image_set_src()` und `lv_obj_invalidate()`. Ob LVGL bei gleichem Deskriptor den Bild-Cache benutzt und `lv_image_cache_drop()` nötig ist: zu prüfen.
- **Nicht** die LVGL-eigenen JPEG-Decoder (TJpgDec/libjpeg-turbo) verwenden – Software, langsam, eigener Cache.
- `lv_canvas` ist nicht nötig (kein Zeichnen ins Bild); Beschriftung als eigenes Label darüber.
- „Füllen“ (beschneiden) per Bildausschnitt bzw. Symcon schneidet schon passend zu; „Ganz“ = schwarze Ränder.
- Zeit für Dekodieren + Tausch außerhalb der LVGL-Sperre halten; nur der Zeigertausch braucht die Sperre (die Oberfläche hängt sonst, vgl. Diagnose in `main.c`).

### 3.5 Beispiele von Espressif/Waveshare

| Beispiel | Inhalt | Nutzen |
|---|---|---|
| `esp_video_render` / „video_render“ | spielt MJPEG (von SD-Karte) über LCD- oder **LVGL-Ausgabe** auf P4-Boards | Muster für HW-JPEG → LVGL |
| `esp_video` / „simple_video_server“ | P4 als MJPEG-**Server** (`:81/stream`) | Gegenrichtung; Format des Multipart-Streams |
| `esp_h264` | SW-Decoder/HW-Encoder | nur für Stufe 3 |
| `esp_hosted` iperf (host/cp) | Durchsatzmessung P4 ↔ C6 | vor Stufe 2 messen |
| esp-iot-solution, Waveshare-Demos mit Kamera | Kamera-Demos beziehen sich auf die **eigene CSI-Kamera** (zu prüfen) | kein fertiger HTTP-MJPEG-Client gefunden – den bauen wir selbst (`esp_http_client` + Multipart-Parser) |

---

## 4. Architektur in Stufen

```
Kamera ──(Snapshot/MJPEG/RTSP, mit Zugangsdaten)──► Symcon-Modul „Wanddisplay“ ──► WebHook /hook/wanddisplay/…
   │                                                   │  (holt, verkleinert per GD, cached)       ▲ HTTP GET (Token)
   │                                                   └── MQTT: config, kamera/zeige ──────────┐   │
   └──(RTSP)──► go2rtc (optional, Stufe 2/3) ──► MJPEG verkleinert ───────────────────────────►│   │
                                                                                       Display ┴───┘
```

### 4.1 Stufe 1 – Standbild alle n Sekunden

**Ablauf**

1. Das Modul kennt eine Kameraliste (5.1). Für jede Kamera gibt es einen Abruf: **go2rtc-Einzelbild (`frame.jpeg`, aus dem RTSP-Stream; Standard laut Entscheidung)**, Snapshot-URL mit Zugangsdaten **oder** Medienobjekt (Image Grabber) per `IPS_GetMediaContent`.
2. Das Display ruft für eine **sichtbare** Kachel im eingestellten Intervall `GET http://<symcon>:3777/hook/wanddisplay/<instanz>/kamera/<k>?b=<breite>&h=<hoehe>&modus=fuellen` ab (Token im Header, 5.3).
3. Das Modul holt das Bild (bzw. nimmt das Bild aus dem Cache, wenn jünger als `cache_s`), skaliert/beschneidet mit GD auf genau `b × h`, speichert Baseline-JPEG Qualität 70–80 und liefert es mit `Content-Type: image/jpeg`, `Content-Length`, `ETag`/`Last-Modified`.
4. Das Display dekodiert per HW-JPEG in den hinteren Puffer und tauscht.
5. Unsichtbare Seite, Karte offen, Hintergrundbeleuchtung aus → kein Abruf. Mehrere Kamera-Kacheln: Abrufe nacheinander, zeitlich versetzt.

**HTTP oder MQTT? – Abwägung**

| Kriterium | HTTP vom WebHook (Pull) | MQTT (Push, Base64 oder binär) |
|---|---|---|
| Datenmenge | binär, ~20–60 KB | Base64 +33 %; Broker verteilt an alle Abonnenten; retained Bilder blähen den Broker |
| Nur bei Bedarf | ja – Display fragt nur, wenn die Seite sichtbar ist | Symcon weiß nicht, welche Seite sichtbar ist → sendet ins Leere (oder neues Topic für „Seite sichtbar“) |
| Kachelgröße | Display schickt `b/h` mit | Modul müsste je Display/Kachel getrennt senden |
| Firmware | neuer `esp_http_client`-Abruf (klein); Puffer passt | heutiger MQTT-Puffer 96 KB und Zusammensetzen schon da, aber Base64-Dekodieren und Blockieren der Konfig-Verarbeitung |
| Symcon-Last | ein PHP-Aufruf je Bild und Display | ein Aufruf je Bild, aber an alle |
| Sicherheit | Token je Display; nur Heimnetz | Broker-Zugang reicht |

**Entscheidung (Vorschlag):** Bilder **per HTTP** vom WebHook; MQTT nur für **Steuerung** (Konfiguration, „Bild neu“-Hinweis, „zeige Kamera X“). Optional sendet das Modul bei Bild-Medien mit Ereignis (`MediaUpdated` ändert sich) ein kleines `kamera/neu` `{"k":0,"t":1733580000}` – dann lädt das Display sofort statt im Intervall (spart Leerabrufe bei 30-s-Intervallen).

**Nicht gewählt:** Symcon schiebt JPEG per POST an den Webserver des Displays (`web.c`). Das bräuchte Display-IP und Admin-Passwort in Symcon und überträgt auch bei ausgeschaltetem Bildschirm. Der vorhandene HTTP-Server bleibt für Update/Einrichtung; für die Kamera ist ein **HTTP-Client** neu.

### 4.2 Stufe 2 – Live-MJPEG in der Karte, Klingel blendet automatisch ein

**Ablauf Klingeln**

1. Klingel-Variable in Symcon ändert sich (DoorBird-Zeitplan → Symcon-Hook, Reolink/Hikvision-Modul, beliebige Bool-Variable).
2. Modul sendet an alle zugeordneten Displays `<topic>/kamera/zeige` (QoS 1, **nicht** retained):
   `{"k":0,"titel":"Haustür","dauer":60,"live":true,"ton":true}`
   Für viele Displays ein gemeinsames Topic (Konzept 5.2), z. B. `wanddisplay/alle/kamera/zeige`.
3. Firmware: Bildschirm wecken (Hintergrundbeleuchtung an, Inaktivitätszeit zurücksetzen – wie Radar/Berührung in `anzeige_task`), offene Karte schließen, **Kamera-Karte** öffnen, Standby-Zeit während der Karte aussetzen, optional Gong (Lautsprecher/Codec des Boards: zu prüfen).
4. Karte lädt sofort ein Standbild (Stufe-1-Weg, volle Kartengröße), danach Live-MJPEG (`multipart/x-mixed-replace`) über den Stream-Weg (s. u.). Ziel 720 × 405 (5") bzw. 640 × 360/720 × 405 (4B), 10–15 fps.
5. Schließen: Taste „×“, Zeitablauf `dauer` (Rückfall max. 5 min ohne Berührung) oder `<topic>/kamera/schliessen`. Erneutes Klingeln startet die Zeit neu. Optional unbeantwortet → Symbol „verpasstes Klingeln“ in der Kopfzeile.
6. Auf der Karte optional bis zu 2 Tasten (z. B. „Tür öffnen“ → `aktion/<kachel>` mit Bestätigung durch zweites Tippen, wie Tessera).

**Stream-Weg – Abwägung**

| Weg | Zugangsdaten am Display | Last | Bewertung |
|---|---|---|---|
| a) Symcon-WebHook streamt MJPEG (PHP-Schleife) | nein | blockiert je Zuschauer einen PHP-Thread über Minuten; Laufzeitgrenzen (zu prüfen) | **nicht empfohlen** |
| b) „Schnellbild“: Display ruft Stufe-1-Hook 2–4×/s ab | nein | je Bild ein PHP-Aufruf + Kamera-Snapshot (Latenz 0,2–1 s je Kamera, zu prüfen) | **Rückfall ohne Zusatzsoftware**, 2–4 fps |
| c) **go2rtc** im Heimnetz (Docker/Dienst auf dem Symcon-Rechner o. ä.): holt RTSP einmal, `api/stream.mjpeg?src=<name>` bzw. `api/frame.jpeg?src=<name>&width=…`, H.264/H.265 → MJPEG per FFmpeg (`ffmpeg:<name>#video=mjpeg`, Größe/fps einstellbar) | nein (nur go2rtc kennt sie) | Transkodieren kostet CPU auf dem Server | **empfohlen für live**; entspricht dem Tessera-Prinzip „Server dekodiert einmal“ |
| d) Display direkt an Kamera-MJPEG (z. B. DoorBird `video.cgi`) | ja | – | nur mit eigenem Nur-Ansehen-Benutzer und bewusster Ausnahme; **nicht Standard** |

Das Modul gibt dem Display bei c) nur `http://<go2rtc>:1984/api/stream.mjpeg?src=<name>` (Name, keine Zugangsdaten). go2rtc hat keine Anmeldung im LAN-Standard → nur im Heimnetz, Port nicht nach außen (5.3).

**Firmware Stufe 2:** Multipart-Parser über `esp_http_client` (Grenze aus `Content-Type`, je Teil `Content-Length` oder Suche nach `FFD8…FFD9`), ein Bild im Flug + eines in Dekodierung, ältere Bilder verwerfen (immer das neueste zeigen), nur **ein** Live-Stream je Display.

### 4.3 Stufe 3 – RTSP/H.264 direkt am Display

| Teil | Aufwand/Machbarkeit |
|---|---|
| RTSP-Client (RTSP/RTP über TCP, Interleaved) | kein offizieller IDF-RTSP-Client im Grundpaket (zu prüfen: ESP-ADF/esp-gmf-Bausteine) → selbst bauen/portieren |
| H.264-Dekodieren | nur Software `esp_h264`: ca. 720p @ 10 fps auf dem P4, beide Kerne stark belastet; Unterstream 640 × 360 eher 15–25 fps (zu prüfen) |
| H.265 | nicht möglich (kein Decoder) → viele Reolink/Hikvision-Hauptstreams fallen weg |
| Ton | AAC/G.711 zusätzlich |
| Nutzen | Bitrate 1–2 Mbit/s statt 3–6 → WLAN entlastet; aber Oberfläche wird zäh, Wärme/Strom steigen |

**Bewertung:** Machbar, aber teuer und riskant. Gleiches Ergebnis für den Nutzer liefert **go2rtc (Stufe 2c)** ohne Firmware-Aufwand. Stufe 3 nur, wenn ein Server im Haus ausgeschlossen ist. Da die Quelle RTSP ist (Entscheidung oben), ist go2rtc ohnehin vorgesehen; Stufe 3 bleibt nicht empfohlen und wird höchstens für die großen LCD-X-Displays später geprüft.

### 4.4 Bildschirm wecken bei Klingeln

- Heute weckt `anzeige_task` (main.c) bei Radar-Anwesenheit oder Berührung. Neu: dritter Auslöser „Ereignis“ (Flag aus MQTT-Handler), setzt `letzte_aktivitaet` bzw. ruft `lv_display_trigger_activity()` und hält die Helligkeit `hell_an`, solange die Kamera-Karte offen ist.
- Radar zusätzlich: Ist niemand vor dem Display, trotzdem wecken (Klingeln ist wichtiger als Strom sparen); einstellbar „nur wecken, wenn Person da“ für Schlafzimmer-Displays.
- Optional nachts (Nachtmodus, später) gedimmt einblenden.

---

## 5. Konfiguration, Sicherheit, Datenformate

### 5.1 Felder im Modul (Kameraliste, einmal je Symcon, für alle Displays)

| Feld | Typ | Beispiel | Hinweis |
|---|---|---|---|
| `name` | Text | „Haustür“ | Anzeige auf Kachel/Karte |
| `quelle` | Auswahl | `url` / `medium` / `go2rtc` | Standard `go2rtc` (RTSP-Entscheidung); die RTSP-URL steht in go2rtc, nicht im Display |
| `url` | Text | `http://192.168.1.50/bha-api/image.cgi` | nur bei `url` |
| `benutzer`, `passwort` | Text/Passwort | | bleibt in Symcon |
| `auth` | Auswahl | `keine` / `basic` / `digest` / `in_url` | Reolink: `in_url` |
| `medium` | Medienobjekt (SelectMedia) | Image-Grabber-Bild | nur bei `medium` |
| `go2rtc_url`, `go2rtc_name` | Text | `http://192.168.1.10:1984`, `haustuer` | für live (Stufe 2c) und als Standbildquelle (`frame.jpeg`) |
| `live_weg` | Auswahl | `go2rtc` / `schnellbild` / `aus` | |
| `cache_s` | Zahl | 2 | ein Abruf bedient alle Displays |
| `max_breite` | Zahl | 720 | Obergrenze der gelieferten Auflösung |
| `klingel_variable` | Variable | Bool/Ereignis | löst Stufe 2 aus |
| `klingel_displays` | Liste | alle / Auswahl | Ziel-Topics |
| `klingel_dauer` | Zahl (s) | 60 | 10–600 |
| `nur_bei_anwesenheit` | Bool | aus | Radar-Wert des Displays |

### 5.2 Felder der Kachel (Editor, je Kachel in `Kacheln`)

| Feld | Werte | Standard | Bemerkung |
|---|---|---|---|
| `typ` | `kamera` | | ältere Firmware → `anzeige` (Konzept 6) |
| `kamera` | Index in der Kameraliste | 0 | keine URL in der Kachel |
| `darstellung` | `bild` / `name` | `bild` | `name` = Symbol + Name + „Tippen zum Ansehen“ |
| `intervall` | 2, 5, 10, 15, 30, 60 s | 10 | 1 × 1: mind. 15 s empfohlen |
| `anpassung` | `fuellen` / `ganz` | `fuellen` | |
| `beschriftung` | `name` / `nichts` | `name` | |
| `tippen` | `karte` / `aktion` / `nichts` | `karte` | |
| `halten` | `karte_live` / `nichts` | `nichts` | Tessera-Halten unbekannt |
| `karte_live` | Bool | an | Karte live (Stufe 2) oder Standbild alle 2 s |

**Größen:** 1 × 1 Bild klein ohne Text (oder `name`-Darstellung); 2 × 1 Bild 16:9 mit Name unten; ab 2 × 2 Bild mit Name und Zeitstempel „vor 8 s“; Mindestgröße für `bild` 1 × 1, empfohlen 2 × 1. Der Editor zeigt in der Vorschau das aktuelle Bild über denselben Hook.

### 5.3 Sicherheit

- **Zugangsdaten nie zum Display**, nie in `config`, nie in URLs, die das Display kennt. Das Display kennt nur Symcon-Hook (und ggf. go2rtc-Namen).
- **Token je Display:** zufällig (32 Zeichen), im Modul erzeugt, per `config` übertragen (Broker im Heimnetz, mit Benutzer/Passwort); das Display sendet es als Header `X-Wanddisplay-Token`. Hook prüft Token und Kamera-Index; ungültig → 403. Token im Modul neu erzeugbar.
- Hook antwortet nur auf Adressen aus dem Heimnetz (Prüfung `$_SERVER['REMOTE_ADDR']` gegen einstellbare Netze, zu prüfen, ob Symcon-Hooks hinter dem Symcon-Connect-Fernzugang erreichbar sind → dann dort zwingend Token).
- HTTP unverschlüsselt im LAN (wie Tessera Port 8098). HTTPS am P4 ginge (mbedTLS), kostet aber Zeit je Bild – nicht in Stufe 1.
- go2rtc nur im LAN binden (`listen: "192.168.1.10:1984"`), keine Portfreigabe; optional Basic-Auth von go2rtc nutzen – dann liegt das go2rtc-Passwort doch am Display (Abwägung, zu prüfen).
- Kamera-VLAN: Symcon/go2rtc brauchen Zugriff, das Display nicht.
- Größen begrenzen: Display lehnt Antworten > 256 KB ab; Hook begrenzt `b/h` auf `max_breite`.

### 5.4 Datenformate

**`<topic>/config`, Kachel (Auszug)**

```json
{"id": 41, "seite": 0, "x": 0, "y": 2, "b": 2, "h": 1, "typ": "kamera",
 "kamera": 0, "darstellung": "bild", "intervall": 10, "anpassung": "fuellen",
 "beschriftung": "name", "tippen": "karte", "karte_live": true}
```

**`<topic>/config`, global (neu)**

```json
"kameras": {
  "hook": "http://192.168.1.10:3777/hook/wanddisplay/12345",
  "token": "q7…",
  "liste": [
    {"k": 0, "name": "Haustür", "live": "http://192.168.1.10:1984/api/stream.mjpeg?src=haustuer"},
    {"k": 1, "name": "Garten",  "live": ""}
  ]
}
```

`live` leer = Schnellbild über den Hook.

**HTTP (Display → Symcon)**

| Anfrage | Antwort |
|---|---|
| `GET {hook}/kamera/{k}?b=480&h=270&modus=fuellen` + `X-Wanddisplay-Token` | `200 image/jpeg` (Baseline, ≤ 256 KB), `Last-Modified`; `304` bei `If-Modified-Since` ohne neues Bild; `403` Token; `404` Kamera; `503` Kamera nicht erreichbar (Display zeigt letztes Bild grau + Symbol) |

**MQTT (Symcon → Display, nicht retained)**

| Topic | Nutzlast |
|---|---|
| `<topic>/kamera/zeige` | `{"k":0,"titel":"Haustür","dauer":60,"live":true,"ton":true}` |
| `<topic>/kamera/schliessen` | `{"k":0}` oder leer |
| `<topic>/kamera/neu` (optional) | `{"k":0,"t":1733580000}` |

**MQTT (Display → Symcon)**

| Topic | Nutzlast |
|---|---|
| `<topic>/kamera/status` | `{"k":0,"zustand":"offen"|"geschlossen"|"zeit"|"fehler","fps":12}` (für „verpasst“ und Diagnose) |

Firmware: Topics `kamera/#` in `mqtt_anbindung.c` beim Verbinden zusätzlich abonnieren (QoS 1).

---

## 6. Aufwand, Risiken, Empfehlung

### 6.1 Aufwand (Personentage, inkl. Test am Gerät)

| Stufe | Inhalt | Tage |
|---|---|---|
| 1 – Standbild | Firmware: `kamera.c` (HTTP-Client, HW-JPEG, Doppelpuffer, Sichtbarkeit, Versatz), Kachel in allen Größen, Karte mit Standbild; Modul: Kameraliste, Hook, GD-Skalierung, Cache, Token, Image-Grabber-Quelle; Editor: Kachel + Vorschau | **6–9** |
| 2 – Live + Klingel | Multipart-MJPEG-Client, Karte live, Klingel-Ablauf (zeige/schliessen/status), Wecken, Zeitlimit, verpasst; Modul: Klingel-Zuordnung, Schnellbild; go2rtc-Anleitung und Test mit 2–3 Kameratypen; WLAN-Messung | **6–9** |
| 3 – RTSP/H.264 am Display | RTSP-Client, `esp_h264` SW-Decoder, Lastverteilung, nur H.264 | **12–20** (hohes Risiko) |
| Summe 1 + 2 | | **12–18** (Konzept Abschnitt 7: „Kamera live 8–15“ → etwas höher) |

### 6.2 Risiken

| Risiko | Wirkung | Gegenmaßnahme |
|---|---|---|
| WLAN-Durchsatz C6/SDIO geringer als gedacht | Live < 10 fps, MQTT-Verzögerung | Auflösung ≤ 720 × 405, nur ein Stream, vorher iperf messen |
| PSRAM-Bandbreite (Bildspeicher des DSI-Displays + JPEG + PPA) | Ruckeln der Oberfläche, Bildfehler | PPA nur bei Bedarf, fertige Größe aus Symcon/go2rtc |
| JPEG-Varianten (progressiv, 4:4:4, Restart-Marker) vom HW-Decoder nicht unterstützt | Bild fehlt | Symcon/go2rtc liefern immer neu kodiertes Baseline-JPEG; Fehler → Symbol statt Absturz |
| Langsame Kamera-Snapshots (0,5–2 s), DoorBird-Berechtigung | Klingelbild verspätet | Cache, beim Klingeln sofort vorab holen; DoorBird-Benutzer mit „watch always“ |
| PHP-Threads im Symcon blockiert (viele Displays × Schnellbild) | Symcon träge | `cache_s`, go2rtc für live, Anzahl Live-Zuschauer begrenzen |
| Speicherfragmentierung bei häufigem Seitenwechsel | Abstürze nach Tagen | feste Puffer-Pools, Langzeittest |
| Sicherheit: unverschlüsseltes LAN, Token im Broker | Mitlesen im LAN | Broker-Anmeldung, Kamera-VLAN, kein Port nach außen |
| Kamera-APIs je Firmware anders (Hikvision, UniFi) | Einrichtungsaufwand | Image Grabber oder go2rtc als einheitliche Quelle |
| go2rtc fällt aus oder läuft nicht (Voraussetzung wegen RTSP) | Kamerakachel ohne Bild | Dienst/Container mit automatischem Neustart; Kachel zeigt „Kamera nicht erreichbar“ |

### 6.3 Empfehlung

0. **go2rtc einrichten** (Voraussetzung wegen RTSP): RTSP-Streams der Kameras eintragen, `frame.jpeg` und `stream.mjpeg` im Browser testen.
1. **Stufe 1 umsetzen** (Standbild per HTTP vom Symcon-Hook, Bildquelle go2rtc `frame.jpeg`, MQTT nur Steuerung). Klein, sicher, sofort nützlich.
2. **Stufe 2 mit go2rtc** als Live-Weg (MJPEG aus RTSP); „Schnellbild“ (2–4 fps über den Hook) bleibt Rückfall. Vorher WLAN-Durchsatz am echten Gerät messen.
3. **Stufe 3 nicht einplanen**; für die großen Displays (LCD-X) später ggf. prüfen, nur wenn H.264-Unterstreams vorhanden sind.
4. Reihenfolge im Konzept: nach Etappe 4 (Kachelsatz), da die Karten-/Weck-Logik aus Etappe 1 vorausgesetzt wird.

---

## Quellen

- Tessera, Cameras and pictures: https://tessera-maxgramser.on-forge.com/docs/cameras
- Tessera, Doorbell: https://tessera-maxgramser.on-forge.com/docs/doorbell
- Tessera, Navigation (Lights): https://tessera-maxgramser.on-forge.com/docs/tiles/lights
- ESP-IDF JPEG-Codec ESP32-P4 (v5.4 / v5.5.5): https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32p4/api-reference/peripherals/jpeg.html , https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/peripherals/jpeg.html
- ESP-IDF PPA: https://docs.espressif.com/projects/esp-idf/en/release-v5.4/esp32p4/api-reference/peripherals/ppa.html
- ESP-H264: https://docs.espressif.com/projects/esp-techpedia/en/latest/esp-friends/solution-introduction/multimedia/component-description/esp-h264.html , https://developer.espressif.com/blog/2025/07/esp-h264-use-tips/ , https://components.espressif.com/components/espressif/esp_h264
- esp_video_render (video_render): https://components.espressif.com/components/espressif/esp_video_render/examples/video_render
- esp_video (simple_video_server): https://components.espressif.com/components/espressif/esp_video/versions/1.0.0/examples/simple_video_server
- esp_hosted iperf: https://components.espressif.com/components/espressif/esp_hosted/examples/wifi/iperf/mcu_host ; Durchsatz P4+C6 (Community): https://github.com/espressif/esp-hosted-mcu/issues/112
- LVGL 9.5 Bilder: https://docs.lvgl.io/9.5/widgets/image.html , https://docs.lvgl.io/9.5/main-modules/images/sources.html ; Kamera-Bilder in LVGL: https://github.com/espressif/esp-video-components/issues/16
- Symcon: IPS_GetMedia https://www.symcon.de/en/service/documentation/command-reference/management-media/ips-getmedia/ , IPS_GetMediaContent https://www.symcon.de/en/service/documentation/command-reference/management-media/ips-getmediacontent/ , Image Grabber https://symcon.de/en/service/documentation/module-reference/image-grabber
- DoorBird LAN-API: https://www.doorbird.com/downloads/api_lan.pdf ; Home Assistant DoorBird: https://www.home-assistant.io/integrations/doorbird
- Reolink JPEG-URL: https://support.reolink.com/hc/en-us/articles/360007011233
- Hikvision MJPEG/HTTP: https://www.hikvision.com/content/dam/hikvision/en/support/download/how-to/ipc/How%20to%20Get%20IPC%20MJPEG%20Stream%20via%20HTTP%20Commands.pdf
- UniFi Anonymous Snapshot (Community): https://lazyadmin.nl/home-network/unifi-protect-timelapse/
- TP-Link VIGI Snapshot: https://www.tp-link.com/de/support/faq/4908/ ; 2N Snapshot-API: https://wiki.2n.com/hip/hapi/latest/en/5-prehled-funkci-http-api/5-8-api-camera/5-8-2-api-camera-snapshot
- go2rtc MJPEG: https://go2rtc.org/internal/mjpeg/ , https://github.com/AlexxIT/go2rtc
