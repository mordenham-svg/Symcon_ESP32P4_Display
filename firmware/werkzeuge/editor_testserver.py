"""Testserver fuer den Display-Editor ohne IP-Symcon (nur Python-Standardbibliothek).

Bildet den WebHook des Moduls nach (siehe docs/editor-schnittstelle.md):

    http://127.0.0.1:8765/hook/p4display_12345
        ?datei=<pfad>     Datei aus ESP32P4Display/editor/
        ?api=laden        Layout
        ?api=speichern    POST, validiert und speichert NUR im Speicher (Ausgabe auf der Konsole)
        ?api=bibliothek   Objekte eines Beispiel-Einfamilienhauses
        ?api=werte&ids=…  aktuelle Werte (Temperaturen/Leistung schwanken leicht)

Aufruf:  python firmware/werkzeuge/editor_testserver.py [port] [--passwort PW]
                [--typ lcd5|lcd4b|lcd7|lcd8|lcd10] [--quer | --hoch]

    --typ lcd5   5 Zoll, 720 x 1280 hochkant (Standard)
    --typ lcd4b  4 Zoll, 720 x 720 quadratisch, eigenes Beispiel-Layout
    --typ lcd7   7 Zoll, Panel 720 x 1280, Standard quer -> 1280 x 720
    --typ lcd8   8 Zoll, Panel 800 x 1280, Standard quer -> 1280 x 800
    --typ lcd10  10,1 Zoll, Panel 800 x 1280, Standard quer -> 1280 x 800
    --quer       Querformat erzwingen (Breite/Hoehe getauscht), eigenes Beispiel-Layout 4x3/5x3/4x2
    --hoch       Hochkant erzwingen (z. B. lcd10 800 x 1280, Beispiel-Layout wie lcd5)
                 (--quer/--hoch nicht bei lcd4b, quadratisch)
"""
import argparse
import base64
import json
import os
import random
import re
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

HIER = os.path.dirname(os.path.abspath(__file__))
EDITOR = os.path.normpath(os.path.join(HIER, "..", "..", "ESP32P4Display", "editor"))
INSTANZ = {"id": 12345, "name": "Wanddisplay Flur", "topic": "wanddisplay/display1"}
HOOK = f"/hook/p4display_{INSTANZ['id']}"

CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "application/javascript; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".ttf": "font/ttf",
    ".svg": "image/svg+xml",
    ".png": "image/png",
}
TYPEN = {"schalter", "taster", "dimmer", "anzeige"}

# ---------------------------------------------------------------------------
# Formatierung wie GetValueFormatted (deutsch)
# ---------------------------------------------------------------------------


def zahl_de(z, stellen=0):
    s = f"{z:,.{stellen}f}"  # 1,234.5
    return s.replace(",", "#").replace(".", ",").replace("#", ".")


AUSWAHL = {
    "Heizung.Modus": {0: "Aus", 1: "Eco", 2: "Komfort", 3: "Boost"},
    "Lueftung.Stufe": {0: "Aus", 1: "Stufe 1", 2: "Stufe 2", 3: "Stufe 3"},
    "Alarm.Modus": {0: "Unscharf", 1: "Intern scharf", 2: "Extern scharf"},
    "Waschmaschine.Status": {0: "Aus", 1: "Läuft", 2: "Fertig"},
    "Licht.Szene": {0: "Aus", 1: "Hell", 2: "Gemütlich", 3: "Film"},
}


def formatieren(profil, zahl):
    if profil == "~Switch":
        return "An" if zahl else "Aus"
    if profil == "~Window":
        return "Geöffnet" if zahl else "Geschlossen"
    if profil == "~Motion":
        return "Bewegung" if zahl else "Keine Bewegung"
    if profil == "~Presence":
        return "Anwesend" if zahl else "Abwesend"
    if profil == "~Lock":
        return "Verriegelt" if zahl else "Entriegelt"
    if profil == "~Intensity.100":
        return f"{int(round(zahl))} %"
    if profil == "~ShutterPosition.100":
        if zahl <= 0:
            return "Offen"
        if zahl >= 100:
            return "Geschlossen"
        return f"{int(round(zahl))} %"
    if profil in ("~Temperature", "~Temperature.Room"):
        return f"{zahl_de(zahl, 1)} °C"
    if profil == "~Watt":
        return f"{zahl_de(zahl, 0)} W"
    if profil == "~Electricity":
        return f"{zahl_de(zahl, 1)} kWh"
    if profil == "~Humidity.F":
        return f"{zahl_de(zahl, 0)} %"
    if profil == "~Battery.100":
        return f"{int(round(zahl))} %"
    if profil == "~Illumination.F":
        return f"{zahl_de(zahl, 0)} lx"
    if profil == "~WindSpeed.kmh":
        return f"{zahl_de(zahl, 1)} km/h"
    if profil == "~Valve":
        return f"{int(round(zahl))} %"
    if profil == "CO2.ppm":
        return f"{zahl_de(zahl, 0)} ppm"
    if profil == "Euro.Cent":
        return f"{zahl_de(zahl, 2)} ct/kWh"
    if profil in AUSWAHL:
        return AUSWAHL[profil].get(int(zahl), str(int(zahl)))
    if isinstance(zahl, float):
        return zahl_de(zahl, 1)
    return str(zahl)


