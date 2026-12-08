"""Testserver fuer den Display-Editor ohne IP-Symcon (nur Python-Standardbibliothek).

Bildet den WebHook des Moduls nach (siehe docs/editor-schnittstelle.md):

    http://127.0.0.1:8765/hook/p4display_12345
        ?datei=<pfad>     Datei aus ESP32P4Display/editor/
        ?api=laden        Layout
        ?api=speichern    POST, validiert und speichert NUR im Speicher (Ausgabe auf der Konsole)
        ?api=bibliothek   Objekte eines Beispiel-Einfamilienhauses (mit kategorien, kat, kalender, wetter)
        ?api=werte&ids=…  aktuelle Werte (Temperaturen/Leistung schwanken leicht)
        ?api=verlauf&id=…&stunden=1|6|24|168   erzeugte Trendkurve (48 Punkte 0–1000)
        ?api=vorschau     POST, eine Kachel (energie/balken/linie/kalender/spotify/wetter) -> Beispielpaket wie fuers Display
                          (rollo/heizung/seite: Vorschau aus den Variablenwerten von bibliothek/werte, schnittstelle-kacheln-7.md)
        ?kamera=<index>&b=..&h=..   Kamerabild der Kachel <index> (0-basiert) als festes Test-JPEG
        ?cover=<index>&b=..&h=..    Spotify-Cover der Kachel <index> (0-basiert) als festes Test-JPEG
        ?api=firmware               Firmware-Dateien (Temp-Ordner) und zwei Beispiel-Displays (lcd5, lcd4b)
        ?api=firmware_hochladen     POST, rohe .bin im Body, Kopf wird geprueft, Ablage im Temp-Ordner
        ?api=firmware_starten       POST {"id":..,"erzwingen":bool} bzw. {"alle":true}, simulierter Fortschritt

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
import math
import os
import random
import re
import struct
import sys
import tempfile
import threading
import time
from datetime import datetime, timedelta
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
TYPEN = {"schalter", "taster", "dimmer", "anzeige", "frei", "energie", "balken", "linie", "kalender", "kamera",
         "spotify", "spotify_fav", "werte", "wetter", "rollo", "heizung", "seite"}
OHNE_VARIABLE = {"frei", "energie", "balken", "linie", "kalender", "kamera", "taster",
                 "spotify", "spotify_fav", "werte", "wetter",
                 "rollo", "heizung", "seite"}   # Variable nicht noetig (rollo/heizung: Variablen in optionen)
ZUSTAND_OPS = {"=", "!=", "<", "<=", ">", ">=", "*"}
TREND_STUNDEN = {0, 1, 6, 24, 168}
# Instanzen des Moduls „Kalender“ (schnittstelle-kacheln-2.md 3.1)
KALENDER = [{"id": 23456, "name": "Familie"}, {"id": 23461, "name": "Müllabfuhr"}]
# Instanzen des Symcon-Moduls „Spotify“ mit Favoriten aus dem Profil (schnittstelle-kacheln-4.md 2, 10)
SPOTIFY = [{"id": 34567, "name": "Spotify", "favoriten": [
    {"uri": "spotify:playlist:37i9dQZF1DXcBWIGoYBM5M", "name": "Today's Top Hits"},
    {"uri": "spotify:playlist:37i9dQZF1DX4sWSpwq3LiO", "name": "Peaceful Piano"},
    {"uri": "spotify:album:1GbtB4zTqAsyfZEsm1RZfx", "name": "A Night at the Opera"},
    {"uri": "spotify:show:4rOoJ6Egrf8K2IrywzwOMk", "name": "Podcast"},
]}]
SPOTIFY_MAX_FAV = 12
# Instanzen des Moduls „Wetter (Open-Meteo)“ (schnittstelle-kacheln-6.md 3); „Ferienhaus“ ohne Abruf (jetzt: null)
WETTER = [{"id": 45678, "name": "Wetter Zuhause"}, {"id": 45683, "name": "Wetter Ferienhaus"}]
WETTER_OHNE_DATEN = {45683}
WETTER_MAX_TAGE = 7
# Open-Meteo-Antwort (current/daily wie in Wetter/module.php abgefragt), Werte einer echten Antwort nachgebildet;
# die Tage werden ab heute gezaehlt
OPEN_METEO = {
    "current": {"temperature_2m": 0.4, "apparent_temperature": -2.6, "relative_humidity_2m": 100,
                "weather_code": 45, "is_day": 0, "precipitation": 0.0, "wind_speed_10m": 6.1},
    "daily": {"weather_code": [61, 80, 2, 95, 3, 77, 71],
              "temperature_2m_max": [7.2, 6.8, 7.1, 4.1, 2.8, 0.9, 3.5],
              "temperature_2m_min": [0.1, 0.2, 1.3, 0.6, -0.6, -0.3, 0.1],
              "precipitation_probability_max": [100, 100, 9, 74, 30, 26, 31],
              "precipitation_sum": [1.1, 8.9, 0.0, 3.0, 0.3, 0.6, 0.3]},
}
# Variablen in diesen Räumen gelten als nicht archiviert (verlauf -> Fehler)
NICHT_ARCHIVIERT = {"Hobbyraum", "Vorratsraum"}
# Diagramme (schnittstelle-kacheln-3.md 3): Zeitraum -> (Anzahl, Intervall s) fuer balken / linie
DIAGRAMM_RASTER = {
    "6h": {"balken": (24, 900), "linie": (72, 300)},
    "heute": {"balken": (24, 3600), "linie": (96, 900)},
    "24h": {"balken": (24, 3600), "linie": (96, 900)},
    "48h": {"balken": (48, 3600), "linie": (96, 1800)},
    "7d": {"balken": (7, 86400), "linie": (84, 7200)},
    "30d": {"balken": (30, 86400), "linie": (90, 28800)},
}
KOPF_FELDER_BOOL = ("zeigen", "titel", "uhr", "sekunden", "datum", "wochentag", "wlan")
# Kleines festes Test-JPEG (192 x 108, Baseline) fuer ?kamera=… – ohne Pillow im Testserver
TEST_JPEG = base64.b64decode(
    "/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAA0JCgsKCA0LCgsODg0PEyAVExISEyccHhcgLikxMC4pLSwzOko+MzZGNywtQFdBRkxO"
    "UlNSMj5aYVpQYEpRUk//2wBDAQ4ODhMREyYVFSZPNS01T09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09P"
    "T09PT09PT0//wAARCABsAMADASIAAhEBAxEB/8QAGgABAQACAwAAAAAAAAAAAAAAAAEDBAIFBv/EADwQAAIBAwAGBQgJBAMAAAAA"
    "AAABAgMEEQUSEyExkUFRUqGzFSIzNGFzg7EGFCMyQlWi0dIkNUNTYnTB/8QAGgEAAgMBAQAAAAAAAAAAAAAAAAECBAUDBv/EACYR"
    "AAICAQMEAgIDAAAAAAAAAAABAhEDBCFRBRITMTJBIpEzYXH/2gAMAwEAAhEDEQA/AOgpwdSahFxTbwtaSiub3G69E3kZSTVBOMFU"
    "l/UU90XjDfndOsuZonc07u1lcXOvOk4VLKjSW1U9VyiqWU9Xf+F8j0E5SXoppI0aej7mprakYSw3HdUj5zSy1Hf5z4cM8TnT0Xd1"
    "I0pQVGSrT1IYr08ylu3Yzx85czata9rTTp1q9CVBVXKVJU5vdhb6cmsp7sb2uC4nDR91Qo+TNpPGwvXVqbm9WP2e/wDS+RBzn9B2"
    "o1p2FzTpSquEZU4x1nOFSMljKXFPrlHd7SRsriV5O01Eq1NyUouaSWqm5b28bsM7Grd2cdG1bek6UZypSX2O01JN1KbX39+cRlno"
    "3IVKlp5aurpXtF0rh3GGozzHXjNLPm9bXDIlklXrkTijrK9vVt3HaxWJLMZRkpJr2NbmYzaup0o2lC1pVFV2cpzlNJpZlqrCyk/w"
    "95qk1JtbkGgUFHYqBSFOWXNDGrkyeLBPK6ggUhyI4s8MquLHm088LqaBSFOlnCgUFFYqBSFCxUCnp9D6Kp29KNe4ipVpJNKS+509"
    "PSdpOEKkHCpCM4vipLKZiZutwhk7YxtL7sv4+nSlG26PClOx0xo1WVVTpZdGo93/ABfVn5HXGphzwzQU4emUcmKWOTjL2dcUAtWW"
    "6KAUVioFAFYqKAUTlW7F23sgUJFM7P1BR2x7/wBmjg6e5flk2XAABlTnKbuTs14Y4wXbFUgMgCjJxdxdMJwjNdslaOSeTkYyqWOJ"
    "p4dfe2T9mRqOmtfli/RzKRb+BTQUk1aMpxadMoBRWRo93TnGpTjUg8xmlJPrTOR5XRelqlktlUi6lFvhnfHrx+x2U/pDbKDdOjVl"
    "LoUsJc8s8lm6ZnhPtgrX0zbx6zHKNydMfSWcVZ0qbfnSqZS9iTz80ecM11c1buu61aWZPo6EupGI9DosD0+FQb3MnU5PLkckdcUh"
    "S/Z3oFBQsVApCisVFCBSLp+wVrdG5oqEal7qzipR2VV4aysqnJrvMuzp9iPI4aI9f+DV8ORlMnXJKargvaaUu12zjs6fYjyGzp9i"
    "PI5Aolm2cdnT7EeQ2dPsR5HIAFs47On2I8hpCnThC01IRjrUW3hYy9ea/wDEci6S9HZe4fiTLejSeTcraqUlDZmikikKaqpejMdv"
    "2UAoWRoFIUViooBQsVHXFIU6WXqBQUVioFIULFQKAKxUb2iPXvg1fDkZTFoj174NXw5GUy9d81/hb03xYAPP+Urz/d+lfsVFGzu5"
    "UegB5/ylef7v0r9jvLeTnbUpyeZSgm37cA4tApJmQukvR2XuH4kyF0j6Oy9w/EmWNJ/IcNT8DSKQpp2Z9AoKKxUCkKKxUCgorFR1"
    "wBSXlhyi9sCkyi5QvLDkWxQTKLldYeWHIilOOsusususXljyKjf0R698Gr4cjIYtESTv9z/w1fDkZShq5KUk0WcHpg8oerPKHDGd"
    "MgPTWnqdH3cfkeZPTWnqdH3cfkOYoGUukfR2XuH4kyDSc4xhZJvH2D8SZPTNKdshqPgagOG1h2u4u1h2u4veSPJSo5lMe2p9ruLt"
    "qfa7g8keRdpkBj21PtdxdvT7XcxeSPIu1mQpi29LtdzLt6Xa7mLyR5F2s0gAUTsAAAAAAAAAAb2hv7h8Gt4cjZOvs7mVpcKtCEJt"
    "KUdWecNNNPg0+DNryqvy+051P5ias74siitzMeUPS+VV+X2nOp/M6b6pT65cwiqJSyxZpnprT1Oj7uPyOl+qU+uXM7ajpFUaFOkr"
    "G2lqRUdaTqZeFxeJDkrCOWKNkw6Y4WX/AF34kx5VX5fac6n8zXvbyV5Om5UqdNU4akYwzjGW+lt8WyMY0LJkUlSNYAEiuAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAf/9k="
)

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
        R("Rollladen Terrasse", 45), R("Rollladen Fenster", 60), FENSTER("Terrassentür", sym="door-open"), FENSTER(),
        *heizraum(21.5, 20.8, 46, 35), STECKDOSE("Fernseher", True, "tv"), LEISTUNG("Leistung Medienecke", 142, "tv"),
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
                # Archiv (schnittstelle-kacheln-3.md 3.5): Zaehler = Aggregation „Zähler“
                "zaehler": profil == "~Electricity", "archiviert": raum not in NICHT_ARCHIVIERT,
            })
    for ordner, name, symbol in SKRIPTE:
        objekte.append({
            "id": neue_id(), "objekt": "skript", "name": name,
            "pfad": f"Skripte / {ordner} / {name}", "raum": ordner,
            "vtyp": -1, "profil": "", "aktion": True, "art": "skript", "symbol": symbol,
            "_wert": None, "min": 0, "max": 100, "zaehler": False, "archiviert": False,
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

def kategorien_erzeugen(objekte):
    """Kategorienbaum aus den Pfaden der Objekte (alles ausser dem letzten Pfadteil = Kategorie);
    setzt je Objekt "kat" = IDs aller Kategorien darueber (von aussen nach innen)."""
    kat = {}
    naechste = [10000]

    def hole(teile):
        pfad = " / ".join(teile)
        if pfad not in kat:
            eltern = hole(teile[:-1])["id"] if len(teile) > 1 else 0
            naechste[0] += 7
            kat[pfad] = {"id": naechste[0], "name": teile[-1], "pfad": pfad, "eltern": eltern}
        return kat[pfad]

    # leere Kategorie, damit sichtbar ist, dass wirklich alle Ordner kommen
    hole(["Haus", "Archiv"])
    for o in objekte:
        teile = o["pfad"].split(" / ")[:-1]
        o["kat"] = [hole(teile[:i])["id"] for i in range(1, len(teile) + 1)]
    return sorted(kat.values(), key=lambda k: k["pfad"].casefold())


SPERRE = threading.Lock()
OBJEKTE = bibliothek_erzeugen()
KATEGORIEN = kategorien_erzeugen(OBJEKTE)
NACH_ID = {o["id"]: o for o in OBJEKTE}
ZUFALL = random.Random()


def finde(raum, name):
    for o in OBJEKTE:
        if o["raum"] == raum and o["name"] == name:
            return o
    raise KeyError(f"{raum}/{name}")


def kachel(seite, x, y, raum, name, typ, b=1, h=1, text=None, symbol=None, symbol_aktiv="", farbe=-1, farbe_aktiv=-1,
           optionen=None):
    o = finde(raum, name)
    ist_skript = o["objekt"] == "skript"
    return {
        "seite": seite, "x": x, "y": y, "b": b, "h": h, "typ": typ,
        "text": text if text is not None else o["name"],
        "variable": 0 if ist_skript else o["id"], "skript": o["id"] if ist_skript else 0,
        "symbol": symbol if symbol is not None else o["symbol"], "symbol_aktiv": symbol_aktiv,
        "farbe": farbe, "farbe_aktiv": farbe_aktiv, "min": o["min"], "max": o["max"],
        "optionen": optionen or {},
    }


def freie_kachel(seite, x, y, typ, text, b=1, h=1, symbol="", farbe=-1, optionen=None, variable=0):
    return {
        "seite": seite, "x": x, "y": y, "b": b, "h": h, "typ": typ, "text": text,
        "variable": variable, "skript": 0, "symbol": symbol, "symbol_aktiv": "",
        "farbe": farbe, "farbe_aktiv": -1, "min": 0, "max": 100, "optionen": optionen or {},
    }


def quelle(rolle, raum, name, einheit, umkehren=False, farbe=-1, art=None):
    faktor = {"kW": 1000, "kWh": 1000, "m3": 1000}.get(einheit, 1)
    if art is None:
        art = "zaehler" if einheit in ("Wh", "kWh", "l", "m3") else ("wert" if einheit == "%" else "leistung")
    return {"rolle": rolle, "variable": finde(raum, name)["id"], "art": art, "einheit": einheit,
            "faktor": faktor, "umkehren": umkehren, "farbe": farbe}


def energie_seite(seite, pos):
    """Kacheln der Beispielseite „Energie & Termine“; pos: Name -> (x, y)."""
    aussen = finde("Garten", "Außentemperatur")
    return [
        freie_kachel(seite, *pos["energie"], "energie", "Energie", b=2, h=2, optionen={"energie": {
            "modus": "leistung", "umschalten": True, "schwelle_w": 10, "quellen": [
                quelle("pv", "Energie", "PV-Erzeugung", "W", farbe=0xF5BF3D),
                quelle("netz", "Energie", "Einspeisung", "W", umkehren=True),
                quelle("akku", "Energie", "Batterie Ladeleistung", "W", umkehren=True),
                quelle("akku_soc", "Energie", "Batterie Ladestand", "%"),
                quelle("haus", "Energie", "Hausverbrauch", "W"),
                quelle("netz_bezug", "Energie", "Zählerstand Bezug", "kWh"),
                quelle("netz_einsp", "Energie", "Zählerstand Einspeisung", "kWh"),
            ]}}),
        freie_kachel(seite, *pos["balken"], "balken", "Strom heute", b=2, h=1, optionen={"energie": {
            "ansicht": "strom", "quellen": [
                quelle("netz_bezug", "Energie", "Zählerstand Bezug", "kWh"),
                quelle("pv", "Energie", "PV Ertrag heute", "kWh"),
                quelle("netz_einsp", "Energie", "Zählerstand Einspeisung", "kWh"),
            ]}}),
        freie_kachel(seite, *pos["kalender"], "kalender", "Termine", b=2, h=1, symbol="calendar-days",
                     optionen={"kalender": {"instanz": KALENDER[0]["id"], "tage": 7, "max": 6}}),
        freie_kachel(seite, *pos["frei"], "frei", "Außen", symbol="temperature-half", variable=aussen["id"], optionen={
            "zeile2": "Garten",
            "zustaende": [
                {"op": "<", "wert": "5", "text": "{wert} – kalt", "farbe": 0x3498DB, "symbol": "snowflake"},
                {"op": ">=", "wert": "25", "text": "{wert} – warm", "farbe": 0xE74C3C, "symbol": "temperature-full"},
                {"op": "*", "wert": "", "text": "", "farbe": -1, "symbol": ""},
            ],
            "trend": {"stunden": 24}}),
        freie_kachel(seite, *pos["frei2"], "frei", "Willkommen", symbol="house", farbe=0x34495E,
                     optionen={"zeile2": "Familie Muster"}),
    ]


def diagramm_seite(seite, pos):
    """Kacheln der Beispielseite „Diagramme“ (balken 2 x 1, linie 2 x 1, kamera 2 x 2); pos: Name -> (x, y)."""
    return [
        freie_kachel(seite, *pos["balken"], "balken", "Strom", b=2, h=1, optionen={"diagramm": {
            "zeitraum": "24h", "gestapelt": False, "legende": True, "reihen": [
                {"variable": finde("Energie", "PV Ertrag heute")["id"], "name": "PV", "farbe": -1, "art": "zaehler"},
                {"variable": finde("Energie", "Zählerstand Bezug")["id"], "name": "Bezug", "farbe": -1, "art": "zaehler"},
            ]}}),
        freie_kachel(seite, *pos["linie"], "linie", "Temperaturen", b=2, h=1, optionen={"diagramm": {
            "zeitraum": "48h", "gestapelt": False, "legende": True, "reihen": [
                {"variable": finde("Garten", "Außentemperatur")["id"], "name": "Außen", "farbe": -1, "art": "wert"},
                {"variable": finde("Wohnzimmer", "Temperatur")["id"], "name": "Wohnen", "farbe": 0xE74C3C, "art": "wert"},
            ]}}),
        freie_kachel(seite, *pos["kamera"], "kamera", "Haustür", b=2, h=2, symbol="camera", optionen={"kamera": {
            "url": "http://192.168.2.20:1984/api/frame.jpeg?src=haustuer", "benutzer": "", "passwort": "",
            "intervall": 10, "vollbild_intervall": 2}}),
    ]


def werte_kachel(seite, x, y, b=2, h=1):
    """Werte-Kachel (schnittstelle-kacheln-5.md) mit 3 belegten Reihen und einer leeren."""
    def reihe(raum, name, anzeige="", symbol="", farbe=-1):
        return {"variable": finde(raum, name)["id"], "name": anzeige, "symbol": symbol, "farbe": farbe}
    return freie_kachel(seite, x, y, "werte", "Klima", b=b, h=h, optionen={"werte": {"reihen": [
        reihe("Garten", "Außentemperatur", "Außen", "temperature-half", 0x7DD3FC),
        reihe("Wohnzimmer", "Temperatur", "Wohnzimmer", "couch"),
        reihe("Bad", "Luftfeuchtigkeit", "", "droplet"),
        {"variable": 0, "name": "", "symbol": "", "farbe": -1},
    ]}})


def musik_seite(seite, pos):
    """Kacheln der Beispielseite „Musik“: spotify (2 x 2 bzw. 2 x 1) und Spotify-Favoriten; pos: Name -> (x, y)."""
    inst = SPOTIFY[0]["id"]
    favs = SPOTIFY[0]["favoriten"]
    kacheln = [
        freie_kachel(seite, *pos["spotify"], "spotify", "", b=2, h=2, symbol="music", optionen={"spotify": {
            "instanz": inst, "intervall": 5, "cover": True, "favoriten": []}}),
        freie_kachel(seite, *pos["fav1"], "spotify_fav", favs[0]["name"], symbol="music", optionen={"spotify": {
            "instanz": inst, "uri": favs[0]["uri"], "name": favs[0]["name"]}}),
        freie_kachel(seite, *pos["fav2"], "spotify_fav", favs[1]["name"], symbol="music", optionen={"spotify": {
            "instanz": inst, "uri": favs[1]["uri"], "name": favs[1]["name"]}}),
    ]
    if "klein" in pos:
        kacheln.append(freie_kachel(seite, *pos["klein"], "spotify", "", b=2, h=1, symbol="music", optionen={"spotify": {
            "instanz": inst, "intervall": 10, "cover": True, "favoriten": favs[:2]}}))
    return kacheln


def wetter_seite(seite, pos):
    """Kacheln der Beispielseite „Wetter“ (schnittstelle-kacheln-6.md 4); pos: Name -> (x, y, b, h).
    breit = 2 x 1 (5 Tage), eins = 1 x 1, hoch = 1 x 2 (höher als breit), gross = 2 x 2, leer = Instanz ohne Abruf."""
    inst, ohne = WETTER[0]["id"], WETTER[1]["id"]
    texte = {"breit": "", "eins": "", "hoch": "Vorhersage", "gross": "Wetter", "leer": "Ferienhaus"}
    tage = {"breit": 5, "eins": 0, "hoch": 5, "gross": 7, "leer": 3}
    kacheln = []
    for name, (x, y, b, h) in pos.items():
        kacheln.append(freie_kachel(seite, x, y, "wetter", texte[name], b=b, h=h, symbol="cloud-sun", optionen={
            "wetter": {"instanz": ohne if name == "leer" else inst, "tage": tage[name]}}))
    return kacheln


# schnittstelle-kacheln-7.md: Rollo, Heizung, Gehe zu Seite
def rollo_kachel(seite, x, y, raum, name, text="Rollladen", b=1, h=1):
    """Rollo (2.1): Zustand = Rollladen-Variable, Steuerung ueber dieselbe Variable (ziel 0), hoch 0 / runter 100;
    variable = zustand (wie Modul gespiegelt)."""
    vid = finde(raum, name)["id"]
    return freie_kachel(seite, x, y, "rollo", text, b=b, h=h, symbol="bars-staggered", variable=vid, optionen={"rollo": {
        "zustand": vid, "ziel": 0, "hoch": "0", "runter": "100", "skript": 0}})


def heizung_kachel(seite, x, y, raum, text="Heizung", b=1, h=1):
    """Heizung (3.1): Soll/Ist des Raums, Bereich 5-30 in 0,5er-Schritten."""
    return freie_kachel(seite, x, y, "heizung", text, b=b, h=h, optionen={"heizung": {
        "soll": finde(raum, "Solltemperatur")["id"], "ist": finde(raum, "Temperatur")["id"],
        "min": 5, "max": 30, "schritt": 0.5}})


def seite_kachel(seite, x, y, ziel, text="", symbol="arrow-right"):
    """Gehe zu Seite (4.1): Text leer = Name der Zielseite."""
    return freie_kachel(seite, x, y, "seite", text, symbol=symbol, optionen={"seite": {"ziel": ziel}})


LAYOUT = {
    "seiten": [
        {"name": "Start", "spalten": 2, "zeilen": 5},
        {"name": "Licht", "spalten": 3, "zeilen": 4},
        {"name": "Energie", "spalten": 2, "zeilen": 4},
        {"name": "Energie & Termine", "spalten": 2, "zeilen": 5},
        {"name": "Diagramme", "spalten": 2, "zeilen": 4},
        {"name": "Musik", "spalten": 2, "zeilen": 4},
        {"name": "Wetter", "spalten": 2, "zeilen": 5},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        rollo_kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse"),
        heizung_kachel(0, 0, 1, "Wohnzimmer"),
        kachel(0, 1, 1, "Garten", "Außentemperatur", "anzeige", text="Außen"),
        kachel(0, 0, 2, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 1, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        werte_kachel(0, 0, 3),
        seite_kachel(0, 0, 4, 1),
        seite_kachel(0, 1, 4, 6, text="Wetter", symbol="cloud-sun"),
        kachel(1, 0, 0, "Küche", "Deckenlicht", "schalter", text="Küche"),
        kachel(1, 1, 0, "Esszimmer", "Pendelleuchte", "dimmer", text="Esstisch"),
        kachel(1, 2, 0, "Flur", "Deckenlicht", "schalter", text="Flur"),
        kachel(1, 0, 1, "Garten", "Gartenbeleuchtung", "schalter", b=2, text="Garten", farbe_aktiv=0x4caf50),
        kachel(2, 0, 0, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(2, 0, 1, "Energie", "Hausverbrauch", "anzeige", text="Verbrauch"),
        kachel(2, 1, 1, "Energie", "Batterie Ladestand", "anzeige", text="Speicher"),
        *energie_seite(3, {"energie": (0, 0), "balken": (0, 2), "kalender": (0, 3), "frei": (0, 4), "frei2": (1, 4)}),
        *diagramm_seite(4, {"balken": (0, 0), "linie": (0, 1), "kamera": (0, 2)}),
        *musik_seite(5, {"spotify": (0, 0), "fav1": (0, 2), "fav2": (1, 2), "klein": (0, 3)}),
        *wetter_seite(6, {"breit": (0, 0, 2, 1), "eins": (0, 1, 1, 1), "hoch": (1, 1, 1, 2), "leer": (0, 2, 1, 1),
                          "gross": (0, 3, 2, 2)}),
    ],
}

# Beispiel-Layout fuer das quadratische 4-Zoll-Display (720 x 720)
LAYOUT_LCD4B = {
    "seiten": [
        {"name": "Start", "spalten": 3, "zeilen": 4},
        {"name": "Licht", "spalten": 2, "zeilen": 2},
        {"name": "Energie", "spalten": 4, "zeilen": 4},
        {"name": "Energie & Termine", "spalten": 4, "zeilen": 4},
        {"name": "Diagramme", "spalten": 4, "zeilen": 4},
        {"name": "Musik", "spalten": 3, "zeilen": 3},
        {"name": "Wetter", "spalten": 3, "zeilen": 3},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        rollo_kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse"),
        heizung_kachel(0, 2, 0, "Wohnzimmer"),
        kachel(0, 0, 1, "Garten", "Außentemperatur", "anzeige", b=2, text="Außen"),
        seite_kachel(0, 0, 3, 1),
        kachel(0, 2, 1, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 0, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        werte_kachel(0, 1, 2),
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
        *energie_seite(3, {"energie": (0, 0), "balken": (2, 0), "kalender": (2, 1), "frei": (0, 2), "frei2": (1, 2)}),
        *diagramm_seite(4, {"balken": (0, 0), "linie": (2, 0), "kamera": (0, 1)}),
        *musik_seite(5, {"spotify": (0, 0), "fav1": (2, 0), "fav2": (2, 1), "klein": (0, 2)}),
        *wetter_seite(6, {"breit": (0, 0, 2, 1), "eins": (2, 0, 1, 1), "gross": (0, 1, 2, 2), "hoch": (2, 1, 1, 2)}),
    ],
}

# Beispiel-Layout fuer Querformat (lcd7/lcd8/lcd10, Standard; z. B. 1280 x 800)
LAYOUT_QUER = {
    "seiten": [
        {"name": "Start", "spalten": 4, "zeilen": 4},
        {"name": "Licht", "spalten": 5, "zeilen": 3},
        {"name": "Energie", "spalten": 4, "zeilen": 2},
        {"name": "Energie & Termine", "spalten": 4, "zeilen": 3},
        {"name": "Diagramme", "spalten": 4, "zeilen": 3},
        {"name": "Musik", "spalten": 4, "zeilen": 3},
        {"name": "Wetter", "spalten": 4, "zeilen": 3},
    ],
    "kacheln": [
        kachel(0, 0, 0, "Wohnzimmer", "Deckenlicht", "schalter", text="Wohnzimmer"),
        rollo_kachel(0, 1, 0, "Wohnzimmer", "Rollladen Terrasse"),
        heizung_kachel(0, 2, 0, "Wohnzimmer"),
        kachel(0, 3, 0, "Garten", "Außentemperatur", "anzeige", h=2, text="Außen"),
        kachel(0, 0, 1, "Energie", "PV-Erzeugung", "anzeige", b=2, text="PV-Anlage", farbe=0x2a3a2a),
        kachel(0, 2, 1, "Flur", "Haustür", "anzeige", symbol_aktiv="door-open", symbol="door-closed"),
        kachel(0, 0, 2, "Szenen", "Alles aus", "taster", farbe=0x5a2a2a),
        kachel(0, 1, 2, "Szenen", "Gute Nacht", "taster"),
        kachel(0, 2, 2, "Szenen", "Kino", "taster"),
        kachel(0, 3, 2, "Garten", "Gartenbeleuchtung", "schalter", text="Garten", farbe_aktiv=0x4caf50),
        werte_kachel(0, 0, 3),
        seite_kachel(0, 2, 3, 1),
        seite_kachel(0, 3, 3, 6, text="Wetter", symbol="cloud-sun"),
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
        *energie_seite(3, {"energie": (0, 0), "balken": (2, 0), "kalender": (2, 1), "frei": (0, 2), "frei2": (1, 2)}),
        *diagramm_seite(4, {"balken": (0, 0), "linie": (2, 0), "kamera": (0, 1)}),
        *musik_seite(5, {"spotify": (0, 0), "fav1": (2, 0), "fav2": (3, 0), "klein": (2, 1)}),
        *wetter_seite(6, {"breit": (0, 0, 2, 1), "eins": (2, 0, 1, 1), "leer": (3, 0, 1, 1), "gross": (0, 1, 2, 2),
                          "hoch": (2, 1, 1, 2)}),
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

# Kopfzeile (schnittstelle-kacheln-3.md 4.1), gilt fuer alle Seiten
KOPF = {"zeigen": True, "titel": True, "temperatur": finde("Garten", "Außentemperatur")["id"], "uhr": True,
        "sekunden": False, "datum": False, "wochentag": False, "wlan": True, "text": 0}

# ---------------------------------------------------------------------------
# Validierung (wie Schnittstelle)
# ---------------------------------------------------------------------------


def ist_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def ist_zahl(v):
    return (isinstance(v, (int, float))) and not isinstance(v, bool)


def optionen_pruefen(i, opt, typ, warnungen, seiten_anzahl=1):
    """Feld optionen einer Kachel (schnittstelle-kacheln-2.md 2 und 3.4) -> (optionen, None) oder (None, Fehler)."""
    if opt is None:
        opt = {}
    if not isinstance(opt, dict):
        return None, f"Kachel {i}: „optionen“ muss ein Objekt sein"
    z2 = opt.get("zeile2", "")
    if not isinstance(z2, str) or len(z2) > 47:
        return None, f"Kachel {i}: „Zeile 2“ muss Text mit höchstens 47 Zeichen sein"
    regeln = opt.get("zustaende", [])
    if not isinstance(regeln, list) or len(regeln) > 8:
        return None, f"Kachel {i}: höchstens 8 Zustände erlaubt"
    for n, r in enumerate(regeln, 1):
        if not isinstance(r, dict) or r.get("op") not in ZUSTAND_OPS:
            return None, f"Kachel {i}, Zustand {n}: ungültige Bedingung"
        for feld in ("wert", "text", "symbol"):
            if not isinstance(r.get(feld, ""), str):
                return None, f"Kachel {i}, Zustand {n}: „{feld}“ muss Text sein"
        f = r.get("farbe", -1)
        if not ist_int(f) or not -1 <= f <= 0xFFFFFF:
            return None, f"Kachel {i}, Zustand {n}: „farbe“ muss -1 oder 0xRRGGBB sein"
    if "trend" in opt:
        t = opt["trend"]
        if not isinstance(t, dict) or t.get("stunden", 0) not in TREND_STUNDEN:
            return None, f"Kachel {i}: Trend muss 0, 1, 6, 24 oder 168 Stunden sein"
    if typ == "kalender" or "kalender" in opt:
        kal = opt.get("kalender") or {}
        inst = kal.get("instanz", 0) if isinstance(kal, dict) else 0
        if typ == "kalender" and not any(k["id"] == inst for k in KALENDER):
            return None, f"Kachel {i}: Kalender-Instanz {inst} fehlt"
        if not isinstance(kal, dict):
            return None, f"Kachel {i}: „kalender“ muss ein Objekt sein"
        tage, anzahl = kal.get("tage", 7), kal.get("max", 6)
        if not ist_int(tage) or not ist_int(anzahl) or not 1 <= tage <= 31 or not 1 <= anzahl <= 20:
            return None, f"Kachel {i}: Kalender: Tage 1–31, Termine 1–20"
    if "energie" in opt:
        e = opt["energie"]
        if not isinstance(e, dict) or not isinstance(e.get("quellen", []), list):
            return None, f"Kachel {i}: „energie“ ungültig"
        for q in e.get("quellen", []):
            v = q.get("variable", 0) if isinstance(q, dict) else None
            if not ist_int(v) or v < 0:
                return None, f"Kachel {i}: Energie-Quelle ungültig"
            if v > 0 and v not in NACH_ID:
                warnungen.append(f"Kachel {i}: Variable #{v} der Rolle „{q.get('rolle')}“ fehlt")
    if typ in ("balken", "linie") or "diagramm" in opt:
        d = opt.get("diagramm") or {}
        if not isinstance(d, dict) or d.get("zeitraum", "24h") not in DIAGRAMM_RASTER:
            return None, f"Kachel {i}: Diagramm-Zeitraum ungültig (6h, heute, 24h, 48h, 7d, 30d)"
        reihen = d.get("reihen", [])
        if not isinstance(reihen, list) or len(reihen) > 4:
            return None, f"Kachel {i}: höchstens 4 Diagramm-Reihen erlaubt"
        for n, r in enumerate(reihen, 1):
            v = r.get("variable", 0) if isinstance(r, dict) else None
            f = r.get("farbe", -1) if isinstance(r, dict) else None
            if not ist_int(v) or v < 0 or not ist_int(f) or not -1 <= f <= 0xFFFFFF \
                    or not isinstance(r.get("name", ""), str) or r.get("art", "wert") not in ("zaehler", "wert"):
                return None, f"Kachel {i}, Reihe {n}: ungültig"
            if v > 0 and v not in NACH_ID:
                warnungen.append(f"Kachel {i}: Variable #{v} der Reihe {n} fehlt")
            elif v > 0 and NACH_ID[v]["raum"] in NICHT_ARCHIVIERT:
                warnungen.append(f"Kachel {i}: Variable #{v} der Reihe {n} wird nicht archiviert")
        if typ in ("balken", "linie") and not any(isinstance(r, dict) and r.get("variable", 0) > 0 for r in reihen):
            warnungen.append(f"Kachel {i}: Diagramm ohne Variable")
    if typ == "werte":
        # schnittstelle-kacheln-5.md 2: immer 4 Reihen; keine Zustaende/Trend (wie Modul verworfen)
        w = opt.get("werte") or {}
        reihen = w.get("reihen", []) if isinstance(w, dict) else None
        if not isinstance(reihen, list) or len(reihen) > 4:
            return None, f"Kachel {i}: höchstens 4 Werte erlaubt"
        liste, belegt = [], 0
        for n, r in enumerate(reihen, 1):
            if not isinstance(r, dict):
                return None, f"Kachel {i}, Wert {n}: ungültig"
            v, f = r.get("variable", 0), r.get("farbe", -1)
            name, sym = r.get("name", ""), r.get("symbol", "")
            if not ist_int(v) or v < 0 or not ist_int(f) or not -1 <= f <= 0xFFFFFF                     or not isinstance(name, str) or len(name) > 47 or not isinstance(sym, str) or len(sym) > 63:
                return None, f"Kachel {i}, Wert {n}: ungültig"
            if v > 0 and v not in NACH_ID:
                warnungen.append(f"Kachel {i}, Wert {n}: Die Variable #{v} gibt es nicht (mehr).")
            elif v > 0:
                belegt += 1
            liste.append({"variable": v, "name": name, "symbol": sym, "farbe": f})
        while len(liste) < 4:
            liste.append({"variable": 0, "name": "", "symbol": "", "farbe": -1})
        if not belegt:
            warnungen.append(f"Kachel {i}: keine Variable zugeordnet")
        opt = {k: v for k, v in opt.items() if k not in ("zustaende", "trend")}
        opt["werte"] = {"reihen": liste}
    elif "werte" in opt:
        opt = {k: v for k, v in opt.items() if k != "werte"}   # wie Modul: Reste nach Typwechsel verwerfen
    if typ == "kamera" or "kamera" in opt:
        c = opt.get("kamera") or {}
        if not isinstance(c, dict) or not all(isinstance(c.get(f, ""), str) for f in ("url", "benutzer", "passwort")):
            return None, f"Kachel {i}: „kamera“ ungültig"
        iv, voll = c.get("intervall", 10), c.get("vollbild_intervall", 2)
        if not ist_int(iv) or not ist_int(voll) or not 2 <= iv <= 300 or not 1 <= voll <= 30:
            return None, f"Kachel {i}: Kamera-Intervall 2–300 s, Vollbild 1–30 s"
        if typ == "kamera" and not c.get("url"):
            warnungen.append(f"Kachel {i}: Kamera ohne Adresse")
    if typ in ("spotify", "spotify_fav"):
        sp = opt.get("spotify") or {}
        if not isinstance(sp, dict) or not ist_int(sp.get("instanz", 0)) or sp.get("instanz", 0) < 0:
            return None, f"Kachel {i}: „spotify“ ungültig"
        inst = sp.get("instanz", 0)
        if inst == 0:
            warnungen.append(f"Kachel {i}: Keine Spotify-Instanz gewählt.")
        elif not any(x["id"] == inst for x in SPOTIFY):
            warnungen.append(f"Kachel {i}: #{inst} ist keine Instanz des Symcon-Moduls Spotify.")
        if typ == "spotify_fav":
            uri, name = sp.get("uri", ""), sp.get("name", "")
            if not isinstance(uri, str) or len(uri) > 256 or any(ch <= " " for ch in uri):
                return None, f"Kachel {i}: Die Spotify-URI ist ungültig"
            if not isinstance(name, str) or len(name) > 47:
                return None, f"Kachel {i}: Der Name des Favoriten ist ungültig"
            if not uri:
                warnungen.append(f"Kachel {i}: Kein Spotify-Favorit (URI) gewählt.")
            opt = {**opt, "spotify": {"instanz": inst, "uri": uri, "name": name}}
        else:
            iv, cover, fav = sp.get("intervall", 5), sp.get("cover", True), sp.get("favoriten", [])
            if not ist_int(iv) or not 3 <= iv <= 60:
                return None, f"Kachel {i}: Spotify-Abfrage-Intervall: 3 bis 60 Sekunden erlaubt"
            if not isinstance(cover, bool):
                return None, f"Kachel {i}: „cover“ muss wahr oder falsch sein"
            if not isinstance(fav, list) or len(fav) > SPOTIFY_MAX_FAV:
                return None, f"Kachel {i}: höchstens {SPOTIFY_MAX_FAV} Spotify-Favoriten erlaubt"
            liste = []
            for n, f in enumerate(fav, 1):
                if not isinstance(f, dict) or not isinstance(f.get("uri", ""), str) or not isinstance(f.get("name", ""), str) \
                        or len(f.get("uri", "")) > 256 or len(f.get("name", "")) > 47:
                    return None, f"Kachel {i}, Favorit {n}: ungültig"
                if f.get("uri"):
                    liste.append({"uri": f["uri"], "name": f.get("name", "")})
            opt = {**opt, "spotify": {"instanz": inst, "intervall": iv, "cover": cover, "favoriten": liste}}
    elif "spotify" in opt:
        opt = {k: v for k, v in opt.items() if k != "spotify"}   # wie Modul: Reste nach Typwechsel verwerfen
    if typ == "wetter":
        # schnittstelle-kacheln-6.md 3: {"instanz", "tage" 0-7}; fehlende Instanz nur Warnung
        w = opt.get("wetter") or {}
        if not isinstance(w, dict):
            return None, f"Kachel {i}: Die Wetter-Angaben müssen ein Objekt sein."
        inst, tage = w.get("instanz", 0), w.get("tage", 5)
        if not ist_int(inst) or inst < 0:
            return None, f"Kachel {i}: Die Wetter-Instanz muss eine Objekt-ID sein."
        if not ist_int(tage) or not 0 <= tage <= WETTER_MAX_TAGE:
            return None, f"Kachel {i}: Wetter: 0 bis {WETTER_MAX_TAGE} Tage erlaubt (0 = nur „jetzt“)."
        if inst == 0:
            warnungen.append(f"Kachel {i}: keine Wetter-Instanz gewählt.")
        elif not any(x["id"] == inst for x in WETTER):
            warnungen.append(f"Kachel {i}: keine Wetter-Instanz – #{inst} ist keine Instanz des Moduls „Wetter (Open-Meteo)“.")
        opt = {**opt, "wetter": {"instanz": inst, "tage": tage}}
    elif "wetter" in opt:
        opt = {k: v for k, v in opt.items() if k != "wetter"}   # wie Modul: Reste nach Typwechsel verwerfen
    opt, fehler = kacheln7_pruefen(i, opt, typ, warnungen, seiten_anzahl)
    if fehler:
        return None, fehler
    return opt, None


def variable_warnen(i, wort, v, warnungen):
    """Warnung, wenn eine Objekt-ID > 0 nicht in der Bibliothek ist; gibt das Objekt zurueck."""
    if v > 0 and v not in NACH_ID:
        warnungen.append(f"Kachel {i}: {wort} #{v} fehlt")
        return None
    return NACH_ID.get(v)


def kacheln7_pruefen(i, opt, typ, warnungen, seiten_anzahl):
    """rollo / heizung / seite (schnittstelle-kacheln-7.md 2.1, 3.1, 4.1); Zustaende/Trend werden verworfen."""
    for name in ("rollo", "heizung", "seite"):
        if typ != name and name in opt:
            opt = {k: v for k, v in opt.items() if k != name}   # wie Modul: Reste nach Typwechsel verwerfen
    if typ not in ("rollo", "heizung", "seite"):
        return opt, None
    opt = {k: v for k, v in opt.items() if k not in ("zustaende", "trend")}
    roh = opt.get(typ) or {}
    if not isinstance(roh, dict):
        return None, f"Kachel {i}: „{typ}“ muss ein Objekt sein"
    if typ == "rollo":
        n = {}
        for feld in ("zustand", "ziel", "skript"):
            v = roh.get(feld, 0)
            if not ist_int(v) or v < 0:
                return None, f"Kachel {i}: Rollo: „{feld}“ muss eine Objekt-ID ≥ 0 sein"
            n[feld] = v
        for feld, std in (("hoch", "0"), ("runter", "100")):
            v = roh.get(feld, std)
            if not isinstance(v, str) or len(v) > 47:
                return None, f"Kachel {i}: Rollo: „{feld}“ muss Text mit höchstens 47 Zeichen sein"
            n[feld] = v
        zustand = variable_warnen(i, "Zustand-Variable", n["zustand"], warnungen)
        if n["zustand"] == 0:
            warnungen.append(f"Kachel {i}: Rollo ohne Zustand-Variable (Anzeige „–“)")
        skript = variable_warnen(i, "Skript", n["skript"], warnungen)
        if n["skript"] > 0:
            steuerbar = skript is not None
        else:
            ziel = variable_warnen(i, "Ziel-Variable", n["ziel"], warnungen) if n["ziel"] > 0 else zustand
            steuerbar = bool(ziel and ziel["aktion"])
        if not steuerbar:
            warnungen.append(f"Kachel {i}: Rollo nicht steuerbar (keine Variable mit Aktion, kein Skript) – Pfeile ausgegraut")
        opt["rollo"] = n
    elif typ == "heizung":
        n = {}
        for feld in ("soll", "ist"):
            v = roh.get(feld, 0)
            if not ist_int(v) or v < 0:
                return None, f"Kachel {i}: Heizung: „{feld}“ muss eine Objekt-ID ≥ 0 sein"
            n[feld] = v
        for feld in ("min", "max", "schritt"):
            v = roh.get(feld, 0)
            if not ist_zahl(v):
                return None, f"Kachel {i}: Heizung: „{feld}“ muss eine Zahl sein"
            n[feld] = v
        if n["schritt"] < 0:
            return None, f"Kachel {i}: Heizung: Schritt muss ≥ 0 sein"
        if n["min"] and n["max"] and n["max"] <= n["min"]:
            return None, f"Kachel {i}: Heizung: Max muss größer als Min sein"
        soll = variable_warnen(i, "Soll-Variable", n["soll"], warnungen)
        variable_warnen(i, "Ist-Variable", n["ist"], warnungen)
        if n["soll"] == 0:
            warnungen.append(f"Kachel {i}: Heizung ohne Soll-Variable (Anzeige „–“, nicht bedienbar)")
        elif soll and not soll["aktion"]:
            warnungen.append(f"Kachel {i}: Soll-Variable #{n['soll']} hat keine Aktion – nicht bedienbar")
        elif soll and soll["vtyp"] != 2:
            warnungen.append(f"Kachel {i}: Soll-Variable #{n['soll']} ist keine Float-Variable")
        opt["heizung"] = n
    else:
        z = roh.get("ziel", 0)
        if not ist_int(z) or z < 0:
            return None, f"Kachel {i}: Seite: „ziel“ muss ein Seitenindex ≥ 0 sein"
        if z >= seiten_anzahl:
            warnungen.append(f"Kachel {i}: Zielseite fehlt")
        opt["seite"] = {"ziel": z}
    return opt, None


def kopf_pruefen(kopf, warnungen):
    """Kopfzeilen-Einstellungen (schnittstelle-kacheln-3.md 4.1) -> (kopf, None) oder (None, Fehler)."""
    if kopf is None:
        return dict(KOPF), None
    if not isinstance(kopf, dict):
        return None, "„kopf“ muss ein Objekt sein"
    neu = {}
    for feld in KOPF_FELDER_BOOL:
        v = kopf.get(feld, KOPF.get(feld, False))
        if not isinstance(v, bool):
            return None, f"Kopfzeile: „{feld}“ muss true/false sein"
        neu[feld] = v
    for feld, wort in (("temperatur", "Temperatur"), ("text", "Text")):
        v = kopf.get(feld, 0)
        if not ist_int(v) or v < 0:
            return None, f"Kopfzeile: „{feld}“ muss eine Variablen-ID ≥ 0 sein"
        if v > 0 and v not in NACH_ID:
            warnungen.append(f"Kopfzeile: {wort}-Variable #{v} fehlt")
        neu[feld] = v
    return neu, None


def pruefen(daten):
    """Gibt (normalisierte Daten, None, warnungen) oder (None, Fehlertext, warnungen) zurueck."""
    w = []
    neu, fehler = pruefen_intern(daten, w)
    return neu, fehler, w


def pruefen_intern(daten, warnungen):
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
        opt, fehler = optionen_pruefen(i, k.get("optionen"), typ, warnungen, len(neue_seiten))
        if fehler:
            return None, fehler
        n["optionen"] = opt
        if typ == "rollo":
            n["variable"] = opt["rollo"]["zustand"]   # wie Modul: Zustand auch als Kachel-Variable (Wert wie bei anzeige)
        name = f"Kachel {i}" + (f" („{n['text']}“)" if n["text"] else "")
        for feld, wort in (("variable", "Variable"), ("skript", "Skript")):
            if n[feld] > 0 and n[feld] not in NACH_ID:
                warnungen.append(f"{name}: {wort} #{n[feld]} fehlt")
        if typ not in OHNE_VARIABLE and n["variable"] == 0:
            warnungen.append(f"{name}: keine Variable zugeordnet")
        for xx in range(x, x + b):
            for yy in range(y, y + h):
                if (s, xx, yy) in belegt:
                    return None, (f"Kachel {i} überlappt Kachel {belegt[(s, xx, yy)]} auf Seite "
                                  f"„{seite['name']}“ (Spalte {xx + 1}, Zeile {yy + 1})")
                belegt[(s, xx, yy)] = i
        neue_kacheln.append(n)
    kopf, fehler = kopf_pruefen(daten.get("kopf"), warnungen)
    if fehler:
        return None, fehler
    return {"seiten": neue_seiten, "kacheln": neue_kacheln, "kopf": kopf}, None


# ---------------------------------------------------------------------------
# Trend (api=verlauf) und Vorschau-Pakete (api=vorschau)
# ---------------------------------------------------------------------------


def verlauf(o, stunden):
    """48 Punkte 0–1000 wie im Modul (hier erzeugt): ({p, min, max}, None) oder (None, Fehler)."""
    if o["objekt"] != "variable" or o["vtyp"] == 3:
        return None, "Variable ist kein Zahlen- oder Bool-Wert"
    if o["raum"] in NICHT_ARCHIVIERT:
        return None, "Variable wird nicht archiviert"
    rnd = random.Random(o["id"] * 1000 + stunden)
    jetzt = (1.0 if o["_wert"] else 0.0) if o["vtyp"] == 0 else float(o["_wert"])
    stunde_jetzt = datetime.now().hour + datetime.now().minute / 60
    werte = []
    phase = rnd.uniform(0, 2 * math.pi)
    for i in range(48):
        t = i / 47                                   # 0 = Beginn, 1 = jetzt
        uhr = (stunde_jetzt - stunden * (1 - t)) % 24
        if o["vtyp"] == 0:
            v = 1.0 if rnd.random() < 0.35 else 0.0
        elif o["profil"] == "~Watt" and "PV" in o["name"]:
            v = max(0.0, math.sin(math.pi * (uhr - 6) / 14)) * 4200 if 6 <= uhr <= 20 else 0.0
        elif o["profil"] == "~Watt":
            v = max(0.0, jetzt * (0.6 + 0.5 * math.sin(2 * math.pi * uhr / 24 + phase)) + rnd.uniform(-60, 60))
        else:
            amp = max(abs(jetzt) * 0.08, 1.5)
            v = jetzt + amp * math.sin(2 * math.pi * (uhr - 15) / 24) + rnd.uniform(-0.15, 0.15) * amp
        werte.append(v)
    werte[-1] = jetzt
    mn, mx = min(werte), max(werte)
    p = [500] * 48 if mx - mn < 1e-9 else [int(round((v - mn) / (mx - mn) * 1000)) for v in werte]
    fmt = (lambda z: formatieren(o["profil"], int(z))) if o["vtyp"] in (0, 1) else (lambda z: formatieren(o["profil"], z))
    return {"p": p, "min": fmt(mn), "max": fmt(mx)}, None


def tagesbeginn():
    return int(time.mktime(datetime.now().replace(hour=0, minute=0, second=0, microsecond=0).timetuple()))


def quellen_werte(e):
    """Rolle -> aktueller Wert in Basiseinheit (W, Wh, l, %) aus den Beispielvariablen."""
    werte = {}
    for q in e.get("quellen") or []:
        if not isinstance(q, dict):
            continue
        o = NACH_ID.get(q.get("variable"))
        if not o or o["objekt"] != "variable" or o["vtyp"] == 3:
            continue
        f = q.get("faktor") if ist_zahl(q.get("faktor")) else 1
        w = float(o["_wert"]) * f
        werte[q.get("rolle")] = -w if q.get("umkehren") else w
    return werte


def energie_paket(modus, w):
    p = {"v": 1, "ts": int(time.time())}
    if modus == "tag":
        beispiel = {"pv": 23400, "bezug": 8200, "einsp": 15100, "laden": 3100, "entl": 2400,
                    "haus": 14800, "gas": 12300, "wasser": 412}
        rollen = {"pv": ("pv",), "bezug": ("netz", "netz_bezug"), "einsp": ("netz", "netz_einsp"),
                  "laden": ("akku", "akku_laden"), "entl": ("akku", "akku_entladen"), "haus": ("haus",),
                  "gas": ("gas",), "wasser": ("wasser",)}
        for feld, r in rollen.items():
            if any(x in w for x in r):
                p[feld] = beispiel[feld]
        if "haus" not in p and ("pv" in p or "bezug" in p):
            p["haus"] = max(0, p.get("bezug", 0) + p.get("pv", 0) + p.get("entl", 0) - p.get("einsp", 0) - p.get("laden", 0))
        pv_direkt = max(0, p.get("pv", 0) - p.get("einsp", 0) - p.get("laden", 0))
        p["r"] = [p.get("bezug", 0), pv_direkt, p.get("entl", 0)]
        if p.get("haus"):
            p["co2"] = min(100, round((pv_direkt + p.get("entl", 0)) / p["haus"] * 100))
        return p
    for rolle, feld in (("pv", "pv"), ("netz", "netz"), ("akku", "akku"), ("akku_soc", "soc"),
                        ("haus", "haus"), ("gas", "gas"), ("wasser", "wasser")):
        if rolle in w:
            p[feld] = int(round(w[rolle]))
    if "haus" not in p and any(x in p for x in ("pv", "netz", "akku")):
        p["haus"] = max(0, p.get("netz", 0) + p.get("pv", 0) + p.get("akku", 0))
    netz, pv, akku = p.get("netz", 0), p.get("pv", 0), p.get("akku", 0)
    pv_direkt = max(0, pv - max(0, -netz) - max(0, -akku))
    p["r"] = [max(0, netz), pv_direkt, max(0, akku)]
    if p.get("haus"):
        p["co2"] = min(100, round((pv_direkt + max(0, akku)) / p["haus"] * 100))
    return p


def kalender_paket(kal):
    inst = kal.get("instanz", 0)
    if not any(k["id"] == inst for k in KALENDER):
        return None, f"Kalender-Instanz {inst} fehlt"
    tage = max(1, min(31, int(kal.get("tage", 7) or 7)))
    anzahl = max(1, min(20, int(kal.get("max", 6) or 6)))
    t0 = datetime.now().replace(hour=0, minute=0, second=0, microsecond=0)
    ts = lambda d: int(time.mktime(d.timetuple()))
    beispiele = [  # (Tag, Start h:m oder None = ganztaegig, Dauer min, Titel, Ort, Farbe)
        (0, (7, 30), 30, "Frühstück mit Oma", "", -1),
        (0, (15, 0), 60, "Zahnarzt", "Praxis Dr. M.", 0x3498DB),
        (0, (19, 30), 90, "Training", "Sporthalle", 0x2ECC71),
        (1, None, 0, "Müllabfuhr Gelb", "", 0xF1C40F),
        (1, (18, 30), 90, "Elternabend", "Grundschule", -1),
        (2, (9, 0), 60, "Handwerker Heizung", "", 0xE67E22),
        (3, None, 0, "Geburtstag Lea", "", 0xE74C3C),
        (5, (10, 0), 120, "Flohmarkt", "Marktplatz", -1),
        (9, (8, 0), 30, "Auto Werkstatt", "Autohaus", -1),
    ]
    jetzt = time.time()
    termine = []
    for tag, beginn, dauer, titel, ort, farbe in beispiele:
        d = t0 + timedelta(days=tag)
        if beginn is None:
            s, e, g = ts(d), ts(d + timedelta(days=1)), True
        else:
            start = d.replace(hour=beginn[0], minute=beginn[1])
            s, e, g = ts(start), ts(start + timedelta(minutes=dauer)), False
        if e <= jetzt or s >= ts(t0 + timedelta(days=tage)):
            continue
        termine.append({"s": s, "e": e, "g": g, "ti": titel, "o": ort, "f": farbe})
    termine.sort(key=lambda t: (t["s"] > jetzt, t["s"]))
    return {"v": 1, "ts": int(jetzt), "t": termine[:anzahl]}, None


def schoene_achse(mn, mx, einheit):
    """Achse mit 3–5 Beschriftungen (wie Modul/Editor), letzte mit Einheit."""
    if mx - mn < 1e-9:
        mx = mn + (abs(mn) * 0.2 if abs(mn) > 1 else 1)
    roh = (mx - mn) / 4
    p10 = 10 ** math.floor(math.log10(roh))
    schritt = next(f * p10 for f in (1, 2, 2.5, 5, 10) if f * p10 >= roh - 1e-12)
    a, b = math.floor(mn / schritt + 1e-9) * schritt, math.ceil(mx / schritt - 1e-9) * schritt
    stellen = min(3, len(f"{schritt:.3g}".partition(".")[2]))
    txt, v = [], a
    while v <= b + schritt / 2:
        txt.append(zahl_de(0.0 if abs(v) < 1e-9 else v, stellen))
        v += schritt
    if einheit and txt:
        txt[-1] += " " + einheit
    return {"min": round(a, 3), "max": round(b, 3), "txt": txt}


def einheit_von(o):
    m = re.match(r"^-?[\d.,]+\s*(\S.*)$", formatieren(o["profil"], o["_wert"]) if o["vtyp"] != 0 else "")
    return m.group(1) if m else ""


def diagramm_paket(typ, d):
    """Paket wie MQTT <topic>/diagramm/<id> (schnittstelle-kacheln-3.md 3.3), Werte erzeugt."""
    zeitraum = d.get("zeitraum", "24h") if d.get("zeitraum") in DIAGRAMM_RASTER else "24h"
    n, dt = DIAGRAMM_RASTER[zeitraum][typ]
    jetzt = time.time()
    if zeitraum == "heute":
        t0 = tagesbeginn()
        ji = min(n - 1, int((jetzt - t0) // dt))
    elif dt >= 86400:
        t0 = int(time.mktime((datetime.now().replace(hour=0, minute=0, second=0, microsecond=0)
                              - timedelta(days=n - 1)).timetuple()))
        ji = n - 1
    else:
        t0 = int(jetzt // dt * dt - (n - 1) * dt)
        ji = n - 1
    reihen = [r for r in (d.get("reihen") or []) if isinstance(r, dict) and ist_int(r.get("variable"))
              and r["variable"] > 0][:4]
    if not reihen:
        return None, "Keine Variablen zugeordnet"
    p = {"v": 1, "t0": t0, "dt": dt, "n": n, "jetzt": ji, "r": [], "lg": []}
    g = lambda x, m, b: math.exp(-((x - m) ** 2) / b)
    for j, r in enumerate(reihen):
        o = NACH_ID.get(r["variable"])
        name = r.get("name") or (o["name"] if o else f"#{r['variable']}")
        if not o or o["objekt"] != "variable" or o["vtyp"] == 3 or o["raum"] in NICHT_ARCHIVIERT:
            p["r"].append({"w": [None] * (ji + 1), "e": ""})
            p["lg"].append(f"{name} --")
            continue
        rnd = random.Random(o["id"] * 31 + n)
        zaehler = r.get("art") == "zaehler"
        e = "kWh" if zaehler and o["profil"] in ("~Electricity", "~Watt") else einheit_von(o)
        jetzt_w = float(o["_wert"]) if o["vtyp"] != 0 else (1.0 if o["_wert"] else 0.0)
        pv = any(x in o["name"] for x in ("PV", "Einspeis"))
        w = []
        for s_ in range(ji + 1):
            ts = datetime.fromtimestamp(t0 + s_ * dt)
            std = ts.hour + ts.minute / 60 + dt / 7200
            if zaehler:
                if dt >= 86400:
                    v = (17 if pv else 12) * rnd.uniform(0.6, 1.4)
                else:
                    kw = (max(0.0, math.sin(math.pi * (std - 6) / 14)) * 3.4 if 6 <= std <= 20 else 0.0) if pv \
                        else 0.3 + 0.9 * g(std, 7, 2) + 0.7 * g(std, 12.5, 3) + 1.4 * g(std, 19, 4)
                    v = kw * dt / 3600 * rnd.uniform(0.85, 1.15)
            elif o["profil"] == "~Watt":
                v = (max(0.0, math.sin(math.pi * (std - 6) / 14)) * 4200 if 6 <= std <= 20 else 0.0) if pv \
                    else max(0.0, jetzt_w * (0.6 + 0.5 * math.sin(2 * math.pi * std / 24)) + rnd.uniform(-60, 60))
            else:
                amp = max(abs(jetzt_w) * 0.08, 1.5)
                v = jetzt_w + amp * math.sin(2 * math.pi * (std - 15) / 24) + rnd.uniform(-0.3, 0.3) * amp
            w.append(round(v, 3))
        p["r"].append({"w": w, "e": e})
        if zaehler:
            summe = sum(w)
            p["lg"].append(f"{name} {zahl_de(summe, 1 if summe < 100 else 0)} {e}".strip())
        else:
            p["lg"].append(f"{name} {formatieren(o['profil'], o['_wert'])}")
    werte = [v for r in p["r"] for v in r["w"] if v is not None]
    if typ == "balken" and d.get("gestapelt"):
        summen = [sum(max(0.0, r["w"][i]) for r in p["r"] if i < len(r["w"]) and r["w"][i] is not None)
                  for i in range(ji + 1)]
        mn, mx = 0.0, max(summen or [1.0])
    else:
        mn, mx = min(werte or [0.0]), max(werte or [1.0])
        if typ == "balken":
            mn = min(0.0, mn)
    p["y"] = schoene_achse(mn, mx, next((r["e"] for r in p["r"] if r["e"]), ""))
    return p, None


def vorschau(k):
    if not isinstance(k, dict):
        return None, "Ungültige Kachel"
    typ, opt = k.get("typ"), k.get("optionen") or {}
    if not isinstance(opt, dict):
        return None, "„optionen“ muss ein Objekt sein"
    if typ in ("balken", "linie"):
        d = opt.get("diagramm")
        if not isinstance(d, dict):
            return None, "„diagramm“ fehlt (alte Energie-Balken wandelt der Editor beim Laden um)"
        return diagramm_paket(typ, d)
    if typ == "energie":
        e = opt.get("energie") or {}
        w = quellen_werte(e)
        if not w:
            return None, "Keine Quellen zugeordnet"
        return energie_paket(e.get("modus", "leistung"), w), None
    if typ == "kalender":
        return kalender_paket(opt.get("kalender") or {})
    if typ == "spotify":
        return spotify_paket(opt.get("spotify") or {})
    if typ == "wetter":
        return wetter_paket(opt.get("wetter") or {})
    if typ in ("rollo", "heizung"):
        return kacheln7_vorschau(typ, opt.get(typ) or {})
    return None, f"Keine Vorschau für Typ „{typ}“"


def kacheln7_vorschau(typ, o):
    """Wie Modul (schnittstelle-kacheln-7.md): ({"paket", "konfig"}, None) oder (None, Fehler).
    rollo: paket {t}, konfig {steuerbar}; heizung: paket {soll, st, it}, konfig {min, max, schritt, steuerbar, ist}."""
    if not isinstance(o, dict):
        return None, f"„{typ}“ muss ein Objekt sein"
    var = lambda v: NACH_ID.get(v) if ist_int(v) and v > 0 and NACH_ID.get(v, {}).get("objekt") == "variable" else None
    if typ == "rollo":
        z = var(o.get("zustand", 0))
        if not z:
            return None, "Keine Zustand-Variable gewählt."
        skript = o.get("skript", 0)
        if ist_int(skript) and skript > 0:
            steuerbar = skript in NACH_ID
        else:
            ziel = var(o.get("ziel", 0)) if o.get("ziel", 0) else z
            steuerbar = bool(ziel and ziel["aktion"])
        return {"paket": {"t": wert_daten(z)["wert"]}, "konfig": {"steuerbar": steuerbar}}, None
    soll, ist = var(o.get("soll", 0)), var(o.get("ist", 0))
    if not soll and not ist:
        return None, "Keine Soll- oder Ist-Variable gewählt."
    def wahl(feld, profil, std):
        v = o.get(feld, 0)
        return v if ist_zahl(v) and v else (profil if profil else std)
    pmin, pmax = (soll["min"], soll["max"]) if soll and soll["max"] > soll["min"] else (0, 0)
    mn, mx = wahl("min", pmin, 5), wahl("max", pmax, 30)
    if mx <= mn:
        mx = mn + 1
    paket = {}
    if soll:
        w = wert_daten(soll)
        paket.update(soll=float(w["zahl"]), st=w["wert"])
    if ist:
        paket["it"] = wert_daten(ist)["wert"]
    return {"paket": paket, "konfig": {"min": mn, "max": mx, "schritt": wahl("schritt", 0, 0.5),
                                       "steuerbar": bool(soll and soll["aktion"]), "ist": bool(ist)}}, None


def wmo(code, tag=True):
    """WMO-Code -> (deutscher Text, Symbol) wie Wetter/module.php (schnittstelle-kacheln-6.md 1)."""
    if code == 0:
        return "Klar", "sun" if tag else "moon"
    if code in (1, 2):
        return ("Überwiegend klar" if code == 1 else "Teilweise bewölkt"), "cloud-sun" if tag else "cloud-moon"
    if code == 3:
        return "Bedeckt", "cloud"
    if code in (45, 48):
        return "Nebel", "smog"
    if code in (51, 53, 55, 56, 57):
        return "Nieselregen", "cloud-rain"
    if code in (61, 63, 66, 80, 81):
        return "Regen", "cloud-rain"
    if code in (65, 67, 82):
        return "Starkregen", "cloud-showers-heavy"
    if code in (71, 73, 75, 77, 85, 86):
        return "Schnee", "snowflake"
    if code in (95, 96, 99):
        return "Gewitter", "cloud-bolt"
    return "—", "cloud"


def wetter_daten(inst):
    """Wie WTR_Daten() (schnittstelle-kacheln-6.md 2) aus OPEN_METEO; Instanz ohne Abruf -> jetzt null, tage []."""
    if inst in WETTER_OHNE_DATEN:
        return {"v": 1, "ts": 0, "jetzt": None, "tage": []}
    jetzt = int(time.time())
    c, d = OPEN_METEO["current"], OPEN_METEO["daily"]
    txt, sym = wmo(c["weather_code"], c["is_day"] != 0)
    aus = {"v": 1, "ts": jetzt - jetzt % 900, "jetzt": {
        "t": round(c["temperature_2m"], 1), "g": round(c["apparent_temperature"], 1),
        "rh": int(round(c["relative_humidity_2m"])), "wind": int(round(c["wind_speed_10m"])),
        "n": round(c["precipitation"], 1), "code": c["weather_code"], "sym": sym, "txt": txt}, "tage": []}
    heute = datetime.now().date()
    for n, code in enumerate(d["weather_code"]):
        tag = heute + timedelta(days=n)
        txt, sym = wmo(code, True)
        aus["tage"].append({"d": tag.isoformat(), "wt": ["Mo", "Di", "Mi", "Do", "Fr", "Sa", "So"][tag.weekday()],
                            "sym": sym, "txt": txt, "max": round(d["temperature_2m_max"][n], 1),
                            "min": round(d["temperature_2m_min"][n], 1),
                            "rp": int(d["precipitation_probability_max"][n]), "rmm": round(d["precipitation_sum"][n], 1)})
    return aus


def wetter_paket(w):
    """Paket wie MQTT wetter/<id> (schnittstelle-kacheln-6.md 3): WTR_Daten, tage auf optionen.wetter.tage gekuerzt."""
    inst = w.get("instanz", 0) if isinstance(w, dict) else 0
    if not any(x["id"] == inst for x in WETTER):
        return None, "Keine Wetter-Instanz gewählt."
    tage = w.get("tage", 5)
    tage = max(0, min(WETTER_MAX_TAGE, tage if ist_int(tage) else 5))
    p = wetter_daten(inst)
    p["tage"] = p["tage"][:tage]
    return p, None


def spotify_paket(sp):
    """Paket wie MQTT spotify/<id> (schnittstelle-kacheln-4.md 4), als käme es aus GET /me/player."""
    inst = sp.get("instanz", 0) if isinstance(sp, dict) else 0
    if not any(x["id"] == inst for x in SPOTIFY):
        return None, "Keine Spotify-Instanz gewählt."
    titel = [("Bohemian Rhapsody", "Queen", "A Night at the Opera", 355),
             ("Clair de Lune", "Claude Debussy, Isao Tomita", "Snowflakes Are Dancing", 359),
             ("Hotel California", "Eagles", "Hotel California", 391)]
    jetzt = int(time.time())
    t, a, al, laenge = titel[(jetzt // 120) % len(titel)]
    return {"v": 1, "s": "play", "t": t, "a": a, "al": al, "len": laenge, "pos": jetzt % 120, "ts": jetzt,
            "vol": 40, "vol_ok": 1, "sh": 0, "rp": 1, "like": 1, "dev": "Küche",
            "c": "%08x" % ((jetzt // 120) % 0xFFFFFFFF), "dis": [], "err": ""}, None


# ---------------------------------------------------------------------------
# Firmware-Update (schnittstelle-firmware-update.md 1, 4.5, 5): Dateien in einem Temp-Ordner,
# zwei Beispiel-Displays, simulierter Fortschritt statt MQTT
# ---------------------------------------------------------------------------

FW_PROJEKTE = {"wanddisplay": "lcd5", "wanddisplay-4b": "lcd4b", "wanddisplay-7": "lcd7",
               "wanddisplay-8": "lcd8", "wanddisplay-10": "lcd10"}
FW_MIN, FW_MAX = 64 * 1024, 8 * 1024 * 1024
FW_ORDNER = os.path.join(tempfile.gettempdir(), "wanddisplay-firmware-test")
FW_SPERRE = threading.RLock()
FW_DISPLAYS = [
    {"id": INSTANZ["id"], "name": INSTANZ["name"], "modell": "lcd5", "version": "1.3.0-4-g1a2b3c4", "online": True,
     "zustand": "", "prozent": 0, "text": ""},
    {"id": 12346, "name": "Wanddisplay Küche", "modell": "lcd4b", "version": "1.3.0-4-g1a2b3c4", "online": True,
     "zustand": "", "prozent": 0, "text": ""},
]
FW_SCHLANGE = []        # IDs für „Alle aktualisieren“ (nacheinander)
FW_LAEUFT = [False]     # Schlangen-Thread aktiv


def fw_text(roh):
    return roh.split(b"\0", 1)[0].decode("utf-8", "replace")


def fw_kopf(daten):
    """Kopf der .bin prüfen (Abschnitt 1) -> (info, fehler)."""
    if len(daten) < FW_MIN:
        return None, f"Datei zu klein ({len(daten)} Bytes, mindestens 64 KB)"
    if len(daten) > FW_MAX:
        return None, "Datei zu groß (höchstens 8 MB)"
    if daten[0] != 0xE9:
        return None, "Keine ESP32-Firmware (Byte 0 ist nicht 0xE9)"
    if struct.unpack_from("<I", daten, 32)[0] != 0xABCD5432:
        return None, "Keine App-Beschreibung in der Datei (Magic falsch)"
    projekt = fw_text(daten[80:112])
    if projekt not in FW_PROJEKTE:
        return None, f"Unbekannter Projektname „{projekt}“ – keine Wanddisplay-Firmware"
    return {"datei": projekt + ".bin", "modell": FW_PROJEKTE[projekt], "version": fw_text(daten[48:80]),
            "zeit": fw_text(daten[112:128]), "datum": fw_text(daten[128:144]), "idf": fw_text(daten[144:176]),
            "groesse": len(daten)}, None


def fw_dateien():
    liste = []
    if not os.path.isdir(FW_ORDNER):
        return liste
    for projekt, modell in FW_PROJEKTE.items():
        pfad = os.path.join(FW_ORDNER, projekt + ".bin")
        if not os.path.isfile(pfad):
            continue
        with open(pfad, "rb") as f:
            info, fehler = fw_kopf(f.read())
        if info and info["modell"] == modell:
            liste.append({k: info[k] for k in ("datei", "modell", "version", "datum", "zeit", "groesse")})
    return liste


def fw_verfuegbar(modell):
    return next((d for d in fw_dateien() if d["modell"] == modell), None)


def fw_status(d, zustand, prozent, text):
    with FW_SPERRE:
        d.update({"zustand": zustand, "prozent": prozent, "text": text})
    print(f"     update/status {d['name']}: {zustand} {prozent} % {text}", flush=True)


def fw_simulieren(d, datei):
    """Ablauf wie die Firmware: start, laedt (alle 10 %), fertig, Neustart, hallo mit neuer Version."""
    fw_status(d, "start", 0, "Update wird gestartet …")
    time.sleep(0.8)
    for p in range(10, 101, 10):
        fw_status(d, "laedt", p, "Firmware wird geladen …")
        time.sleep(0.6)
    fw_status(d, "fertig", 100, "Update erfolgreich, Neustart …")
    with FW_SPERRE:
        d["online"] = False
    time.sleep(2.5)
    with FW_SPERRE:
        d["online"] = True
        d["version"] = datei["version"]
        d["text"] = f"Version {datei['version']} installiert"


def fw_auftrag(d, erzwingen):
    """Wie P4D_FirmwareAktualisieren -> (ok, text); startet bei Erfolg den simulierten Ablauf."""
    with FW_SPERRE:
        if not d["online"]:
            return False, "Display offline"
        if d["zustand"] in ("start", "laedt"):
            return False, "Update läuft bereits"
        datei = fw_verfuegbar(d["modell"])
        if not datei:
            return False, f"Keine Firmware für {d['modell']} im Ordner {FW_ORDNER}"
        if datei["version"] == d["version"] and not erzwingen:
            return False, f"Version {d['version']} läuft bereits"
        d.update({"zustand": "start", "prozent": 0, "text": "Auftrag gesendet"})
    t = threading.Thread(target=fw_simulieren, args=(d, datei), daemon=True)
    t.start()
    return True, f"Update für {d['name']} auf {datei['version']} gestartet"


def fw_schlange_abarbeiten():
    while True:
        with FW_SPERRE:
            if not FW_SCHLANGE:
                FW_LAEUFT[0] = False
                return
            did = FW_SCHLANGE.pop(0)
        d = next((x for x in FW_DISPLAYS if x["id"] == did), None)
        if not d:
            continue
        ok, text = fw_auftrag(d, False)
        print(f"     Warteschlange {d['name']}: {text}", flush=True)
        while ok:
            time.sleep(0.5)
            with FW_SPERRE:
                if d["zustand"] == "fehler" or (d["online"] and d["zustand"] == "fertig"
                                                and d["text"].startswith("Version ")):
                    break


def fw_alle():
    with FW_SPERRE:
        ids = []
        for d in FW_DISPLAYS:
            datei = fw_verfuegbar(d["modell"])
            if d["online"] and datei and datei["version"] != d["version"] and d["id"] not in FW_SCHLANGE:
                ids.append(d["id"])
        FW_SCHLANGE.extend(ids)
        n = len(FW_SCHLANGE)
        if n and not FW_LAEUFT[0]:
            FW_LAEUFT[0] = True
            threading.Thread(target=fw_schlange_abarbeiten, daemon=True).start()
    return n > 0, f"{n} Display{'s' if n != 1 else ''} in der Warteschlange"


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
        if "kamera" in q:
            return self.kamera_senden(q)
        if "cover" in q:
            return self.cover_senden(q)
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
        if api == "vorschau":
            if methode != "POST":
                return self.fehler(405, "vorschau nur per POST")
            daten, fehler = self.json_lesen()
            if fehler:
                return self.senden(400, {"ok": False, "fehler": fehler})
            with SPERRE:
                paket, fehler = vorschau(daten)
            if fehler:
                return self.senden(200, {"ok": False, "fehler": fehler})
            if isinstance(daten, dict) and daten.get("typ") in ("rollo", "heizung"):
                return self.senden(200, {"ok": True, **paket})   # paket + konfig (kacheln-7)
            return self.senden(200, {"ok": True, "paket": paket})
        if api == "firmware_hochladen":
            if methode != "POST":
                return self.fehler(405, "firmware_hochladen nur per POST")
            return self.firmware_hochladen()
        if api == "firmware_starten":
            if methode != "POST":
                return self.fehler(405, "firmware_starten nur per POST")
            daten, fehler = self.json_lesen()
            if fehler or not isinstance(daten, dict):
                return self.senden(400, {"ok": False, "fehler": fehler or "JSON-Objekt erwartet"})
            if daten.get("alle") is True:
                ok, text = fw_alle()
            else:
                d = next((x for x in FW_DISPLAYS if ist_int(daten.get("id")) and x["id"] == daten["id"]), None)
                if not d:
                    return self.senden(400, {"ok": False, "fehler": "Unbekannte Display-Instanz"})
                ok, text = fw_auftrag(d, daten.get("erzwingen") is True)
            print(f"     firmware_starten: {text}", flush=True)
            return self.senden(200, {"ok": ok, "text": text})
        if methode != "GET":
            return self.fehler(405, "Methode nicht erlaubt")
        if api == "laden":
            with SPERRE:
                antwort = {
                    "instanz": INSTANZ, "display": DISPLAY, "ausrichtung": DISPLAY["ausrichtung"],
                    "kopf": KOPF,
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
            return self.senden(200, {"raeume": raeume, "kategorien": KATEGORIEN, "kalender": KALENDER,
                                     "wetter": WETTER, "spotify": SPOTIFY, "objekte": objekte})
        if api == "verlauf":
            vid = q.get("id", [""])[0]
            stunden = q.get("stunden", ["24"])[0]
            if not vid.isdigit() or not stunden.isdigit() or int(stunden) not in TREND_STUNDEN - {0}:
                return self.fehler(400, "id und stunden (1, 6, 24, 168) erforderlich")
            o = NACH_ID.get(int(vid))
            if not o:
                return self.senden(200, {"ok": False, "fehler": f"Variable #{vid} fehlt"})
            with SPERRE:
                d, fehler = verlauf(o, int(stunden))
            if fehler:
                return self.senden(200, {"ok": False, "fehler": fehler})
            return self.senden(200, {"ok": True, **d})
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
        if api == "firmware":
            with FW_SPERRE:
                antwort = {"ordner": FW_ORDNER, "dateien": fw_dateien(),
                           "displays": [dict(d) for d in FW_DISPLAYS]}
            return self.senden(200, antwort)
        return self.fehler(400, f"Unbekannte API „{api}“")

    def firmware_hochladen(self):
        """POST ?api=firmware_hochladen: rohe .bin im Body (schnittstelle-firmware-update.md 4.5)."""
        try:
            laenge = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            laenge = 0
        if laenge <= 0:
            return self.fehler(400, "Keine Datei empfangen")
        if laenge > FW_MAX:
            return self.fehler(400, "Datei zu groß (höchstens 8 MB)")
        daten = self.rfile.read(laenge)
        info, fehler = fw_kopf(daten)
        if fehler:
            print(f"     firmware_hochladen abgelehnt: {fehler}", flush=True)
            return self.fehler(400, fehler)
        os.makedirs(FW_ORDNER, exist_ok=True)
        ziel = os.path.join(FW_ORDNER, info["datei"])
        tmp = ziel + ".tmp"
        with FW_SPERRE:
            with open(tmp, "wb") as f:
                f.write(daten)
            os.replace(tmp, ziel)
        print(f"     Firmware gespeichert: {ziel} ({info['modell']}, {info['version']}, {len(daten)} B)", flush=True)
        self.senden(200, {"ok": True, "datei": info["datei"], "modell": info["modell"], "version": info["version"]})

    def kamera_senden(self, q):
        """?kamera=<KachelIndex, 0-basiert>&b=&h= (schnittstelle-kacheln-3.md 5.2): festes Test-JPEG."""
        idx = q.get("kamera", [""])[0]
        with SPERRE:
            kacheln = LAYOUT["kacheln"]
            k = kacheln[int(idx)] if idx.isdigit() and int(idx) < len(kacheln) else None
        if not k or k.get("typ") != "kamera":
            return self.senden(404, "Keine Kamerakachel mit diesem Index", "text/plain; charset=utf-8")
        if not ((k.get("optionen") or {}).get("kamera") or {}).get("url"):
            return self.senden(502, "Keine Kamera-Adresse eingetragen", "text/plain; charset=utf-8")
        self.senden(200, TEST_JPEG, "image/jpeg")

    def cover_senden(self, q):
        """?cover=<KachelIndex, 0-basiert>&b=&h= (schnittstelle-kacheln-4.md 6): festes Test-JPEG."""
        idx = q.get("cover", [""])[0]
        with SPERRE:
            kacheln = LAYOUT["kacheln"]
            k = kacheln[int(idx)] if idx.isdigit() and int(idx) < len(kacheln) else None
        if not k or k.get("typ") != "spotify":
            return self.senden(404, "Keine Spotify-Kachel mit diesem Index", "text/plain; charset=utf-8")
        if ((k.get("optionen") or {}).get("spotify") or {}).get("cover") is False:
            return self.senden(404, "Cover ist ausgeschaltet", "text/plain; charset=utf-8")
        self.senden(200, TEST_JPEG, "image/jpeg")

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

    def json_lesen(self):
        try:
            laenge = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            laenge = 0
        if laenge <= 0 or laenge > 2_000_000:
            return None, "Leere oder zu große Anfrage"
        try:
            return json.loads(self.rfile.read(laenge).decode("utf-8")), None
        except (UnicodeDecodeError, json.JSONDecodeError) as e:
            return None, f"Kein gültiges JSON: {e}"

    def speichern(self):
        daten, fehler = self.json_lesen()
        if fehler:
            return self.senden(400, {"ok": False, "fehler": fehler})
        neu, fehler, warnungen = pruefen(daten)
        if fehler:
            print(f"     speichern abgelehnt: {fehler}", flush=True)
            return self.senden(200, {"ok": False, "fehler": fehler})
        with SPERRE:
            LAYOUT["seiten"], LAYOUT["kacheln"] = neu["seiten"], neu["kacheln"]
            if isinstance(daten.get("kopf"), dict):     # wie Modul: kopf nur, wenn mitgeschickt
                KOPF.clear()
                KOPF.update(neu["kopf"])
        kompakt = lambda d: json.dumps(d, ensure_ascii=False, separators=(",", ":"))
        print(f"     gespeichert (nur im Speicher): {len(neu['seiten'])} Seiten, {len(neu['kacheln'])} Kacheln", flush=True)
        print("     seiten: " + kompakt(neu["seiten"]), flush=True)
        print("     kopf: " + kompakt(KOPF), flush=True)
        for k in neu["kacheln"]:
            print("     " + kompakt(k), flush=True)
        for w in warnungen:
            print("     Warnung: " + w, flush=True)
        self.senden(200, {"ok": True, "warnungen": warnungen})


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
    print(f"Firmware-Ordner (Test): {FW_ORDNER}", flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()


if __name__ == "__main__":
    main()
