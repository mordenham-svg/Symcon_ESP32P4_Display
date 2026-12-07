# Kachel `medien` mit Sonos und Spotify (Planung)

Stand: Dezember 2026. Vertiefung zu Abschnitt 1 („Medien“) in [info-und-medien.md](info-und-medien.md). Einordnung ins Gesamtkonzept: [../konzept-editor.md](../konzept-editor.md). Aussagen sind mit Quelle belegt oder als „zu prüfen“ markiert; die Aufwände sind Schätzungen (Tage für einen Entwickler, inkl. Test auf dem Display).

## 1. Symcon-Module: Sonos und Spotify

### 1.1 Sonos (Modul von Thorsten Kugelberg, Module Store `de.kugelberg.sonos`)

Das Modul besteht aus Discovery, Splitter (zentrale Konfiguration, Gruppierung) und Player (je Lautsprecher). Laut Store-Seite braucht es Symcon 6.4 oder neuer, also passt es zu Symcon 8. Ob das Modul beim Nutzer installiert ist, ist offen (Frage 1).

| Thema | Stand laut README | Folge für die Kachel |
|---|---|---|
| Aktualisierung | Kein Event-Abo, sondern Timer: `SNS_updateStatus` je Player standardmäßig alle 5 s (einstellbar), Gruppierung im Splitter alle 120 s | Titelwechsel bis zu 5 s verzögert; Display muss damit leben, Modul sollte bei Variablenänderung (`MessageSink`) senden, nicht selbst pollen |
| Status | Variable „Status“: 0 Zurück, 1 Stop, 2 Wiedergabe, 3 Pause, 4 Vor, -1 Übergang | Abbildung auf `playing`, `paused`, `stopped`, `idle`; 0/4/-1 als „Übergang“ ignorieren |
| Titel/Interpret/Album | Nur mit Option „Detaillierte Informationen“: Variablen Titel, Künstler, Album, Titellänge, Position, „Titel URL“ (Cover-URL), Content Stream. „gerade läuft“ immer (bei Radio Stream-Inhalt) | Option im Editor-Hinweis: muss am Player eingeschaltet sein |
| Lautstärke, Mute | Variablen „Lautstärke“ (0–100), „Mute“; `SNS_SetVolume`, `SNS_ChangeVolume`, `SNS_SetMute` | direkt nutzbar |
| Gruppen | Variablen „Teil der Gruppe“ (Koordinator-ID), „Gruppenlautstärke“; `SNS_SetGroup($id, $koordinatorId)`, `0` = verlassen; Befehle an Gruppenmitglieder gehen an den Koordinator | Gruppenwahl in der Vollkarte machbar |
| Transport | `SNS_Play`, `SNS_Pause`, `SNS_Stop`, `SNS_Next`, `SNS_Previous`, `SNS_SetPlayMode` (Zufall/Wiederholen) | direkt nutzbar |
| Favoriten/Playlists | `SNS_SetPlaylist($id, $name)` sucht gespeicherte, importierte und dann **Sonos-Favoriten** (laut README inkl. Spotify-Playlists und Radiosender); `SNS_UpdatePlaylists` füllt das Profil `SONOS.Playlist`; Radio über `SNS_SetRadio` (im Splitter gepflegte Sender) | Favoritenliste = Namen aus `SONOS.Playlist` bzw. frei im Editor eingetragen |
| Quelle | `SNS_SetAnalogInput`, `SNS_SetSpdifInput`, `SNS_SetHdmiInput` | nur Vollkarte, optional |
| Cover | Medienobjekt „Cover“ wird aus „Titel URL“ gefüllt (Changelog 2.3: „cover determination“ korrigiert); gilt nur für Titel, nicht für Streams | Cover-URL-Variable bzw. Medienobjekt als Quelle; Verhalten bei Radio zu prüfen |