# ---------------------------------------------------------------------------
# Testdaten: Einfamilienhaus
# ---------------------------------------------------------------------------

# Kurzformen: (art, name, profil, startwert, symbol[, extra])
# art bestimmt vtyp/aktion/min/max, wenn nicht in extra angegeben.
ART_STANDARD = {
    "licht": dict(vtyp=0, aktion=True, symbol="lightbulb"),
    "schalter": dict(vtyp=0, aktion=True, symbol="toggle-on"),
    "status": dict(vtyp=0, aktion=False, symbol="circle-info"),
    "dimmer": dict(vtyp=1, aktion=True, symbol="lightbulb", min=0, max=100),
    "rollo": dict(vtyp=1, aktion=True, symbol="window-maximize", min=0, max=100),
    "heizung": dict(vtyp=2, aktion=True, symbol="temperature-half", min=5, max=30),
    "wert": dict(vtyp=2, aktion=False, symbol="gauge"),
    "auswahl": dict(vtyp=1, aktion=True, symbol="list"),
    "text": dict(vtyp=3, aktion=False, symbol="font"),
    "skript": dict(vtyp=-1, aktion=True, symbol="play"),
}


def L(name, an=False, sym="lightbulb"):
    return ("licht", name, "~Switch", int(an), sym, {})


def D(name, wert=0, sym="lightbulb"):
    return ("dimmer", name, "~Intensity.100", wert, sym, {})


def R(name, wert=0):
    return ("rollo", name, "~ShutterPosition.100", wert, "window-maximize", {})


def SOLL(wert):
    return ("heizung", "Solltemperatur", "~Temperature.Room", wert, "fire", {})


def IST(wert):
    return ("heizung", "Temperatur", "~Temperature", wert, "temperature-half", {"aktion": False, "min": 0, "max": 0})


def FEUCHTE(wert):
    return ("wert", "Luftfeuchtigkeit", "~Humidity.F", wert, "droplet", {})


def FENSTER(name="Fenster", offen=False, sym="window-maximize"):
    return ("status", name, "~Window", int(offen), sym, {})


def BEWEGUNG(an=False):
    return ("status", "Bewegung", "~Motion", int(an), "person-walking", {})


def STECKDOSE(name, an=False, sym="plug"):
    return ("schalter", name, "~Switch", int(an), sym, {})


def LEISTUNG(name, wert, sym="bolt"):
    return ("wert", name, "~Watt", float(wert), sym, {})


def ZAEHLER(name, wert, sym="bolt"):
    return ("wert", name, "~Electricity", float(wert), sym, {})


def VENTIL(wert):
    return ("wert", "Ventilstellung", "~Valve", wert, "gauge", {"vtyp": 1})


def heizraum(soll, ist, feuchte, ventil=None):
    teile = [SOLL(soll), IST(ist), FEUCHTE(feuchte)]
    if ventil is not None:
        teile.append(VENTIL(ventil))
    return teile


