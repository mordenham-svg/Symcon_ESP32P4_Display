# Schnittstelle Kacheln, Stufe 4: Spotify

Verbindlicher Vertrag zwischen Modul (`ESP32P4Display/module.php`), Editor (`ESP32P4Display/editor/*`) und Firmware (`firmware/main/*`). Hintergrund: [kacheln/spotify.md](kacheln/spotify.md). Grundsatz wie bisher: **Symcon rechnet, das Display zeigt.** Muster: Kamera-Kachel ([schnittstelle-kacheln-3.md](schnittstelle-kacheln-3.md) Abschnitt 5).

## 1. Typen

| Typ | Vorlage im Editor | Größe Standard | erlaubt |
|---|---|---|---|
| `spotify` | „Spotify“ | 2×2 | b ≥ 2, h ≥ 1 (2×1, 2×2, größer) |
| `spotify_fav` | „Spotify-Favorit“ | 1×1 | jede |

Vorlagen-Reihenfolge: hinter „Kamera“.

## 2. `optionen.spotify`

```json
"spotify": {"instanz": 12345, "intervall": 5, "cover": true, "favoriten": [{"uri":"spotify:playlist:…","name":"Morgen"}]}
```
- `instanz`: Instanz des Symcon-Spotify-Moduls (Modul-ID `{DCC40FC6-4447-AA1A-E3E5-B5F32DF81806}`, Präfix `SPO`). Editor-Auswahl aus `bibliothek.spotify` (Liste `{id, name}`); Standard = erste Instanz.
- `intervall`: Sekunden zwischen Abfragen während Wiedergabe (3–60, Standard 5). Bei Pause/kein Gerät fest 30 s.
- `cover`: Cover anzeigen (Standard true).
- `favoriten`: höchstens 12 Einträge für die Vollbild-Liste; leer = Assoziationen des Profils der Variable `Favorite` der Instanz verwenden.

Für `spotify_fav`: `"spotify": {"instanz": 12345, "uri": "spotify:playlist:…", "name": "Morgen"}`; Kacheltext = Name, Symbol frei (Standard `music`).

Prüfung im Modul (Warnungen statt Fehler, Format „Kachel N: …“): Instanz fehlt/kein Spotify-Modul; `spotify_fav` ohne `uri`.

## 3. Modul: Daten holen

- Bei Wiedergabe und vorhandener `spotify`-Kachel: alle `intervall` s `SPO_UpdateVariables($inst)` **nicht** verwenden (ruft mehrere Endpunkte), sondern einmal `SPO_MakeAPIRequest($inst, 'GET', '/me/player?additional_types=episode', '')` und daraus das Paket bauen. Leere Antwort/`false` → „kein aktives Gerät“. Bei Pause/kein Gerät alle 30 s. Eine Abfrage je Instanz, auch wenn mehrere Kacheln/Displays sie zeigen (Buffer-Cache ≥ 2 s).
- Zusätzlich `RegisterMessage(VM_UPDATE)` auf die Variablen `CurrentTrack`, `Action`, `Volume`, `Device` der Instanz → sofort neu abfragen (entprellt 500 ms).
- Nach jedem Befehl vom Display: sofort ausführen, Paket optimistisch senden, nach 700 ms neu abfragen.
- Timer per RequestAction-Ident `SpotifyTakt` (wie Takt5).
- Fehler 401/`invalid_grant`/Token: `err` = „Spotify neu anmelden (Symcon-Modul → Registrieren)“.

## 4. MQTT `<topic>/spotify/<id>` (Symcon → Display, retained, nur bei Änderung)