Zu prüfen: Ident-Namen der Variablen (das README nennt nur deutsche Anzeigenamen), ob „Titel URL“ eine absolute URL (`http://<player>:1400/getaa?...`) oder relativ liefert, Verhalten bei Gruppenmitgliedern („gerade läuft“ wird laut README vom Koordinator gespiegelt), Modulversion (Store-Seite nennt 2.12, Changelog endet bei 2.3).

### 1.2 Spotify (Symcon-eigenes Modul `de.symcon.spotify`, Web API)

| Thema | Stand laut Dokumentation | Folge |
|---|---|---|
| Voraussetzung | Spotify **Premium** nötig; Verknüpfung über „Registrieren“ (OAuth) | Frage 2 an den Nutzer |
| Variablen | „Current Song“, „Current Artist“, „Current Album“ (String), „Current Cover“ (**HTMLBox**, kein URL-String), „Action“ (Integer: Play/Pause/Zurück/Weiter), „Device“ (Integer, Profil `Spotify.Devices`), „Favorite“ (Integer, Profil `Spotify.Favorites.<ID>`), „Repeat“, „Random Play“ | Cover-URL ist nicht als Variable vorhanden; Weg zu prüfen (siehe 2.2). Keine Lautstärke-Variable dokumentiert |
| Funktionen | `SPO_Play`, `SPO_Pause`, `SPO_NextTrack`, `SPO_PreviousTrack`, `SPO_PlayURI`, `SPO_SetShuffle`, `SPO_SetRepeat`, `SPO_MakeAPIRequest`, `SPO_ResetToken` | Playlist starten per `SPO_PlayURI`; Lautstärke und aktuelles Cover über `SPO_MakeAPIRequest` (Parameter zu prüfen) |
| Aktualisierung | Einstellung „Refresh interval“ für Gerät, Play/Pause, Shuffle, Repeat; Standardwert nicht dokumentiert | Polling gegen die Web API, grob; Rate-Limits der Spotify API beachten (zu prüfen) |
| Favoriten | Im Modul eigene Favoritenliste (Playlists/Alben/Künstler/Titel aus Suche), Auswahl spielt auf dem gewählten Gerät | als Quelle der Favoriten-Kachel nutzbar |
| Cover-Größe | Einstellungen „Cover: Maximum width/height“ | betrifft nur die HTMLBox |

### 1.3 Spotify auf Sonos abspielen

| Weg | Wie | Bewertung |
|---|---|---|
| A. Sonos-Favorit | Spotify-Playlist/Album in der Sonos-App als Favorit speichern, dann `SNS_SetPlaylist($id, "Name")` | **Empfehlung**: nur Sonos-Modul nötig, kein Spotify-Token, Metadaten und Cover kommen vom Sonos-Player; funktioniert nach README mit Spotify-Playlists unter den Favoriten (praktisch zu prüfen, auch mit Free-Konto) |
| B. Spotify Connect | Sonos-Lautsprecher erscheint als Gerät in Spotify; Spotify-Modul: Gerät wählen, `SPO_PlayURI` | Braucht Premium und OAuth; ob die Sonos-Player in `Spotify.Devices` erscheinen, ist **zu prüfen** (hängt von Spotify-Connect-Sichtbarkeit im Netz ab). Nützlich für beliebige URIs und die eigene Playlist-Suche |
| C. Spotify-URI über Sonos-Modul | `SNS_SetTransportURI` mit Sonos-eigener URI-Syntax für Spotify | Technisch möglich, aber Dienstkennung/Konto-Parameter sind Sonos-intern; **nicht empfohlen** |

Wichtige Regel für die Kachel: **Sonos bleibt die Anzeige- und Steuerquelle** (Titel, Status, Lautstärke, Gruppen), weil dort jede Quelle (Spotify, Radio, Linie) einheitlich ankommt. Das Spotify-Modul liefert nur zusätzliche Playlists/Suche und läuft über Weg B; bei Wiedergabe auf Sonos muss die Kachel nicht beide Instanzen mischen.