HAUS = [
    ("Erdgeschoss", "Flur", [
        L("Deckenlicht"), L("Spiegelleuchte"), BEWEGUNG(), FENSTER("Haustür", sym="door-open"),
        ("status", "Haustür Schloss", "~Lock", 1, "lock", {}),
        *heizraum(20.0, 19.8, 48),
    ]),
    ("Erdgeschoss", "Küche", [
        L("Deckenlicht", True), D("Arbeitsfläche", 80), L("Unterbauleuchte", True),
        R("Rollladen", 0), FENSTER(), *heizraum(21.0, 21.4, 55, 23),
        STECKDOSE("Kaffeemaschine", True, "mug-saucer"), LEISTUNG("Leistung Geschirrspüler", 1870, "plug"),
        STECKDOSE("Dunstabzug", False, "fan"),
    ]),
    ("Erdgeschoss", "Wohnzimmer", [
        L("Deckenlicht"), D("Stehlampe", 45), D("Leselampe", 0), ("dimmer", "LED-Streifen", "~Intensity.100", 30, "lightbulb", {}),
        R("Rollladen Terrasse", 0), R("Rollladen Fenster", 60), FENSTER("Terrassentür", sym="door-open"), FENSTER(),
        *heizraum(21.5, 21.3, 46, 35), STECKDOSE("Fernseher", True, "tv"), LEISTUNG("Leistung Medienecke", 142, "tv"),
        ("auswahl", "Lichtszene", "Licht.Szene", 2, "wand-magic-sparkles", {"min": 0, "max": 3}),
        ("wert", "CO2", "CO2.ppm", 780.0, "wind", {}),
    ]),
    ("Erdgeschoss", "Esszimmer", [
        D("Pendelleuchte", 70), L("Wandleuchte"), R("Rollladen", 100), FENSTER(), *heizraum(21.0, 20.7, 50, 18),
    ]),
    ("Erdgeschoss", "Gäste-WC", [
        L("Licht"), BEWEGUNG(), STECKDOSE("Lüfter", False, "fan"), FENSTER(offen=True), *heizraum(20.0, 20.4, 62),
    ]),
    ("Erdgeschoss", "Hauswirtschaftsraum", [
        L("Licht"), STECKDOSE("Waschmaschine", True, "shirt"), LEISTUNG("Leistung Waschmaschine", 412, "shirt"),
        ("auswahl", "Waschmaschine Status", "Waschmaschine.Status", 1, "shirt", {"aktion": False, "min": 0, "max": 2}),
        STECKDOSE("Trockner", False, "wind"), FEUCHTE(58),
    ]),
    ("Obergeschoss", "Flur OG", [
        L("Deckenlicht"), D("Treppenlicht", 20, "stairs"), BEWEGUNG(), R("Dachfenster", 100),
    ]),
    ("Obergeschoss", "Schlafzimmer", [
        L("Deckenlicht"), D("Nachttisch links", 0), D("Nachttisch rechts", 0), R("Rollladen", 100),
        FENSTER(offen=True), *heizraum(18.0, 18.3, 52, 0),
        ("text", "Wecker", "", "06:30 Mo–Fr", "clock", {}),
    ]),
    ("Obergeschoss", "Kinderzimmer Lea", [
        L("Deckenlicht"), D("Nachtlicht", 10, "moon"), R("Rollladen", 50), FENSTER(), *heizraum(20.5, 20.6, 49, 12),
        STECKDOSE("Spielekonsole", False, "gamepad"),
    ]),
    ("Obergeschoss", "Kinderzimmer Max", [
        L("Deckenlicht", True), D("Schreibtischlampe", 100), R("Rollladen", 0), FENSTER(), *heizraum(20.5, 20.9, 47, 8),
    ]),
    ("Obergeschoss", "Bad", [
        L("Deckenlicht"), D("Spiegellicht", 0), BEWEGUNG(), R("Rollladen", 30), FENSTER(),
        *heizraum(23.0, 22.6, 68, 54), STECKDOSE("Handtuchheizkörper", True, "fire"),
        ("auswahl", "Lüftung", "Lueftung.Stufe", 1, "fan", {"min": 0, "max": 3}),
    ]),
    ("Obergeschoss", "Büro", [
        L("Deckenlicht", True), D("Schreibtisch", 65), R("Rollladen", 20), FENSTER(), *heizraum(21.0, 21.2, 44, 22),
        STECKDOSE("Arbeitsplatz", True, "computer"), LEISTUNG("Leistung Arbeitsplatz", 96, "computer"),
        ("wert", "CO2", "CO2.ppm", 1120.0, "wind", {}),
    ]),
    ("Keller", "Technik", [
        L("Licht"), ("wert", "Vorlauftemperatur", "~Temperature", 34.5, "temperature-half", {}),
        ("wert", "Warmwasser", "~Temperature", 48.2, "faucet", {}),
        ("auswahl", "Heizung Betriebsart", "Heizung.Modus", 2, "fire", {"min": 0, "max": 3}),
        LEISTUNG("Leistung Wärmepumpe", 1340, "fan"), ZAEHLER("Energie Wärmepumpe", 3412.7, "fan"),
        ("status", "Störung Wärmepumpe", "~Switch", 0, "triangle-exclamation", {"aktion": False}),
        ("text", "Wärmepumpe Meldung", "", "Kein Fehler", "circle-info", {}),
        FEUCHTE(61),
    ]),
    ("Keller", "Energie", [
        LEISTUNG("PV-Erzeugung", 3260, "solar-panel"), LEISTUNG("Hausverbrauch", 1234, "house"),
        LEISTUNG("Netzbezug", 0, "plug"), LEISTUNG("Einspeisung", 2026, "solar-panel"),
        ("wert", "Batterie Ladestand", "~Battery.100", 78, "battery-three-quarters", {"vtyp": 1}),
        LEISTUNG("Batterie Ladeleistung", 850, "battery-half"),
        ZAEHLER("PV Ertrag heute", 18.4, "sun"), ZAEHLER("Verbrauch heute", 11.9, "house"),
        ZAEHLER("Zählerstand Bezug", 12345.6, "bolt"), ZAEHLER("Zählerstand Einspeisung", 8765.4, "bolt"),
        ("wert", "Strompreis", "Euro.Cent", 31.42, "euro-sign", {}),
    ]),
    ("Keller", "Hobbyraum", [
        L("Licht"), STECKDOSE("Werkbank", False, "screwdriver-wrench"), FEUCHTE(57), IST(17.9),
    ]),
    ("Keller", "Vorratsraum", [
        L("Licht"), ("status", "Gefriertruhe Alarm", "~Switch", 0, "snowflake", {"aktion": False}),
        ("wert", "Gefriertruhe", "~Temperature", -18.4, "snowflake", {}),
    ]),
    ("Außen", "Garten", [
        L("Gartenbeleuchtung", False, "tree"), L("Wegbeleuchtung", True), STECKDOSE("Bewässerung", False, "droplet"),
        STECKDOSE("Teichpumpe", True, "water"), BEWEGUNG(True),
        ("wert", "Außentemperatur", "~Temperature", 4.0, "temperature-half", {}),
        ("wert", "Außenfeuchte", "~Humidity.F", 83.0, "droplet", {}),
        ("wert", "Helligkeit", "~Illumination.F", 12400.0, "sun", {}),
        ("wert", "Wind", "~WindSpeed.kmh", 14.8, "wind", {}),
        ("text", "Wetter", "", "Bewölkt, 4 °C, Regen ab 17 Uhr", "cloud-sun", {}),
    ]),
    ("Außen", "Terrasse", [
        L("Terrassenlicht"), D("Lichterkette", 0, "star"), R("Markise", 100), STECKDOSE("Heizstrahler", False, "fire"),
    ]),
    ("Außen", "Garage", [
        L("Licht"), FENSTER("Garagentor", sym="warehouse"), STECKDOSE("Wallbox freigeben", True, "charging-station"),
        LEISTUNG("Leistung Wallbox", 0, "charging-station"), ZAEHLER("Energie Wallbox", 1543.2, "car"),
        ("status", "Auto verbunden", "~Switch", 1, "car", {"aktion": False}),
        ("text", "Müllabfuhr", "", "Gelbe Tonne morgen", "trash-can", {}),
    ]),
    ("Außen", "Einfahrt", [
        L("Hoflicht"), BEWEGUNG(), ("status", "Klingel", "~Switch", 0, "bell", {"aktion": False}),
    ]),
    ("Haus", "Anwesenheit", [
        ("status", "Jemand zuhause", "~Presence", 1, "house-user", {}),
        ("auswahl", "Alarmanlage", "Alarm.Modus", 0, "shield-halved", {"min": 0, "max": 2}),
        ("text", "Letzte Meldung", "", "Haustür 17:42 geöffnet", "message", {}),
    ]),
]

