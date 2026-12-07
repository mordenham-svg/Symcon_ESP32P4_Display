# Displaytypen

Übersicht aller Boards, die die Firmware unterstützen soll. Stand der Recherche: 7.12.2026. Ergänzt Abschnitt 5.4 in [konzept-editor.md](konzept-editor.md). Alles mit „zu prüfen“ ist nicht gesichert (Quelle nur als Bild, nur aus Quellcode abgeleitet oder noch nicht am Gerät getestet).

**Wichtigste Korrektur zu 5.4:** Das 7"-Modell der LCD-X-Familie ist **720 × 1280 hochkant** (nicht 1024 × 600), alle drei Größen sind hochkant-native Panels. 1024 × 600 gehört zum *anderen* Board „ESP32-P4-WIFI6-Touch-LCD-7B" (BSP `..._7b`), das wir nicht verwenden.

## 1. Übersicht

| Kennung | Modell | Zoll | Auflösung nativ | Genutzte Ausrichtung(en) | Treiber | Touch | BSP-Komponente | Radar-Pins (RX / TX / OUT) | Besonderheiten |
|---|---|---|---|---|---|---|---|---|---|
| `lcd5` | ESP32-P4-WIFI6-Touch-LCD-5 | 5 | 720 × 1280 hochkant | hoch | HX8394 | wie heute (BSP) | `waveshare/esp32_p4_wifi6_touch_lcd_5` (1.0.5) | GPIO21 / GPIO22 / GPIO24 (40-Pin) | vorhanden, eigenes Gehäuse |
| `lcd4b` | ESP32-P4-WIFI6-Touch-LCD-4B | 4 | 720 × 720 quadratisch | quadratisch | ST7703 | GT911 | `waveshare/esp32_p4_wifi6_touch_lcd_4b` (3.0.2) | GPIO3 / GPIO2 / GPIO4 (Leiste P3) | 86er-Unterputzdose; GPIO20/22 mit C6 geteilt |
| `lcd7` | ESP32-P4-WIFI6-Touch-LCD-7 (SKU 30738) | 7 | 720 × 1280 hochkant | hoch oder quer (Empfehlung quer) | ILI9881C | GT911 (0x5D/0x14) | `waveshare/esp32_p4_wifi6_touch_lcd_x` (2.0.4), Kconfig „7-inch“ | GPIO21 / GPIO22 / **nicht GPIO24** → z. B. GPIO5 (zu prüfen) | Panel gleich breit wie lcd5 |
| `lcd8` | ESP32-P4-WIFI6-Touch-LCD-8 (SKU 33673) | 8 | 800 × 1280 hochkant | hoch oder quer (Empfehlung quer) | JD9365 | GT911 (0x5D/0x14) | `waveshare/esp32_p4_wifi6_touch_lcd_x` (2.0.4), Kconfig „8-inch“ | wie lcd7 | Breite 800 > 720 |
| `lcd10` | ESP32-P4-WIFI6-Touch-LCD-10.1 (SKU 33672) | 10,1 | 800 × 1280 hochkant | hoch oder quer (Empfehlung quer) | JD9365 | GT911 (0x5D/0x14) | `waveshare/esp32_p4_wifi6_touch_lcd_x` (2.0.4), Kconfig „10.1-inch“ (Standard) | wie lcd7 | Breite 800 > 720 |

Alle drei LCD-X-Modelle: **ein BSP** `waveshare/esp32_p4_wifi6_touch_lcd_x`, Panel per Kconfig gewählt (nicht je Größe ein eigener Komponentenname).

## 2. Details je Modell

### 2.1 lcd5 und lcd4b (bestehend)
Siehe [konzept-editor.md](konzept-editor.md) Abschnitt 5.4 (Tabelle, P3-Belegung). Hier nur nicht wiederholt.