## 2. Cover

### 2.1 Woher kommt das Bild

| Quelle | Adresse | Format | Bemerkung |
|---|---|---|---|
| Sonos | `http://<player>:1400/getaa?s=1&u=...` (aus UPnP-Metadaten `albumArtURI`, relativ zum Player) | meist JPEG, auch PNG, Größe uneinheitlich | Nur im LAN erreichbar, ohne TLS. Bei Streams oft ein Senderlogo oder nichts |
| Sonos mit Streamingdienst | teils direkte HTTPS-URL zum Dienst-CDN statt `getaa` | JPEG | Modul muss beide Fälle (relativ, absolut) behandeln |
| Spotify | `https://i.scdn.co/image/...` aus `album.images[]` der Web API | JPEG, in drei Größen (640, 300, 64 typisch; laut API-Doku „widest first“, Beispiel 300×300) | Zugriff auf Web API nötig (`user-read-currently-playing`) |

### 2.2 Weg aufs Display

1. Symcon-Modul liest die Cover-URL (Sonos: Variable „Titel URL“, ggf. relativ zu `http://<IP des Players>:1400` ergänzen; Spotify: per `SPO_MakeAPIRequest` oder aus dem HTML der Box, zu prüfen).
2. Modul lädt das Bild (HTTP/HTTPS-Client im Modul, kurze Timeouts, Größenlimit z. B. 2 MB).
3. Verkleinern per GD (`imagecreatefromstring`, `imagecopyresampled`) auf Kachelgröße und als **Baseline-JPEG** (`imageinterlace($img, false)`, Qualität ca. 80) neu kodieren. PNG, WebP und progressive JPEG werden so vermieden. GD in der Symcon-Installation vorhanden: zu prüfen.
4. Ablage im Medienobjekt oder Datei; Ausgabe über einen **WebHook** `/hook/esp32p4display/cover/<Anzeige>/<Kachel>`; Antwort mit `Content-Type: image/jpeg`, `ETag`.
5. MQTT-Nachricht der Kachel enthält `cover` = kurzer Hash (z. B. 8 Zeichen aus MD5 der Quell-URL). Ändert sich der Hash, lädt das Display das Bild per HTTP; gleicher Hash: nichts tun. Beim Start lädt das Display bei Bedarf einmal nach.

Größen: 1×1 gar kein Cover, 2×2 auf 5-Zoll-Display etwa 240×240, Vollkarte bis 320×320 (an die tatsächliche Kachelgröße in Pixeln anpassen, im Modul aus dem Layout berechnen). Ein Bild je Größe reicht, ein Cover je Kachel.

### 2.3 JPEG-Dekodierung auf dem ESP32-P4

- Hardware-JPEG-Codec (ESP-IDF `esp_driver_jpeg`) ist laut Espressif-Doku „based on the JPEG baseline standard“; Progressive wird nicht erwähnt, also als nicht unterstützt behandeln.
- Ausgabe nach RGB565 oder RGB888 möglich; bei YUV420/422 kann die Ausgabe auf 16 Pixel aufgerundet sein, Puffer mit `jpeg_alloc_decoder_mem()` anlegen. Quellgrößen als Vielfaches von 16 wählen (z. B. 240, 320), dann entfällt das Problem.
- Als Rückfall Softwaredekoder (TJpgDec/libjpeg-turbo in LVGL), ebenfalls nur baseline-tauglich im Normalfall.
- Speicher: 320×320×2 Byte = 200 kB im PSRAM je Cover; höchstens 2 halten (aktuelles + vorheriges für Überblendung).
- Decodezeit auf dem Gerät: **zu messen** (Schätzung: Hardware einige ms, Software einige zehn ms).

## 3. Kachel `medien`

### 3.1 Größen