SKRIPTE = [
    ("Szenen", "Alles aus", "power-off"), ("Szenen", "Guten Morgen", "sun"), ("Szenen", "Gute Nacht", "moon"),
    ("Szenen", "Kino", "film"), ("Szenen", "Essen", "utensils"), ("Szenen", "Party", "music"),
    ("Szenen", "Urlaub", "plane"), ("Rollladen", "Alle hoch", "arrow-up"), ("Rollladen", "Alle runter", "arrow-down"),
    ("Rollladen", "Beschattung", "sun"), ("Heizung", "Absenkung aktivieren", "temperature-arrow-down"),
    ("Heizung", "Warmwasser nachladen", "faucet"), ("Werkzeuge", "Display neu senden", "rotate"),
]


def bibliothek_erzeugen():
    objekte = []
    naechste = [21013]

    def neue_id():
        naechste[0] += random.Random(naechste[0]).randint(3, 11)
        return naechste[0]

    for geschoss, raum, teile in HAUS:
        for art, name, profil, wert, symbol, extra in teile:
            std = dict(ART_STANDARD[art])
            std.update(extra)
            vtyp = std["vtyp"]
            if vtyp == 0:
                wert = bool(wert)
            elif vtyp == 1:
                wert = int(wert)
            elif vtyp == 2:
                wert = float(wert)
            objekte.append({
                "id": neue_id(), "objekt": "variable", "name": name,
                "pfad": f"{geschoss} / {raum} / {name}", "raum": raum,
                "vtyp": vtyp, "profil": profil, "aktion": std["aktion"],
                "art": art, "symbol": symbol or std["symbol"],
                "_wert": wert, "min": std.get("min", 0), "max": std.get("max", 100),
            })
    for ordner, name, symbol in SKRIPTE:
        objekte.append({
            "id": neue_id(), "objekt": "skript", "name": name,
            "pfad": f"Skripte / {ordner} / {name}", "raum": ordner,
            "vtyp": -1, "profil": "", "aktion": True, "art": "skript", "symbol": symbol,
            "_wert": None, "min": 0, "max": 100,
        })
    return objekte


def wert_daten(o):
    w = o["_wert"]
    if o["objekt"] == "skript":
        return {"wert": "", "an": False, "zahl": 0}
    if o["vtyp"] == 3:
        return {"wert": w, "an": w != "", "zahl": 0}
    zahl = float(w) if o["vtyp"] == 2 else int(w)
    if o["profil"] == "~ShutterPosition.100":
        an = zahl < 100          # nicht ganz geschlossen = aktiv
    elif o["profil"] in ("~Temperature", "~Temperature.Room", "~Humidity.F", "~Electricity",
                         "~Illumination.F", "~WindSpeed.kmh", "CO2.ppm", "Euro.Cent", "~Battery.100"):
        an = False
    else:
        an = bool(zahl)
    return {"wert": formatieren(o["profil"], w if o["vtyp"] != 0 else int(w)), "an": an,
            "zahl": round(zahl, 2) if isinstance(zahl, float) else zahl}


def schwanken(objekte, rnd):
    """Temperaturen ±0,1 und Leistungen leicht veraendern (nicht bei jedem Aufruf)."""
    for o in objekte:
        p = o["profil"]
        if p == "~Temperature" and rnd.random() < 0.25:
            o["_wert"] = round(o["_wert"] + rnd.choice((-0.1, 0.1)), 1)
        elif p == "~Watt" and o["_wert"] > 0 and rnd.random() < 0.6:
            o["_wert"] = float(max(1, round(o["_wert"] * rnd.uniform(0.93, 1.07))))
        elif p == "~Electricity" and rnd.random() < 0.3:
            o["_wert"] = round(o["_wert"] + 0.1, 1)
        elif p == "CO2.ppm" and rnd.random() < 0.3:
            o["_wert"] = float(max(400, round(o["_wert"] + rnd.randint(-20, 20))))


# ---------------------------------------------------------------------------
# Zustand
# ---------------------------------------------------------------------------