### 2.2 Gemeinsame Basis der LCD-X-Familie (lcd7, lcd8, lcd10)
Dieselbe Plattform für alle drei; laut Waveshare-Doku und Repo ist es **dieselbe Hauptplatine (Schaltplan „ESP32-P4-WIFI6-Touch-LCD-X“) mit anderem Panel**. Nur die Maßzeichnungen sind je Größe getrennt (Gehäuse/Platine-Maß abweichend, zu prüfen, ob die Platine selbst identisch groß ist).

- SoC: ESP32-P4 (2 × RISC-V bis 360 MHz, LP-Kern), 32 MB PSRAM (im Gehäuse), 32 MB NOR-Flash. Silizium: Beispiele standardmäßig für Rev 3.x, Rev 1.3 braucht ein eigenes Profil (zu prüfen, welche Revision unser Gerät hat).
- WLAN/BLE: ESP32-C6-MINI-1U-H8 per **SDIO** (esp_hosted + esp_wifi_remote). Laut Schaltplan hängt der C6 an **GPIO14–GPIO19** (D0–D3, CLK, CMD; zu prüfen, Netze nur aus PDF-Text gelesen) plus C6-UART und Reset. Nur 2,4 GHz.
- Display: MIPI-DSI, **2 Lanes** (im BSP fest `lane_num = 2`), Panel 3,3 V; Reset GPIO27.
- Touch: kapazitiv, 10 Punkte; BSP nutzt den GT911-Treiber (`esp_lcd_touch_gt911`), probiert I2C-Adresse **0x5D**, dann **0x14**. Das Waveshare-Repo nennt den Chip GT9271 (verwandt, gleiche Schnittstelle, zu prüfen). **I2C: SDA GPIO7, SCL GPIO8** (geteilt mit Audio-Codec ES8311 und Kamera-I2C). Touch-INT/-RST sind im BSP `GPIO_NUM_NC` (Abfrage per Polling; im Schaltplan gibt es Netze TP_RST/TP_INT, zu prüfen, welche GPIO).
- Backlight: **GPIO26, PWM per LEDC** (BSP: 5 kHz, 10 Bit, LEDC-Kanal per Kconfig, Standard 1), Aufruf `bsp_display_brightness_set(%)`. Im Schaltplan zusätzlich ein Netz BL_EN am Boost-Treiber (nicht im BSP-Header, zu prüfen, ob der Treiber es setzt). Kein I2C-Expander.
- Audio: ES8311 + ES7210, 2 Mikrofone, Verstärker-Enable GPIO53, I2S GPIO9–13. SD-Karte (SDMMC, 4 Bit): GPIO39–44. Kamera: MIPI-CSI 2 Lanes, 15-Pin-FPC 1,0 mm.
- Anschlüsse: USB-C „UART“ (Strom, Flashen, Debug), USB-C OTG High-Speed (USB 2.0; D+/D− laut Schaltplan an **GPIO24/GPIO25**), TF-Slot, Batterie **JST 2-Pin, 1,2 mm Raster** (Waveshare-Angabe; wahrscheinlich 1,25 mm, zu prüfen), Lautsprecher 2-Pin 1,25 mm, 4-Pin-Stromanschluss 1,25 mm und 16-Pin-FPC (Board-zu-Board zur Display-Seite), Netzschalter, BOOT/RESET, Pads zum Flashen des C6.
- Strom: Versorgung über USB-C 5 V; Stromaufnahme und Ladeschaltung für den Akku nicht in der Doku (nur Schalter und Lade-LED „PWR/CHARGE“ genannt). Bei 10,1" mit hellem Backlight Netzteil mit ≥ 2 A einplanen (Schätzung, zu prüfen). Akku brauchen wir nicht.
- Befestigung: **M2.5-Gewinde auf der Rückseite** (Tiefe 4 mm = 3 mm Grundplatte + 1 mm Rückplatte). Lochabstände je Größe nur als Bild/Zeichnung (Download: `ESP32-P4-WIFI6-Touch-LCD-7-20260522.rar`, `...-8-....zip`, `...-10.1-....zip`, zu prüfen, vor dem Gehäusebau nachmessen).
- **40-Pin-Leiste:** Belegung in der Doku nur als Bild. Aus dem Schaltplan (Stecker J1, Netze, Reihenfolge am Stecker nicht geprüft): GPIO2, 3, 4, 5, 7, 8, 21, 22, 28, 29, 30, 31, 32, 34, 35, 37, 38, 49, 50, 51, 52, dazu 3V3/5V/GND (Pin-Zuordnung zu prüfen). GPIO7/8 sind I2C (Touch/Audio), tabu fürs Radar.

