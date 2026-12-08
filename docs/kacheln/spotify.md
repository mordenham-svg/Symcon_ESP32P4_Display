# Kachel `spotify` – Machbarkeit und Entwurf

Stand: Dezember 2026. Ergänzt [medien-sonos-spotify.md](medien-sonos-spotify.md) (dort: Sonos, allgemeine Medien-Kachel). Aussagen ohne Quelle sind als „zu prüfen“ markiert.

## 1. Ergebnis in Kürze

**Machbar, ohne eigene Spotify-App.** Grundlage ist das offizielle Symcon-Modul „Spotify“ (`de.symcon.spotify`, Präfix `SPO`, GitHub `symcon/SymconSpotify`, zuletzt gepflegt Juli 2026). Es meldet sich über Symcons OAuth-Dienst an (`oauth.ipmagic.de/authorize/spotify`), der Nutzer braucht also **keine eigene Developer-App** – wichtig, weil Spotify seit Februar 2026 eigene Apps auf 5 Nutzer begrenzt und Premium beim App-Besitzer verlangt.

Voraussetzungen beim Nutzer:
- **Spotify Premium** (Steuerbefehle play/pause/next/volume/transfer gehen laut Spotify nur mit Premium).
- Symcon-Spotify-Modul installiert und verbunden.

Grenzen:
- **Kein Push**: Spotify hat keine Webhooks. Änderungen aus der Handy-App kommen nur per Abfrage an (Vorschlag: 5 s während Wiedergabe, 30–60 s bei Pause).
- Das Symcon-Modul fragt standardmäßig nur **alle 60 s** ab (`UpdateInterval`). Unser Modul löst `SPO_UpdateVariables` selbst schneller aus, solange eine Spotify-Kachel existiert.
- Refresh-Token von Spotify laufen seit Juli 2026 **nach 6 Monaten** ab → dann im Symcon-Modul neu „Registrieren“. Unser Modul zeigt dafür eine Warnung im Editor/Display.
- Ob Symcons Spotify-App im „Business“-Tier läuft (sonst gelten Kontingente für alle Symcon-Nutzer gemeinsam): **zu prüfen** (Symcon-Support).
- Spotify-Design-Vorgaben: Cover nicht beschneiden, nichts darüberlegen, Spotify-Logo/-Icon neben Metadaten zeigen.

## 2. Was das Symcon-Spotify-Modul liefert

| Ident | Typ | Nutzung durch uns |
|---|---|---|
| `CurrentTrack`, `CurrentArtist`, `CurrentAlbum` | String | Titel, Interpret, Album |
| `CurrentDuration`, `CurrentPosition` | String „m:ss“ | Länge/Position |
| `CurrentProgress` | Float, schaltbar | Fortschritt; Antippen = Springen (optional) |
| `Action` | Integer (0 Zurück, 2 Play, 3 Pause, 4 Vor) | Tasten |
| `Volume` | Integer, schaltbar | Lautstärke (Fehler bei Geräten ohne Lautstärke) |
| `Device` | String (device_id), Profil `Spotify.Devices` | Geräteliste + Umschalten (Transfer) |
| `Favorite` | String (URI), Profil `Spotify.Favorites.<ID>` | Favoritenliste + Starten |
| `Shuffle`, `Repeat` | Bool / Integer | Zufall/Wiederholen |
| Medienobjekt `Cover` | Bild (Base64-JPEG) | Cover-Quelle |

Funktionen: `SPO_Play/Pause/NextTrack/PreviousTrack`, `SPO_PlayURI($id, $uri)`, `SPO_SetShuffle`, `SPO_SetRepeat`, `SPO_UpdateVariables`, `SPO_MakeAPIRequest($id, $methode, $pfad, $body)` (roh, z. B. `GET /me/player` für Cover-URL, `actions.disallows`, `PUT /me/library` für „Gefällt mir“). Lautstärke/Gerät per `RequestAction` auf die Variable.

Änderungen kommen per `VM_UPDATE` auf diese Variablen ereignisgesteuert in unser Modul (wie bei den anderen Kacheln).

## 3. Cover