```json
{"v":1,"s":"play","t":"Titel","a":"Interpret","al":"Album","len":215,"pos":42,"ts":1765000000,
 "vol":40,"vol_ok":1,"sh":0,"rp":0,"like":1,"dev":"Küche","c":"a3f19c02",
 "dis":["prev"],"err":""}
```
| Feld | Bedeutung |
|---|---|
| `s` | `play`, `pause`, `aus` (kein aktives Gerät) |
| `t`, `a`, `al` | Titel, Interpret(en, mit „, “ verbunden), Album bzw. Show; je ≤ 80 Zeichen |
| `len`, `pos` | Länge und Position in s zum Zeitpunkt `ts` (Unixzeit); Display zählt bei `play` selbst hoch |
| `vol`, `vol_ok` | Lautstärke 0–100; `vol_ok` 0 = Gerät ohne Lautstärke (Regler aus) |
| `sh`, `rp` | Zufall 0/1; Wiederholen 0 aus, 1 Liste, 2 Titel |
| `like` | 1 = Titel in Lieblingssongs (`GET /me/library/contains?uris=…`, nur bei Titelwechsel abfragen); fehlt = unbekannt |
| `dev` | Name des aktiven Geräts |
| `c` | Cover-Hash (8 Hex aus md5 der Bild-URL), leer = kein Cover |
| `dis` | gesperrte Aktionen aus `actions.disallows` (`prev`, `next`, `seek`, `sh`, `rp`, `pause`, `play`) |
| `err` | Fehlertext, leer = ok |

Listen (gehen nur beim Öffnen des Vollbilds, nicht retained): Display sendet `aktion/<id>` = `liste`; Modul antwortet auf `<topic>/spotify/<id>/liste`:
```json
{"dev":[{"id":"abc…","n":"Küche","an":1},{"id":"def…","n":"Wohnzimmer","an":0}],
 "fav":[{"n":"Morgen"},{"n":"Jazz"}]}
```
(`id` der Geräte bleibt im Modul gecacht; Display sendet Index, nicht id.)

## 5. Befehle `aktion/<id>` (Display → Symcon), Text

| Payload | Wirkung |
|---|---|
| `play`, `pause`, `next`, `prev` | `SPO_Play/Pause/NextTrack/PreviousTrack` |
| `vol:<0-100>` | `RequestAction(Volume-Variable, n)` |
| `sh:<0/1>`, `rp:<0/1/2>` | `SPO_SetShuffle`, `SPO_SetRepeat` |
| `like:<0/1>` | `PUT`/`DELETE /me/library?uris=<track-uri>` |
| `seek:<s>` | `PUT /me/player/seek?position_ms=…` |
| `dev:<index>` | Gerät aus der zuletzt gesendeten Liste → `PUT /me/player` (`device_ids`, `play`: true) |
| `fav:<index>` | Favorit aus der Liste → `SPO_PlayURI` |
| `liste` | Listen senden (siehe 4) |
| (`spotify_fav`) `1` | `SPO_PlayURI($inst, uri)`; läuft dieselbe URI schon (`context.uri`) → `SPO_Pause` |

## 6. Cover über den WebHook

`GET /hook/p4display_<ID>?cover=<KachelIndex>&b=<B>&h=<H>&k=<Token>` – gleiches Token und gleiche Prüfungen wie Kamera. Modul nimmt die URL aus dem letzten `/me/player` (`item.album.images` bzw. `item.images`, das kleinste Bild ≥ max(b,h), sonst das größte), lädt (Timeout 5 s), skaliert mit der vorhandenen Kamera-Skalierung auf b × h, Baseline-JPEG. Nur das aktuelle Cover im Buffer halten (Spotify-Bedingungen). Kein Cover → 404.

## 7. `config` je Kachel

```json
"spotify": {"cover": "/hook/p4display_12345?cover=7&k=<token>", "port": 3777, "fav": 0}
```
- `cover` fehlt, wenn `optionen.spotify.cover` false ist.
- `spotify_fav`: `"spotify": {"fav": 1}` plus normaler `text`/`symbol`; Zustand über `wert/<id>` (`an` = 1, wenn diese URI gerade spielt), Tippen sendet `aktion/<id>` = `1`.

## 8. Firmware `ui_spotify.c/.h`