#### Radar LD2410C an der LCD-X (Vorschlag, vor dem Bau am Gerät prüfen)
- **GPIO21 und GPIO22 sind laut Schaltplan auf der 40-Pin-Leiste und nicht beim C6 (der liegt auf GPIO14–19)**; also anders als beim lcd4b, wo GPIO20/22 mit dem C6 geteilt sind. Zu prüfen, ob sich das mit dem Gerät deckt.
- **GPIO24 geht nicht für OUT:** GPIO24/25 sind bei der LCD-X das USB-1-Paar (nicht auf der 40-Pin-Leiste). Für OUT stattdessen **GPIO5** (oder GPIO3/GPIO4), frei laut BSP, auf der Leiste, zu prüfen.
- Damit: Radar-TX → ESP GPIO21 (RX), Radar-RX → ESP GPIO22 (TX), OUT → GPIO5, 5 V und GND von der Leiste. Logikpegel LD2410C 3,3 V, passt.
- In der Firmware sollten die Radar-Pins je Typ in einer Tabelle stehen (wie `lcd4b`), nicht fest.

### 2.3 lcd7 (SKU 30738, SKU 33147 = „-EN“-Variante)
7", **720 × 1280** hochkant, ILI9881C (Komponente `waveshare/esp_lcd_ili9881c`, im BSP als „Waveshare 7-DSI-TOUCH-A“ geführt), DPI-Takt 80 MHz. Selbe Breite wie lcd5 (720), aber 7" statt 5" → Pixeldichte geringer, Kacheln wirken größer. Im BSP: `CONFIG_BSP_LCD_TYPE_720_1280_7_INCH`.

### 2.4 lcd8 (SKU 33673, „-EN“ 33149)
8", **800 × 1280** hochkant, JD9365 (`esp_lcd_jd9365` ^2.0.2), 2 Lanes (Init-Register 0x80 = 0x01). BSP: `CONFIG_BSP_LCD_TYPE_800_1280_8_INCH`.

### 2.5 lcd10 (SKU 33672, „-EN“ 33150)
10,1", **800 × 1280** hochkant, JD9365 wie lcd8. BSP: `CONFIG_BSP_LCD_TYPE_800_1280_10_1_INCH` (Standardwert der Kconfig).

## 3. Drehung

Alle Panels sind nativ hochkant. Quer nutzen heißt 1280 × 720 (lcd7) bzw. 1280 × 800 (lcd8/lcd10).

Möglichkeiten:
1. **LVGL-Software-Drehung** (`lv_display_set_rotation`, LVGL 9: `lv_draw_sw_rotate` im Flush): dreht nur die geänderten Bereiche; Kosten = Speicherkopie mit Umordnung der Pixel im PSRAM, je Frame proportional zur geänderten Fläche. Bei einem Wanddisplay mit wenig bewegtem Inhalt günstig; Vollbild 1280 × 800 RGB565 ≈ 2 MB je Drehung, im ungünstigen Fall (Vollbild-Animation) einige Millisekunden bis zweistellig ms, zu messen. Zusätzlich ein Zwischenpuffer nötig.
2. **PPA (Hardware, ESP32-P4)**: Der PPA-SRM kann 90/180/270° drehen, ohne CPU. Das BSP setzt `enable_ppa_accel = false` (im `esp_lvgl_adapter`); Einschalten ist laut Adapter-Konfiguration möglich, Funktion und Gewinn bei diesem BSP **zu prüfen**.
3. **BSP-Konfiguration:** `bsp_display_cfg_t.rotation` vom Typ `esp_lv_adapter_rotation_t` (`ESP_LV_ADAPTER_ROTATE_0` Standard, vermutlich 90/180/270). Touch-Koordinaten dreht das BSP über `swap_xy`, `mirror_x`, `mirror_y` im Touch-Teil (das Adapter-Modul richtet das mit der Drehung aus, zu prüfen).
4. **Panelseitig (DSI)**: swap_xy ist bei DSI-Panels in der Regel nicht möglich, Spiegeln je nach Controller; nicht darauf verlassen.