SPERRE = threading.Lock()
OBJEKTE = bibliothek_erzeugen()
NACH_ID = {o["id"]: o for o in OBJEKTE}
ZUFALL = random.Random()


def finde(raum, name):
    for o in OBJEKTE:
        if o["raum"] == raum and o["name"] == name:
            return o
    raise KeyError(f"{raum}/{name}")


def kachel(seite, x, y, raum, name, typ, b=1, h=1, text=None, symbol=None, symbol_aktiv="", farbe=-1, farbe_aktiv=-1):
    o = finde(raum, name)
    ist_skript = o["objekt"] == "skript"
    return {
        "seite": seite, "x": x, "y": y, "b": b, "h": h, "typ": typ,
        "text": text if text is not None else o["name"],
        "variable": 0 if ist_skript else o["id"], "skript": o["id"] if ist_skript else 0,
        "symbol": symbol if symbol is not None else o["symbol"], "symbol_aktiv": symbol_aktiv,
        "farbe": farbe, "farbe_aktiv": farbe_aktiv, "min": o["min"], "max": o["max"],
    }


LAYOUT = {
    "seiten": [
        {"name": "Start", "spalten": 2, "zeilen": 3},
        {"name": "Licht", "spalten": 3, "zeilen": 4},
        {"name": "Energie", "spalten": 2, "zeilen": 4},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse", "dimmer", text="Rollladen"),
        kachel(0, 0, 1, "Wohnzimmer", "Solltemperatur", "dimmer", text="Heizung"),
        kachel(0, 1, 1, "Garten", "Außentemperatur", "anzeige", text="Außen"),
        kachel(0, 0, 2, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 1, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        kachel(1, 0, 0, "Küche", "Deckenlicht", "schalter", text="Küche"),
        kachel(1, 1, 0, "Esszimmer", "Pendelleuchte", "dimmer", text="Esstisch"),
        kachel(1, 2, 0, "Flur", "Deckenlicht", "schalter", text="Flur"),
        kachel(1, 0, 1, "Garten", "Gartenbeleuchtung", "schalter", b=2, text="Garten", farbe_aktiv=0x4caf50),
        kachel(2, 0, 0, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(2, 0, 1, "Energie", "Hausverbrauch", "anzeige", text="Verbrauch"),
        kachel(2, 1, 1, "Energie", "Batterie Ladestand", "anzeige", text="Speicher"),
    ],
}

# Beispiel-Layout fuer das quadratische 4-Zoll-Display (720 x 720)
LAYOUT_LCD4B = {
    "seiten": [
        {"name": "Start", "spalten": 3, "zeilen": 3},
        {"name": "Licht", "spalten": 2, "zeilen": 2},
        {"name": "Energie", "spalten": 4, "zeilen": 4},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse", "dimmer", text="Rollladen"),
        kachel(0, 2, 0, "Wohnzimmer", "Solltemperatur", "dimmer", text="Heizung"),
        kachel(0, 0, 1, "Garten", "Außentemperatur", "anzeige", b=2, text="Außen"),
        kachel(0, 2, 1, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 0, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        kachel(1, 0, 0, "Küche", "Deckenlicht", "schalter", text="Küche"),
        kachel(1, 1, 0, "Esszimmer", "Pendelleuchte", "dimmer", text="Esstisch"),
        kachel(1, 0, 1, "Garten", "Gartenbeleuchtung", "schalter", b=2, text="Garten", farbe_aktiv=0x4caf50),
        kachel(2, 0, 0, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(2, 2, 0, "Energie", "Hausverbrauch", "anzeige", b=2, text="Verbrauch"),
        kachel(2, 0, 1, "Energie", "Batterie Ladestand", "anzeige", text="Speicher"),
        kachel(2, 1, 1, "Energie", "Netzbezug", "anzeige", text="Bezug"),
        kachel(2, 2, 1, "Energie", "Einspeisung", "anzeige", text="Einspeisung"),
        kachel(2, 3, 1, "Energie", "Strompreis", "anzeige", text="Preis"),
        kachel(2, 0, 2, "Energie", "PV Ertrag heute", "anzeige", b=2, text="PV heute"),
        kachel(2, 2, 2, "Energie", "Verbrauch heute", "anzeige", b=2, text="Verbrauch heute"),
    ],
}

# Beispiel-Layout fuer Querformat (lcd7/lcd8/lcd10, Standard; z. B. 1280 x 800)
LAYOUT_QUER = {
    "seiten": [
        {"name": "Start", "spalten": 4, "zeilen": 3},
        {"name": "Licht", "spalten": 5, "zeilen": 3},
        {"name": "Energie", "spalten": 4, "zeilen": 2},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse", "dimmer", text="Rollladen"),
        kachel(0, 2, 0, "Wohnzimmer", "Solltemperatur", "dimmer", text="Heizung"),
        kachel(0, 3, 0, "Garten", "Außentemperatur", "anzeige", h=2, text="Außen"),
        kachel(0, 0, 1, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(0, 2, 1, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 0, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        kachel(0, 1, 2, "Szenen", "Gute Nacht", "taster"),
        kachel(0, 2, 2, "Szenen", "Kino", "taster"),
        kachel(0, 3, 2, "Garten", "Gartenbeleuchtung", "schalter", text="Garten", farbe_aktiv=0x4caf50),
        kachel(1, 0, 0, "Küche", "Deckenlicht", "schalter", text="Küche"),
        kachel(1, 1, 0, "Esszimmer", "Pendelleuchte", "dimmer", text="Esstisch"),
        kachel(1, 2, 0, "Flur", "Deckenlicht", "schalter", text="Flur"),
        kachel(1, 3, 0, "Wohnzimmer", "Stehlampe", "dimmer"),
        kachel(1, 4, 0, "Wohnzimmer", "Leselampe", "dimmer"),
        kachel(1, 0, 1, "Schlafzimmer", "Deckenlicht", "schalter", text="Schlafzimmer"),
        kachel(1, 1, 1, "Bad", "Deckenlicht", "schalter", text="Bad"),
        kachel(1, 2, 1, "Terrasse", "Terrassenlicht", "schalter", b=2, text="Terrasse"),
        kachel(1, 0, 2, "Garten", "Wegbeleuchtung", "schalter", b=2, text="Weg"),
        kachel(2, 0, 0, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(2, 2, 0, "Energie", "Hausverbrauch", "anzeige", text="Verbrauch"),
        kachel(2, 3, 0, "Energie", "Batterie Ladestand", "anzeige", text="Speicher"),
        kachel(2, 0, 1, "Energie", "Netzbezug", "anzeige", text="Bezug"),
        kachel(2, 1, 1, "Energie", "Einspeisung", "anzeige", text="Einspeisung"),
        kachel(2, 2, 1, "Energie", "PV Ertrag heute", "anzeige", text="PV heute"),
        kachel(2, 3, 1, "Energie", "Strompreis", "anzeige", text="Preis"),
    ],
}

# Displaytypen wie im Modul (module.php DISPLAY_TYPEN): native Panel-Aufloesung (alle hochkant)
# und Standard-Ausrichtung
DISPLAY_TYPEN = {
    "lcd5": {"breite": 720, "hoehe": 1280, "zoll": "5", "ausrichtung": "hoch", "name": "ESP32-P4-WIFI6-Touch-LCD-5"},
    "lcd4b": {"breite": 720, "hoehe": 720, "zoll": "4", "ausrichtung": "hoch", "name": "ESP32-P4-WIFI6-Touch-LCD-4B"},
    "lcd7": {"breite": 720, "hoehe": 1280, "zoll": "7", "ausrichtung": "quer", "name": "ESP32-P4-WIFI6-Touch-LCD-7"},
    "lcd8": {"breite": 800, "hoehe": 1280, "zoll": "8", "ausrichtung": "quer", "name": "ESP32-P4-WIFI6-Touch-LCD-8"},
    "lcd10": {"breite": 800, "hoehe": 1280, "zoll": "10,1", "ausrichtung": "quer", "name": "ESP32-P4-WIFI6-Touch-LCD-10.1"},
}


def display_daten(typ, ausrichtung=""):
    """Wie module.php displayDaten(): Breite/Hoehe nach Ausrichtung ('' = Standard des Typs,
    quadratisch immer 'hoch')."""
    d = DISPLAY_TYPEN[typ]
    kurz, lang = min(d["breite"], d["hoehe"]), max(d["breite"], d["hoehe"])
    quer = (ausrichtung or d["ausrichtung"]) == "quer" and kurz != lang
    return {"typ": typ, "breite": lang if quer else kurz, "hoehe": kurz if quer else lang,
            "ausrichtung": "quer" if quer else "hoch", "zoll": d["zoll"], "name": d["name"]}


DISPLAY = display_daten("lcd5")

# ---------------------------------------------------------------------------
# Validierung (wie Schnittstelle)
# ---------------------------------------------------------------------------


def ist_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def ist_zahl(v):
    return (isinstance(v, (int, float))) and not isinstance(v, bool)


def pruefen(daten):
    """Gibt (normalisierte Daten, None) oder (None, Fehlertext) zurueck."""
    if not isinstance(daten, dict):
        return None, "Ungültige Daten"
    seiten, kacheln = daten.get("seiten"), daten.get("kacheln")
    if not isinstance(seiten, list) or not isinstance(kacheln, list):
        return None, "„seiten“ und „kacheln“ müssen Listen sein"
    if not 1 <= len(seiten) <= 16:
        return None, "Es sind 1 bis 16 Seiten erlaubt"
    if len(kacheln) > 512:
        return None, "Höchstens 512 Kacheln erlaubt"
    neue_seiten = []
    for i, s in enumerate(seiten, 1):
        if not isinstance(s, dict):
            return None, f"Seite {i}: ungültig"
        name, sp, ze = s.get("name", ""), s.get("spalten"), s.get("zeilen")
        if not isinstance(name, str):
            return None, f"Seite {i}: Name muss Text sein"
        if not ist_int(sp) or not 2 <= sp <= 8 or not ist_int(ze) or not 2 <= ze <= 8:
            return None, f"Seite {i}: Raster muss 2–8 Spalten × 2–8 Zeilen haben"
        neue_seiten.append({"name": name, "spalten": sp, "zeilen": ze})
    belegt = {}
    neue_kacheln = []
    for i, k in enumerate(kacheln, 1):
        if not isinstance(k, dict):
            return None, f"Kachel {i}: ungültig"
        for feld in ("seite", "x", "y", "b", "h"):
            if not ist_int(k.get(feld)):
                return None, f"Kachel {i}: „{feld}“ fehlt oder ist keine Ganzzahl"
        s, x, y, b, h = k["seite"], k["x"], k["y"], k["b"], k["h"]
        if not 0 <= s < len(neue_seiten):
            return None, f"Kachel {i}: Seite {s + 1} existiert nicht"
        seite = neue_seiten[s]
        if x < 0 or y < 0 or b < 1 or h < 1 or x + b > seite["spalten"] or y + h > seite["zeilen"]:
            return None, f"Kachel {i}: liegt nicht vollständig im Raster von Seite „{seite['name']}“"
        typ = k.get("typ")
        if typ not in TYPEN:
            return None, f"Kachel {i}: unbekannter Typ „{typ}“"
        n = {"seite": s, "x": x, "y": y, "b": b, "h": h, "typ": typ}
        for feld, std in (("text", ""), ("symbol", ""), ("symbol_aktiv", "")):
            v = k.get(feld, std)
            if not isinstance(v, str):
                return None, f"Kachel {i}: „{feld}“ muss Text sein"
            n[feld] = v
        for feld in ("variable", "skript"):
            v = k.get(feld, 0)
            if not ist_int(v) or v < 0:
                return None, f"Kachel {i}: „{feld}“ muss eine Objekt-ID ≥ 0 sein"
            n[feld] = v
        for feld in ("farbe", "farbe_aktiv"):
            v = k.get(feld, -1)
            if not ist_int(v) or not -1 <= v <= 0xFFFFFF:
                return None, f"Kachel {i}: „{feld}“ muss -1 oder 0xRRGGBB sein"
            n[feld] = v
        for feld, std in (("min", 0), ("max", 100)):
            v = k.get(feld, std)
            if not ist_zahl(v):
                return None, f"Kachel {i}: „{feld}“ muss eine Zahl sein"
            n[feld] = v
        for xx in range(x, x + b):
            for yy in range(y, y + h):
                if (s, xx, yy) in belegt:
                    return None, (f"Kachel {i} überlappt Kachel {belegt[(s, xx, yy)]} auf Seite "
                                  f"„{seite['name']}“ (Spalte {xx + 1}, Zeile {yy + 1})")
                belegt[(s, xx, yy)] = i
        neue_kacheln.append(n)
    return {"seiten": neue_seiten, "kacheln": neue_kacheln}, None


# ---------------------------------------------------------------------------
# HTTP
# ---------------------------------------------------------------------------


class Handler(BaseHTTPRequestHandler):
    server_version = "EditorTestserver/1.0"
    passwort = None

    def log_message(self, fmt, *args):
        pass  # eigenes, kurzes Log in senden()

    def senden(self, status, body, ctype="application/json; charset=utf-8", extra=None):
        if isinstance(body, (dict, list)):
            body = json.dumps(body, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        elif isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)
        pfad = self.path if len(self.path) <= 80 else self.path[:77] + "..."
        print(f"{self.command:4} {pfad} -> {status} ({len(body)} B)", flush=True)

    def fehler(self, status, text):
        self.senden(status, {"ok": False, "fehler": text})

    def zugriff_ok(self):
        if not self.passwort:
            return True
        kopf = self.headers.get("Authorization", "")
        if kopf.startswith("Basic "):
            try:
                benutzer, _, pw = base64.b64decode(kopf[6:]).decode("utf-8").partition(":")
            except Exception:
                benutzer, pw = "", None
            if benutzer == "admin" and pw == self.passwort:
                return True
        self.senden(401, "Anmeldung erforderlich", "text/plain; charset=utf-8",
                    {"WWW-Authenticate": 'Basic realm="Display-Editor", charset="UTF-8"'})
        return False

    def do_GET(self):
        self.bearbeiten("GET")

    def do_HEAD(self):
        self.bearbeiten("GET")

    def do_POST(self):
        self.bearbeiten("POST")

    def bearbeiten(self, methode):
        teile = urlsplit(self.path)
        if methode == "GET" and teile.path in ("", "/", "/index.html"):
            # Startadresse: direkt zum Editor weiterleiten
            self.send_response(302)
            self.send_header("Location", HOOK)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if teile.path.rstrip("/") != HOOK:
            return self.senden(404, "Nicht gefunden", "text/plain; charset=utf-8")
        if not self.zugriff_ok():
            return
        q = parse_qs(teile.query, keep_blank_values=True)
        api = q.get("api", [None])[0]
        datei = q.get("datei", [None])[0]
        if api is None:
            if methode != "GET":
                return self.fehler(405, "Methode nicht erlaubt")
            return self.datei_senden(datei if datei is not None else "index.html")
        if api == "speichern":
            if methode != "POST":
                return self.fehler(405, "speichern nur per POST")
            return self.speichern()
        if methode != "GET":
            return self.fehler(405, "Methode nicht erlaubt")
        if api == "laden":
            with SPERRE:
                antwort = {
                    "instanz": INSTANZ, "display": DISPLAY, "ausrichtung": DISPLAY["ausrichtung"],
                    "kopf": {"temperatur": "4,0 °C"},
                    "seiten": LAYOUT["seiten"], "kacheln": LAYOUT["kacheln"],
                }
                return self.senden(200, json.loads(json.dumps(antwort)))
        if api == "bibliothek":
            with SPERRE:
                objekte = []
                for o in OBJEKTE:
                    e = {k: v for k, v in o.items() if not k.startswith("_")}
                    e.update(wert_daten(o))
                    objekte.append(e)
                raeume = sorted({o["raum"] for o in OBJEKTE if o["raum"]}, key=str.casefold)
            return self.senden(200, {"raeume": raeume, "objekte": objekte})
        if api == "werte":
            ids = []
            for teil in ",".join(q.get("ids", [""])).split(","):
                teil = teil.strip()
                if teil.isdigit():
                    ids.append(int(teil))
            with SPERRE:
                schwanken(OBJEKTE, ZUFALL)
                werte = {str(i): wert_daten(NACH_ID[i]) for i in ids if i in NACH_ID}
            return self.senden(200, {"werte": werte})
        return self.fehler(400, f"Unbekannte API „{api}“")

    def datei_senden(self, name):
        name = name.replace("\\", "/")
        if (not name or name.startswith("/") or ":" in name or "\x00" in name
                or any(t in ("..", "") for t in name.split("/"))):
            return self.senden(403, "Verboten", "text/plain; charset=utf-8")
        ziel = os.path.realpath(os.path.join(EDITOR, *name.split("/")))
        basis = os.path.realpath(EDITOR)
        if os.path.commonpath([ziel, basis]) != basis:
            return self.senden(403, "Verboten", "text/plain; charset=utf-8")
        ctype = CONTENT_TYPES.get(os.path.splitext(ziel)[1].lower())
        if ctype is None or not os.path.isfile(ziel):
            return self.senden(404, "Nicht gefunden", "text/plain; charset=utf-8")
        with open(ziel, "rb") as f:
            self.senden(200, f.read(), ctype)

    def speichern(self):
        try:
            laenge = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            laenge = 0
        if laenge <= 0 or laenge > 2_000_000:
            return self.senden(400, {"ok": False, "fehler": "Leere oder zu große Anfrage"})
        try:
            daten = json.loads(self.rfile.read(laenge).decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as e:
            return self.senden(400, {"ok": False, "fehler": f"Kein gültiges JSON: {e}"})
        neu, fehler = pruefen(daten)
        if fehler:
            print(f"     speichern abgelehnt: {fehler}", flush=True)
            return self.senden(200, {"ok": False, "fehler": fehler})
        with SPERRE:
            LAYOUT["seiten"], LAYOUT["kacheln"] = neu["seiten"], neu["kacheln"]
        kompakt = lambda d: json.dumps(d, ensure_ascii=False, separators=(",", ":"))
        print(f"     gespeichert (nur im Speicher): {len(neu['seiten'])} Seiten, {len(neu['kacheln'])} Kacheln", flush=True)
        print("     seiten: " + kompakt(neu["seiten"]), flush=True)
        for k in neu["kacheln"]:
            print("     " + kompakt(k), flush=True)
        self.senden(200, {"ok": True})


def main():
    ap = argparse.ArgumentParser(description="Testserver für den Display-Editor")
    ap.add_argument("port", nargs="?", type=int, default=8765)
    ap.add_argument("--passwort", help="Editor-Passwort simulieren (HTTP-Basic, Benutzer admin)")
    ap.add_argument("--typ", choices=sorted(DISPLAY_TYPEN), default="lcd5",
                    help="Displaytyp: lcd5 = 5 Zoll 720x1280 (Standard), lcd4b = 4 Zoll 720x720, "
                         "lcd7 = 7 Zoll 720x1280, lcd8 = 8 Zoll 800x1280, lcd10 = 10,1 Zoll 800x1280")
    richtung = ap.add_mutually_exclusive_group()
    richtung.add_argument("--quer", action="store_const", const="quer", dest="ausrichtung", default="",
                          help="Querformat erzwingen (z. B. 1280x800; Standard bei lcd7/lcd8/lcd10)")
    richtung.add_argument("--hoch", action="store_const", const="hoch", dest="ausrichtung",
                          help="Hochkant erzwingen (Standard bei lcd5)")
    a = ap.parse_args()
    if a.ausrichtung and a.typ == "lcd4b":
        ap.error("--quer/--hoch sind beim quadratischen lcd4b ohne Wirkung")
    Handler.passwort = a.passwort
    global DISPLAY
    DISPLAY = display_daten(a.typ, a.ausrichtung)
    if a.typ == "lcd4b":
        LAYOUT["seiten"], LAYOUT["kacheln"] = LAYOUT_LCD4B["seiten"], LAYOUT_LCD4B["kacheln"]
    elif DISPLAY["ausrichtung"] == "quer":
        LAYOUT["seiten"], LAYOUT["kacheln"] = LAYOUT_QUER["seiten"], LAYOUT_QUER["kacheln"]
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    srv = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    print(f"Editor-Testserver: http://127.0.0.1:{a.port}{HOOK}", flush=True)
    print(f"{len(OBJEKTE)} Objekte, Dateien aus {EDITOR}", flush=True)
    print(f"Displaytyp {DISPLAY['typ']}: {DISPLAY['breite']} x {DISPLAY['hoehe']} {DISPLAY['ausrichtung']} "
          f"({DISPLAY['name']})", flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()


if __name__ == "__main__":
    main()