| Größe | Inhalt | Bedienung |
|---|---|---|
| 1×1 | Symbol (Lautsprecher/Play/Pause), Name des Raums, Zustand | Tippen: Play/Pause; Halten: Detailkarte |
| 2×1 | Titel (eine Zeile, laufende Schrift oder Kürzung), darunter Interpret; Tasten Zurück / Play-Pause / Weiter | Tasten direkt; Tippen auf Textbereich: Detailkarte |
| 2×2 | Cover (links oder oben), Titel, Interpret, Tasten, dünne Fortschrittslinie | wie 2×1 |
| Vollkarte (Seite) | Cover, Titel/Interpret/Album, Tasten, Lautstärke (−, Regler, +, Mute), Raum-/Gruppenwahl, Favoriten/Playlists, Fortschritt | Regler sendet erst beim Loslassen |
| Favorit-Kachel (1×1 oder 2×1) | Symbol/Name einer Playlist | Tippen: starten; erneut Tippen: Pause |

Auf 5-Zoll-Displays: 1×1, 2×1, 2×2 und Vollkarte; keine große Cover-Kachel (wie in info-und-medien.md).

### 3.2 Bedienung

| Geste | Wirkung |
|---|---|
| Tippen auf Taste | Befehl, sofort optisches Feedback |
| Tippen auf Kachel (nicht Taste) | je Einstellung: Detailkarte (Standard), nur Anzeige, Play/Pause |
| Halten | Detailkarte; in der Vollkarte auf „−“: Stumm (wie Tessera) |
| Lautstärkeregler | sendet beim Loslassen; −/+ in Schritten von 5 mit Wiederholung beim Halten |
| Gruppenwahl | Liste der Sonos-Player (Haken = in meiner Gruppe), Antippen = beitreten/verlassen |

### 3.3 Editor-Felder

| Feld | Typ | Pflicht | Hinweis |
|---|---|---|---|
| Name, Symbol | Text, Auswahl | nein | Standard: Name der Player-Instanz |
| Sonos-Instanz | Instanzauswahl (Modul-GUID Sonos Player) | ja (oder Spotify) | Prüfung: Option „Detaillierte Informationen“ aktiv, sonst Warnung |
| Spotify-Instanz | Instanzauswahl (Modul-GUID Spotify) | nein | nur für Playlist-Suche/Start per Spotify Connect |
| Favoritenliste | Liste (Anzeigename, Typ: Sonos-Favorit/Radio/Spotify-URI, Wert, Symbol) | nein | Vorschlag aus `SONOS.Playlist` per Knopf „Importieren“; maximal 16 |
| Darstellung | Auswahl: Name und Status / Titel / Cover | ja | begrenzt durch Kachelgröße |
| Tippen-Aktion | Auswahl | nein | Detailkarte / Play-Pause / nur anzeigen |
| Lautstärkeschritt | Zahl | nein | Standard 5 |
| Max. Lautstärke | Zahl 0–100 | nein | Schutz vor Überlautstärke (Modul begrenzt, nicht das Display) |
| Gruppenwahl anbieten | Ja/Nein | nein | Liste der Sonos-Instanzen aus dem Splitter |
| Cover | Ja/Nein | nein | aus: spart Netz und Speicher |

### 3.4 MQTT-Datenformat (Vorschlag)

Zustand (retained, ein Topic je Kachel), Modul → Display, nur bei Änderung:

```json
{"s":"playing","t":"Titel","a":"Interpret","al":"Album","v":23,"m":0,"c":"a3f19c02","len":215,"pos":42,"g":["Wohnzimmer","Küche"],"src":"sonos"}
```

| Feld | Bedeutung |
|---|---|
| `s` | `playing`, `paused`, `stopped`, `idle`, `off` |
| `t`, `a`, `al` | Titel, Interpret, Album (auf 64 Zeichen gekürzt, Radio: Sender/Stream) |
| `v`, `m` | Lautstärke 0–100, Mute 0/1 |
| `c` | Cover-Hash (leer = kein Cover) |
| `len`, `pos` | Dauer und Position in Sekunden; `pos` nur bei Titelwechsel und Wiedergabestart, Display zählt selbst hoch |
| `g` | Gruppenmitglieder (nur Vollkarte) |

