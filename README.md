# Display_5Zoll_Wand

Wanddisplay als Ersatz für einen Doppelschalter (zwei Unterputzdosen senkrecht, Rahmenmaß ca. 80 × 151 mm).

- **Display:** Waveshare ESP32-P4-WIFI6-Touch-LCD-5 (5", 720 × 1280, MIPI-DSI, ESP32-P4 + ESP32-C6)
- **Anwesenheit:** HLK-LD2410C (24-GHz-Radar), oben hinter einem 1,2-mm-Kunststofffenster

![Explosionsansicht](gehaeuse/vorschau/explosion.png)

## Gehäuse

`gehaeuse/display_gehaeuse.scad` (OpenSCAD, alle Maße als Parameter oben in der Datei)

| Teil | Anzahl | Beschreibung |
|---|---|---|
| `gehaeuse.stl` | 1 | Frontgehäuse, Display vorne bündig, Radar oben, USB-C-Zugang unten |
| `adapter.stl` | 2 | Dosenadapter, ±3 mm verstellbar in x/y und drehbar |
| `klemmplatte.stl` | 4 | Klemmplatten für die Geräteschrauben 3,2 mm (Senkkopf) |
| `lehre.stl` | 1 | Montagelehre zum Ausrichten der beiden Adapter |

Druck: PETG oder ASA, Gehäuse mit der Front nach unten.

### Montage

1. Adapter mit Klemmplatten lose an die Dosen schrauben.
2. Lehre auf beide Adapter klipsen, mit der Wasserwaage ausrichten, Mittenmarken auf den Anriss.
3. Schrauben durch den offenen Rahmen festziehen, Lehre abziehen.
4. Kabel anschließen, Gehäuse aufklipsen.

### Vor dem Druck nachmessen

- `glas_dicke` (geschätzt 1,6 mm): bestimmt, ob das Display bündig sitzt
- `display_bautiefe` (geschätzt 13,5 mm): Glasfront bis hinterstes Bauteil, ergibt die Gehäusetiefe
- `usb_tiefe`: Lage der USB-C-Buchsen in der Tiefe
- Die 40-polige Stiftleiste muss gekürzt werden (Kabel direkt anlöten) oder `display_bautiefe` erhöhen.

Mit `teil = "schnitt"` lassen sich Rastung und Abstände im Querschnitt prüfen.

## Firmware

`firmware/` – ESP-IDF 5.5 + LVGL 9, Board-Paket `waveshare/esp32_p4_wifi6_touch_lcd_5`.

Stand: Grundfirmware (Display, Touch, zwei Platzhalter-Taster, Radar LD2410C, Hintergrundbeleuchtung blendet bei Annäherung ein und nach 30 s ohne Person aus). Die Anbindung an IP-Symcon folgt.

### Bauen mit VS Code

1. Ordner `firmware` in VS Code öffnen (ESP-IDF-Extension, ESP-IDF 5.5).
2. Ziel `esp32p4` wählen, dann *Build*, *Flash* und *Monitor*.
3. Einstellungen unter *SDK Configuration Editor* → **Wanddisplay** (Pins, Entfernung, Nachlaufzeit, Helligkeit, Drehung um 180°).

Unter Windows den Projektordner nicht zu tief verschachteln: ESP-IDF scheitert an Pfaden über 260 Zeichen.

Chip-Revision: Standard ist ESP32-P4 Rev. 3.x. Bei älteren Boards (Rev. 1.x) in `firmware/CMakeLists.txt` `P4_REV` auf `1` setzen und *Full Clean* ausführen.

### Anschluss LD2410C (Standardwerte, im Menü änderbar)

| LD2410C | Board (40-Pin-Leiste) |
|---|---|
| VCC | 5V |
| GND | GND |
| TX | GPIO 21 (ESP-RX) |
| RX | GPIO 22 (ESP-TX) |
| OUT | GPIO 24 (optional) |

Die GPIO-Nummern bitte am Aufdruck der Platine prüfen.

> Arbeiten an 230 V nur durch eine Elektrofachkraft.
