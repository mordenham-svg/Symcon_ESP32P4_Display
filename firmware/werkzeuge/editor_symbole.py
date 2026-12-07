"""Erzeugt ESP32P4Display/editor/symbole.json fuer den Editor.

Quellen:
  firmware/main/fa_symbole.h  – Eintraege {"name", 0xXXXX},  (Namen inkl. Aliasse)
  firmware/main/schrift.c     – Tabelle KLASSISCH mit {"symcon", "fa"}-Paaren

Ausgabe (kompaktes JSON, UTF-8):
  namen     : Name -> Codepoint (Zahl), alle Namen inkl. Aliasse
  klassisch : Symcon-Name -> FA-Name
  liste     : ein Name pro Codepoint, alphabetisch sortiert

Wahl des Namens fuer `liste`, wenn mehrere Namen denselben Codepoint haben:
fa_symbole.h enthaelt keine Information, welcher Name in Font Awesome 6 der
Hauptname und welcher ein Alias ist (fa_tabelle.py legt Hauptnamen und Aliasse
gleichrangig ab). Deshalb eine einfache Punkte-Heuristik, hoechste Punktzahl gewinnt,
bei Gleichstand der alphabetisch erste Name:
  +10  Name steht in BEVORZUGT (kleine Liste bekannter FA6-Hauptnamen)
   +5  Name ist Ziel in KLASSISCH (dort stehen nur FA6-Namen)
   +2  FA6-typischer Praefix (circle-, square-, face-, person-, house, ...)
   -3  je FA5-typisches Alias-Muster (Teil "-alt", Endung -circle/-square/-h/-v/
       -asc/-desc, "-circle-"/"-square-" mitten im Namen, Zahlen-Variante wie "wifi-3", Praefix thermometer-/tachometer-/
       long-arrow-/arrow-alt-/angle-double-/glass-/balance-scale)

Aufruf:  python editor_symbole.py   (Pfade relativ zum Repo, unabhaengig vom Arbeitsordner)
"""
import json
import os
import re
import sys
from collections import defaultdict

HIER = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HIER, "..", ".."))
FA_H = os.path.join(REPO, "firmware", "main", "fa_symbole.h")
SCHRIFT_C = os.path.join(REPO, "firmware", "main", "schrift.c")
ZIEL = os.path.join(REPO, "ESP32P4Display", "editor", "symbole.json")

BEVORZUGT = {
    "plus", "minus", "xmark", "gear", "gears", "magnifying-glass", "car", "tv", "bolt",
    "droplet", "droplet-slash", "link", "link-slash", "scissors", "utensils", "floppy-disk",
    "trash-can", "pen-to-square", "euro-sign", "dollar-sign", "sterling-sign", "yen-sign",
    "battery-full", "battery-empty", "battery-half", "battery-quarter", "battery-three-quarters",
    "gauge", "gauge-high", "gauge-simple", "gauge-simple-high", "clock", "camera", "video",
    "mobile", "shirt", "bars", "ban", "bath", "percent", "wifi", "signal", "bank",
    "building-columns", "house", "house-chimney", "house-user", "person", "person-dress",
    "rotate", "rotate-left", "rotate-right", "arrows-rotate", "arrow-rotate-left",
    "arrow-rotate-right", "triangle-exclamation", "circle-info", "share", "reply", "reply-all",
    "hourglass", "hourglass-start", "hourglass-half", "hourglass-end", "rss", "sliders",
    "shield", "shield-halved", "list", "list-ol", "list-ul", "list-check", "seedling",
    "tablet", "desktop", "folder", "credit-card", "pencil", "chart-line", "chart-pie",
    "chart-bar", "chart-area", "tachograph-digital", "hand", "hands", "heart-pulse",
    "hospital", "id-card", "mug-saucer", "volume-high", "volume-low", "volume-xmark",
    "location-dot", "location-pin", "location-crosshairs", "earth-americas", "earth-europe",
    "earth-africa", "earth-asia", "earth-oceania", "cake-candles", "boxes-stacked",
    "cloud-arrow-down", "cloud-arrow-up", "cloud-bolt", "eye-dropper", "file-lines",
    "file-zipper", "file-arrow-down", "file-arrow-up", "file-pen", "paste", "keyboard",
    "computer-mouse", "hard-drive", "headphones-simple", "suitcase-medical", "water-ladder",
    "temperature-empty", "temperature-quarter", "temperature-half", "temperature-three-quarters",
    "temperature-full", "temperature-arrow-down", "temperature-arrow-up", "thumbtack",
    "user-group", "user-gear", "user-pen", "user-xmark", "users-gear", "user-doctor",
    "ellipsis", "ellipsis-vertical", "maximize", "minimize", "message", "comment-dots",
    "circle-half-stroke", "plug", "power-off", "fire-flame-curved", "fire-flame-simple",
    "trash-arrow-up", "trash-can-arrow-up", "weight-scale", "wheat-awn", "spray-can-sparkles",
}
PRAEFIX_GUT = ("circle-", "square-", "face-", "person-", "house", "arrow-", "magnifying-glass",
               "user-", "temperature-", "cloud-arrow", "earth", "chart-", "file-", "hand-",
               "rectangle-", "truck-", "martini-glass")