Befehl, Display → Modul: `{"cmd":"playpause"}`, `next`, `prev`, `vol` (Wert), `mute`, `fav` (Index), `group` (Raum-ID, an/aus), `seek` (optional).

Listen (Favoriten, Räume) werden einmalig bei Konfiguration gesendet, nicht mit jedem Zustand.

### 3.5 Drosselung und Rückmeldung

- Modul: Zustandsnachricht zusammenfassen (Entprellung 300–500 ms, da Sonos Titel, Album und Status einzeln aktualisiert), Fortschritt nicht periodisch senden, Cover-Hash nur bei echter URL-Änderung.
- Lautstärke: Display sendet erst beim Loslassen; das Modul ignoriert Rückmeldungen für etwa 2 s nach dem Senden, damit der Regler nicht zurückspringt.
- Rückmeldung bei Tastendruck: Display zeigt sofort „Wird gesendet“ (Taste hervorgehoben, Play-Symbol optimistisch gewechselt); die Bestätigung kommt über den neuen Zustand. Bleibt die Bestätigung nach ca. 3 s aus, setzt das Display auf den letzten Zustand zurück und zeigt kurz „Keine Antwort“. Fehler des Moduls (Player nicht erreichbar) als `"err":"..."` im Zustand.
- Wegen des 5-s-Polling von Sonos: Nach einem Befehl im Modul `SNS_updateStatus` einmal direkt aufrufen (zu prüfen, ob erlaubt/nötig) oder Zustand optimistisch vorziehen.

## 4. Architektur und Empfehlung

| Option | Vorteile | Nachteile |
|---|---|---|
| A. Hilfsklasse im ESP32P4Display-Modul (Adapter `MediaAdapterSonos`, `MediaAdapterSpotify` hinter einer Schnittstelle) | Kachelkonfiguration und MQTT an einem Ort, kein zusätzliches Objekt, ein WebHook | Modul wächst; Cover-Cache gehört je Anzeige, mehrere Displays mit demselben Player laden doppelt |
| B. Eigenes Modul „Medien“, das Sonos/Spotify abstrahiert | wiederverwendbar (auch Tablet/WebFront), Cover-Cache einmal, testbar | Zweites Modul, Instanz je Player, mehr Konfigurationsaufwand für den Nutzer |

**Empfehlung:** Zunächst A, mit sauberer Schnittstelle (`getState()`, `command()`, `getCoverSource()`, `listFavorites()`) und Cover-Cache in einer gemeinsamen Klasse mit Ablage nach Quell-URL-Hash (so laden mehrere Displays nicht doppelt). Wird später ein weiterer Player (HEOS, Kodi) oder die Nutzung außerhalb der Displays gewünscht, lässt sich die Klasse unverändert in ein Modul B verschieben. Gründe: Nutzer hat zwei Anbieter, das Datenformat ist ohnehin kachelspezifisch, und kein Zusatzobjekt in Symcon nötig. Sonos zuerst, Spotify als zweite Stufe.

## 5. Aufwand, Risiken, offene Fragen

### 5.1 Aufwand (Tage)

| Teil | Ohne Cover | Mit Cover |
|---|---|---|
| Hilfsklasse/Adapter Sonos (Zustand, Befehle, Entprellung) | 2–3 | 2–3 |
| Adapter Spotify (Playlist-Start, Gerätewahl, Cover-URL über API) | 2 | 2–3 |
| Cover-Dienst Modul (Laden, GD, WebHook, Cache, Hash) | – | 2–3 |
| Editor (Felder, Favoritenimport, Warnungen) | 2 | 2–3 |
| Firmware: Tasten, Regler, Detailkarte, Listen | 4–5 | 4–5 |
| Firmware: Cover-Pipeline (HTTP, JPEG, Anzeige, Fehler) | – | 2–3 |
| Test mit Sonos/Spotify, Gruppen, Fehlerfälle | 2 | 3 |
| **Summe** | **ca. 12–14** | **ca. 17–22** |