Kosten: Bei `TRIPLE_PARTIAL` (BSP-Vorgabe) und 3 DPI-Framebuffern ist der Speicher unkritisch (32 MB PSRAM); der Aufwand liegt in der Bandbreite PSRAM → DSI. Ohne Animationen merkt man die Drehung kaum. **Empfehlung:** Ausrichtung je Gerät in der Konfiguration wählbar (Kconfig-Standard je Typ und Laufzeit-Einstellung im Einrichtungsmenü/NVS), Standard je Typ: `lcd5` hoch, `lcd4b` quadratisch (keine Drehung), `lcd7`/`lcd8`/`lcd10` quer. Der Editor bekommt `ausrichtung` im `hallo` und rechnet danach Breite/Höhe um. Erst Software-Drehung bauen, PPA nur bei messbarem Problem.

## 4. Hinweise für die Firmware

- **BSP-Auswahl:** `lcd7`/`lcd8`/`lcd10` teilen sich **ein** BSP (`waveshare/esp32_p4_wifi6_touch_lcd_x`); die Größe kommt aus `CONFIG_BSP_LCD_TYPE_*`. Im Projekt: je Typ eine `sdkconfig.defaults.<typ>` (oder Kconfig-Auswahl `DISPLAY_TYP`) und `idf_component.yml` mit bedingter Abhängigkeit (`rules: if target`, hier eher per getrennten Builds). Ein Image für alle LCD-X-Größen geht nur, wenn die Größe zur Laufzeit gewählt wird; das BSP wählt per Kconfig zur Compile-Zeit, also **ein Build je Typ** (wie in 5.4 vorgesehen).
- **ESP-IDF-Version (Achtung):** BSP `..._x` 2.0.4 verlangt **ESP-IDF ≥ 5.5.5** (Manifest), Waveshare empfiehlt ≥ 5.5.0, und es hängt am neuen `espressif/esp_lvgl_adapter` (≥ 0.8). Unser Projekt nutzt ESP-IDF 5.4: Entweder auf IDF 5.5.x wechseln (auch für lcd5/lcd4b prüfen) oder eine ältere `..._x`-Version (1.x, zu prüfen, ob für 5.4) bzw. das Display ohne BSP direkt mit `esp_lcd_jd9365`/`esp_lcd_ili9881c` + `esp_lcd_touch_gt911` ansteuern. LVGL-Bereich `>=8,<10` passt zu 9.5.
- **Ein Treiberpfad ohne BSP** ist gut machbar und vermeidet den Adapter: Pins sind oben genannt (RST 27, Backlight 26 PWM, I2C 7/8, 2 Lanes).
- **Wi-Fi:** `esp_hosted` ~1.4 und `esp_wifi_remote` ~0.14 für den C6 (SDIO); beim C6 muss die Firmware mit dem Host passen (Update des C6 ggf. nötig, zu prüfen).
- **Speicher:** Vollbild 1280 × 800 × 2 B ≈ 2 MB je Framebuffer, 3 Puffer ≈ 6 MB im PSRAM (32 MB reichen). RGB888 vermeiden (50 % mehr).
- **Modellkennung** im `hallo`: `lcd7`, `lcd8`, `lcd10`; Update-Prüfung des Moduls gegen das Modell wie in 5.4, eine `.bin` je Typ.

## 5. Hinweise für Editor und Modul

- **Auflösungen (aktuell in `editor-schnittstelle.md` und `module.php` nur 720 × 1280 / 720 × 720):**
  `lcd7` 720 × 1280 (hoch) bzw. 1280 × 720 (quer); `lcd8`, `lcd10` 800 × 1280 bzw. 1280 × 800. Die Schnittstelle sollte neben `breite`/`hoehe` ein Feld `ausrichtung` (`hoch`/`quer`) führen; `breite`/`hoehe` gelten **nach** der Drehung (die Fläche, auf der das Raster liegt).