PRAEFIX_ALT = ("thermometer", "tachometer", "long-arrow-", "arrow-alt-", "angle-double-", "glass-",
               "balance-scale")
ENDUNG_ALT = ("-circle", "-square", "-h", "-v", "-asc", "-desc")


def punkte(name, klassisch_ziele):
    p = 0
    if name in BEVORZUGT:
        p += 10
    if name in klassisch_ziele:
        p += 5
    if name.startswith(PRAEFIX_GUT):
        p += 2
    if re.search(r"(^|-)alt(-|$)", name):
        p -= 3
    if name.endswith(ENDUNG_ALT) or re.search(r".-(circle|square)-", name):
        p -= 3
    if re.fullmatch(r"[a-z]+-\d", name):
        p -= 3
    if name.startswith(PRAEFIX_ALT):
        p -= 3
    return p


def main():
    with open(FA_H, encoding="utf-8") as f:
        h = f.read()
    namen = {}
    for name, cp in re.findall(r'\{\s*"([^"]+)"\s*,\s*0x([0-9a-fA-F]+)\s*\}', h):
        namen[name] = int(cp, 16)
    if not namen:
        sys.exit("keine Eintraege in fa_symbole.h gefunden")

    with open(SCHRIFT_C, encoding="utf-8") as f:
        c = f.read()
    m = re.search(r"KLASSISCH\s*\[\s*\]\s*=\s*\{(.*?)\n\s*\};", c, re.S)
    if not m:
        sys.exit("Tabelle KLASSISCH in schrift.c nicht gefunden")
    klassisch = dict(re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}', m.group(1)))
    for k, v in klassisch.items():
        if v not in namen:
            print(f"Warnung: KLASSISCH {k} -> {v} nicht in fa_symbole.h", file=sys.stderr)
    ziele = set(klassisch.values())

    gruppen = defaultdict(list)
    for name, cp in namen.items():
        gruppen[cp].append(name)
    liste = sorted(min(g, key=lambda n: (-punkte(n, ziele), n)) for g in gruppen.values())

    os.makedirs(os.path.dirname(ZIEL), exist_ok=True)
    daten = {"namen": dict(sorted(namen.items())), "klassisch": klassisch, "liste": liste}
    with open(ZIEL, "w", encoding="utf-8", newline="\n") as f:
        json.dump(daten, f, ensure_ascii=False, separators=(",", ":"))
    print(f"{len(namen)} Namen, {len(klassisch)} klassisch, {len(liste)} in liste -> {ZIEL}")


if __name__ == "__main__":
    main()