Nur Sonos, ohne Spotify-Adapter und ohne Cover: ca. 9–11 Tage. Die Werte in info-und-medien.md (Firmware 3–4 bzw. 6–8) sind darin enthalten.

### 5.2 Risiken

| Risiko | Wirkung | Gegenmaßnahme |
|---|---|---|
| Sonos-Modul-Idents und „Titel URL“-Format unbekannt | Anpassungen im Adapter | Testinstallation prüfen, Idents im Editor per Namen suchen statt fest |
| 5-s-Polling Sonos | verzögerte Anzeige | optimistische Anzeige, Direktabruf nach Befehl |
| Spotify-Modul hat keine Cover-URL und keine Lautstärke | mehr Eigenbau über `SPO_MakeAPIRequest` | Spotify nur Zusatz, Sonos als Hauptquelle |
| Spotify-API-Limits/Token | Aussetzer | niedriges Polling, Fehler anzeigen |
| GD fehlt oder JPEG progressive vom Dienst | kein Cover | Fallback ohne Cover; Neukodierung immer als Baseline |
| Cover-URL aus Streaming/Radio leer oder Logo | falsches/fehlendes Bild | Platzhalter-Symbol |
| Hardware-JPEG-Decoder: Ausrichtung, Treiberdetails | Fehler bei Größen | Vielfache von 16, Softwaredekoder als Rückfall |
| Mehrere Displays zeigen denselben Player | doppelte Last | gemeinsamer Cover-Cache |
| Gruppen: Befehle an Mitglied statt Koordinator | falsche Anzeige | Adapter immer auf Koordinator auflösen |

### 5.3 Offene Fragen an den Nutzer

1. Welches Sonos-Modul ist installiert (Kugelberg aus dem Module Store, Version)? Ist am Player „Detaillierte Informationen“ aktiv und vorhanden: „Titel URL“, Medienobjekt „Cover“?
2. Spotify Premium vorhanden? Wird Spotify über die Sonos-App/Sonos-Favoriten oder per Spotify Connect gehört? Ist das Symcon-Spotify-Modul bereits eingerichtet?
3. Wie viele Sonos-Räume/Gruppen, und soll das Display Räume gruppieren dürfen oder nur die Lautstärke ändern?
4. Welche Favoriten sollen an die Wand (Anzahl, Radio, Playlists)?
5. Cover gewünscht (zweite Stufe) oder reichen Titel und Tasten? Wie groß ist die Kachel auf dem 5-Zoll-Display?
6. Soll zusätzlich eine maximale Lautstärke gelten (z. B. nachts)?
7. Ist die PHP-Erweiterung GD in der Symcon-Installation vorhanden (Prüfung: `function_exists('imagejpeg')` in einem Skript)?

## Quellen

- https://symcon.de/en/module-store/de-kugelberg-sonos
- https://github.com/tkugelberg/Sonos/blob/master/README.md
- https://www.symcon.de/en/service/documentation/module-reference/spotify/
- https://symcon.de/en/module-store/de-symcon-spotify
- https://www.symcon.de/en/service/documentation/module-reference/spotify/spo-playuri
- https://symcon.de/en/service/documentation/module-reference/spotify/spo-makeapirequest
- https://developer.spotify.com/documentation/web-api/reference/get-the-users-currently-playing-track
- https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/api-reference/peripherals/jpeg.html

Hinweis: Die Cover-Größen von Spotify (640/300/64), die `getaa`-URL-Form bei Sonos, die GD-Details und die Dekodierzeiten stammen aus eigenem Wissen und sind nicht in den Quellen bestätigt; vor Umsetzung am echten Setup prüfen.