- **Schriftstufen bei Breite > 720:** Die Stufen in `editor-schnittstelle.md` (Symbol 72/60/44/30/22, Zustand 40/32/28/22/16, Beschriftung 44…14 je `n = max(spalten, zeilen)`) sind für 720 px Breite abgestimmt. Bei Quer 1280 und 1,6- bis 1,8-fach größerer Fläche würden die Kacheln deutlich größer; sinnvoll:
  - Entweder **dieselben Stufen** beibehalten (mehr Spalten/Zeilen passen, Schrift bleibt gleich groß; einfach, schmale Texte auf großem Display wirken klein), oder
  - eine **Skalierung nach Kachelgröße** (z. B. Stufe nach `min(Kachelbreite, Kachelhöhe)` statt nach `n`), mit zusätzlichen größeren Stufen (Symbol 96, Zustand 56, Beschriftung 56) für 10,1" quer. Empfehlung: Stufen nach Kachelhöhe wählen, damit lcd5 unverändert bleibt. Zu entscheiden; Schriftdateien (Montserrat-Stufen) müssen dafür in die Firmware generiert werden (Flash/Speicher kein Problem, 32 MB).
- **Raster:** Mehr Spalten bei quer sinnvoll (z. B. 4 × 2 bis 6 × 3), Kacheln-Höchstzahl je Seite pro Typ/Ausrichtung festlegen; die Tabelle in `energie-kacheln.md` (Annahmen: 20 px Innenabstand, Lücke 16 px, 54 px Kopfzeile) um lcd7/8/10 quer erweitern, ebenso die Spaltenprüfung (> 5 Spalten: Lücke 8 px).
- **Vorschau:** Der Editor zeigt die Vorschau im Format des Displays (quer bei quer genutzten Typen), Standardzoom nach Seitenhöhe (ca. 520 px) auf die längere Seite begrenzen.

## 6. Offene Punkte (zu prüfen)

1. Pinbelegung der 40-Pin-Leiste am Gerät (GPIO21/22/5, 5 V, GND, Pin-Nummern).
2. Ob GPIO21/22 wirklich frei vom C6 sind (Schaltplan sagt ja).
3. ESP-IDF 5.4 versus BSP-Anforderung ≥ 5.5.5; ältere BSP-Versionen.
4. PPA-Drehung im `esp_lvgl_adapter`, Ergebnis messen.
5. Backlight: BL_EN-Netz, Dimmen über PWM auf GPIO26 testen.
6. Maße, Lochabstand M2.5, Stromaufnahme je Größe, Akku-Stecker (Raster).
7. Touch-Chip GT911 oder GT9271; INT/RST-Pins.
8. Chip-Revision (Rev 1.3 oder Rev 3.x) der gelieferten Boards.

## Quellen

- Waveshare Doku LCD-X: <https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-X>
- Ressourcen: <https://docs.waveshare.net/ESP32-P4-WIFI6-Touch-LCD-X/Resources-And-Documents>
- ESP-IDF-Seite: <https://docs.waveshare.net/ESP32-P4-WIFI6-Touch-LCD-X/ESP-IDF>
- Schaltplan: <https://www.waveshare.net/w/upload/b/b4/ESP32-P4-WIFI6-Touch-LCD-X-Schematic.pdf>
- Beispiel-Repo: <https://github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-X>
- BSP (Registry): <https://components.espressif.com/components/waveshare/esp32_p4_wifi6_touch_lcd_x>
- BSP-Quellcode: <https://github.com/waveshareteam/Waveshare-ESP32-components/tree/main/bsp/esp32_p4_wifi6_touch_lcd_x>
- Anderes Board (nur zur Abgrenzung): <https://components.espressif.com/components/waveshare/esp32_p4_wifi6_touch_lcd_7b>
- lcd4b: <https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-4B>