- Quelle: Medienobjekt `Cover` des Spotify-Moduls (oder `item.album.images[]` aus `GET /me/player`; Spotify liefert 640/300/64 px, Baseline-JPEG).
- Weg aufs Display wie bei der Kamera-Kachel: Hook `?cover=<kachel>&b&h&k=<token>`, GD verkleinert auf Kachelgröße (Vielfaches von 16), Baseline-JPEG; Display dekodiert per Hardware (`ui_kamera.c`-Pipeline wiederverwenden).
- MQTT-Zustand enthält nur einen **Cover-Hash**; das Display lädt nur bei Änderung.
- Nur das aktuelle Cover zwischenspeichern (Spotify-Bedingungen: keine dauerhafte Ablage).

## 4. Kachel-Entwurf

| Größe | Inhalt |
|---|---|
| 2×1 | Cover klein links, Titel + Interpret, Tasten ⏮ ⏯ ⏭, dünner Fortschrittsbalken, Spotify-Icon |
| 2×2 | Cover oben, Titel/Interpret, Tasten, Fortschritt, Lautstärke −/+ |
| Vollbild (Tippen auf Cover/Text) | großes Cover, Titel/Interpret/Album, Tasten, Lautstärkeregler, Zufall/Wiederholen, „Gefällt mir“, Gerätewahl, Favoriten/Playlists |
| Favorit 1×1 | Name/Symbol einer Playlist; Tippen = abspielen |

Bedienung: Tasten mit sofortigem Feedback (optimistisch), Rückfall nach 3 s ohne Bestätigung; Regler sendet beim Loslassen; ausgegraute Tasten aus `actions.disallows`; „Kein aktives Gerät“ → Hinweis + Gerätewahl.

MQTT (Vorschlag, Topic `spotify/<id>`): `{"s":"playing","t":"…","a":"…","al":"…","v":40,"len":215,"pos":42,"c":"a3f19c02","sh":0,"rp":0,"dev":"Küche","like":1,"err":""}`; Befehle über `aktion/<id>`: `play`, `pause`, `next`, `prev`, `vol`, `dev`, `fav`, `shuffle`, `repeat`, `like`.

Editor: Spotify-Instanz wählen, Darstellung (Größe), Favoriten aus Profil übernehmen, Abfrage-Intervall, Cover an/aus.

## 5. Alternativen (nicht empfohlen als Hauptweg)

| Weg | Bewertung |
|---|---|
| Eigene Spotify-Developer-App | geht, aber Premium beim Besitzer, max. 5 Nutzer, eigener OAuth-Aufwand – unnötig, da Symcon-Modul vorhanden |
| Spotify über Sonos (Sonos-Modul `CoverURL`, `Title`, `Artist`) | gut, wenn ohnehin über Sonos gehört wird; siehe medien-sonos-spotify.md |
| Spotify Soloist (offiziell, Aug. 2026) / go-librespot | lokale WebSocket-API mit Events, aber nur für das eine Gerät, auf dem es läuft (z. B. Raspberry Pi); Soloist-Builds laufen 90 Tage – nur als Sonderfall |

## 6. Aufwand (Schätzung)

| Teil | Tage |
|---|---|
| Modul: Adapter Spotify (Zustand, Befehle, schnellere Abfrage, Fehler/Token-Warnung) | 2–3 |
| Modul: Cover-Hook (Kamera-Code wiederverwenden) | 1 |
| Editor: Kacheltyp, Felder, Vorschau | 1–2 |
| Firmware: Kachel 2×1/2×2, Vollbild mit Regler/Listen, Cover | 3–4 |
| Test mit echtem Konto | 1 |
| **Summe** | **ca. 8–11** |

## Quellen

- https://github.com/symcon/SymconSpotify/blob/master/Spotify/module.php
- https://www.symcon.de/en/service/documentation/module-reference/spotify
- https://developer.spotify.com/blog/2026-02-06-update-on-developer-access-and-platform-security
- https://developer.spotify.com/documentation/web-api/concepts/access-tiers
- https://developer.spotify.com/blog/2026-06-18-refresh-token-expiration
- https://developer.spotify.com/blog/2026-07-23-web-api-quota-updates
- https://developer.spotify.com/documentation/web-api/reference/get-information-about-the-users-current-playback
- https://developer.spotify.com/documentation/design
- https://developer.spotify.com/terms
- https://developer.spotify.com/blog/2026-08-13-introducing-spotify-soloist