```c
void *ui_spotify_erzeugen(lv_obj_t *kachel, const cJSON *kachel_cfg);
void  ui_spotify_paket(void *h, const cJSON *paket);        /* spotify/<id> */
void  ui_spotify_liste(void *h, const cJSON *liste);        /* spotify/<id>/liste */
void  ui_spotify_freigeben(void *h);
```
- ui.c: neuer Typ `KT_SPOTIFY` als INHALT_MODUL (wie Kamera; ui.c setzt kein eigenes `tap`). `spotify_fav` läuft in ui.c wie ein Taster (`KT_TASTER`-Weg mit `aktion` = `1`, Zustand über `wert`).
- mqtt_anbindung.c: `spotify/<id>` → `ui_spotify_setzen(id, paket)`, `spotify/<id>/liste` → `ui_spotify_liste_setzen(id, liste)` (in ui.c, wie `ui_diagramm_setzen`).
- Layout nach Kachelgröße:
  - **h = 1 (2×1)**: Cover quadratisch links (Kachelhöhe), rechts Titel (eine Zeile, gekürzt), Interpret, darunter Tasten ⏮ ⏯ ⏭; dünner Fortschrittsbalken unten.
  - **h ≥ 2**: Cover oben mittig (größtmöglich quadratisch, Platz für Text/Tasten lassen), Titel, Interpret, Fortschritt, Tasten ⏮ ⏯ ⏭.
  - Kleines Spotify-Symbol (FontAwesome `spotify`, falls in `fa_symbole.h`, sonst `music`) neben dem Titel.
  - `s = aus`: Cover ausgeblendet, Text „Kein Gerät aktiv“, Taste „Gerät wählen“ öffnet Vollbild.
- **Vollbild** (Tippen auf Cover/Text, auf `lv_layer_top`, wie Kamera): großes Cover, Titel/Interpret/Album, Fortschritt (Ziehen → `seek`, wenn nicht in `dis`), Tasten ⏮ ⏯ ⏭, Zufall, Wiederholen, Herz (like), Lautstärke-Regler (sendet beim Loslassen, aus wenn `vol_ok` = 0), Gerät (Liste), Favoriten (Liste). Beim Öffnen `aktion` = `liste`. Schließen: Taste ✕ oben rechts oder 60 s ohne Berührung.
- Tasten: sofort optimistisch umschalten; kommt binnen 3 s kein passendes Paket, auf letzten Zustand zurück. Tasten in `dis` ausgegraut.
- Fortschritt: bei `play` lokal je 1 s weiterzählen (`pos + (jetzt - ts)`), nur den Balken invalidieren.
- Cover: Download/Dekodierung wie `ui_kamera.c` (HTTP-Task, Hardware-JPEG → RGB565). **Die Abruf-/Dekodier-Logik aus ui_kamera.c in eine gemeinsame Funktion auslagern** (`bild_abruf.c/.h`: Auftrag {Pfad, b, h, Rückruf}), statt sie zu kopieren. Neu laden nur bei geändertem `c`. Kein Cover → Symbol `music`.
- `err` nicht leer → Zeile in Rot statt Interpret.

## 9. Editor

- Vorlagen „Spotify“ und „Spotify-Favorit“, Symbol `music`.
- Abschnitt „Spotify“: Instanz-Auswahl (aus `laden`/`bibliothek.spotify`), Abfrage-Intervall, Cover an/aus, Favoritenliste (Name + URI, „Aus Symcon übernehmen“ = Profil-Assoziationen der `Favorite`-Variable, max. 12). Für `spotify_fav`: Instanz + Auswahl eines Favoriten.
- Vorschau: Beispieldaten (Titel, Interpret, graues Cover-Feld), mit echter Instanz `?api=vorschau` → Paket aus `/me/player`.
- Hinweis, wenn keine Spotify-Instanz existiert: „Symcon-Modul Spotify installieren und registrieren (Premium nötig).“

## 10. Testserver

`firmware/werkzeuge/editor_testserver.py`: `bibliothek.spotify` mit einer Beispielinstanz, Vorschau-Paket, `?cover=` liefert das Test-JPEG.
