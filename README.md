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

> Arbeiten an 230 V nur durch eine Elektrofachkraft.
