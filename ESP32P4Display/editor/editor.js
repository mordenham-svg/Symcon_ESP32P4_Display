/* Wanddisplay-Editor (ESP32-P4, Auflösung je nach Displaytyp und Ausrichtung, z. B. 720 × 1280, 720 × 720, 1280 × 800) – reines JavaScript, keine Bibliotheken.
   Gliederung: Konstanten · Hilfen · Geometrie (rein) · Symbole/Schrift · Zustand/Verlauf ·
   Vorschau · Seiten · Drag-and-drop · Bibliothek · Einstellungen · Symbol-Dialog · Firmware-Dialog · API · Start */
'use strict';
(() => {

// ================================================================ Konstanten
const API = location.pathname;
// Auflösung kommt mit api=laden (display.breite/hoehe), bis dahin 5-Zoll-Display
let DISPLAY_B = 720, DISPLAY_H = 1280;
let displayTyp = 'lcd5', displayName = '', displayZoll = '', displayQuer = false;
const DISPLAY_ZOLL = { lcd4b: '4', lcd5: '5', lcd7: '7', lcd8: '8', lcd10: '10,1' };   // Rückfall ohne display.zoll
const FARBE_KACHEL = 0x2a3038, FARBE_AKTIV = 0xf2b33d;
const TEXT_HELL = '#e8eaed', TEXT_DUNKEL = '#1a1a1a';
const MAX_SEITEN = 16, MAX_KACHELN = 512, MAX_TEXT = 47, MAX_VERLAUF = 100;
const TEXT_STUFEN = [44, 40, 36, 32, 28, 24, 22, 20, 18, 16, 14];
const ZEILE_TEXT = 1.219;   // Montserrat: (Ascent − Descent) / em
const ZEILE_SYM = 1.043;    // Font Awesome Solid
const KOPF_H = 10 + Math.round(28 * ZEILE_TEXT) + 10;
const WERTE_INTERVALL = 10000;
// Standardzoom: Seite höchstens ca. 520 px hoch und 760 px breit
// (5 Zoll ≈ 41 %, 4 Zoll quadratisch ≈ 72 %, 10,1 Zoll quer 1280 × 800 ≈ 59 %)
const standardZoom = () => Math.min(520 / DISPLAY_H, 760 / DISPLAY_B);
let ZOOM_STANDARD = standardZoom();
let ZOOM_STUFEN = zoomStufen();
const BIB_VORSCHAU = 300;   // Bibliothekskachel: Display-Pixel (wird verkleinert)

const TYPEN = [
  ['schalter', 'Schalter'], ['taster', 'Taster/Skript'],
  ['dimmer', 'Dimmer/Wert'], ['anzeige', 'Anzeige'],
  ['rollo', 'Rollo'], ['heizung', 'Heizung'],
  ['seite', 'Gehe zu Seite'],
  ['frei', 'Frei'], ['energie', 'Energiefluss'],
  ['balken', 'Balkendiagramm'], ['linie', 'Liniendiagramm'],
  ['kalender', 'Kalender'], ['kamera', 'Kamera'],
  ['spotify', 'Spotify'], ['spotify_fav', 'Spotify-Favorit'],
  ['werte', 'Werte'], ['wetter', 'Wetter'],
];
// Kacheltypen mit eigener Zeichnung (Daten aus api=vorschau bzw. Kamerabild, werte: api=werte), ohne Kachel-Variable
// (schnittstelle-kacheln-3.md 1, schnittstelle-kacheln-5.md)
const SPEZIAL = new Set(['energie', 'balken', 'linie', 'kalender', 'kamera', 'spotify', 'werte', 'wetter']);
const DIAGRAMM = new Set(['balken', 'linie']);
// Kacheln mit eigenen Variablen in optionen (schnittstelle-kacheln-7.md): keine Kachel-Variable, keine Zustände/Trend
const EIGEN = new Set(['rollo', 'heizung', 'seite']);
// Heizung: Rückfall ohne Angaben/Profil (kacheln-7 3.1), Beispielpaket wie MQTT heizung/<id> (3.3)
const HEIZUNG_STD = { min: 5, max: 30, schritt: 0.5 };
const HEIZUNG_BEISPIEL = { soll: 21.5, st: '21,5 °C', it: '20,8 °C' };
const MINDEST = { energie: { b: 2, h: 2 }, balken: { b: 2, h: 1 }, linie: { b: 2, h: 1 }, kalender: { b: 1, h: 1 }, kamera: { b: 1, h: 1 },
  spotify: { b: 2, h: 1 }, spotify_fav: { b: 1, h: 1 } };
// Diagramme (schnittstelle-kacheln-3.md 3)
const MAX_REIHEN = 4;
const REIHE_FARBEN = [0xf2b33d, 0x3b82f6, 0x2dd4bf, 0xa855f7];
const ZEITRAEUME = [['6h', '6 Stunden'], ['heute', 'Heute'], ['24h', '24 Stunden'], ['48h', '48 Stunden'], ['7d', '7 Tage'], ['30d', '30 Tage']];
// Raster je Zeitraum: [Anzahl, Intervall s] für balken / linie (3.2)
const DIAGRAMM_RASTER = {
  '6h': { balken: [24, 900], linie: [72, 300] },
  heute: { balken: [24, 3600], linie: [96, 900] },
  '24h': { balken: [24, 3600], linie: [96, 900] },
  '48h': { balken: [48, 3600], linie: [96, 1800] },
  '7d': { balken: [7, 86400], linie: [84, 7200] },
  '30d': { balken: [30, 86400], linie: [90, 28800] },
};
// Kopfzeile (4.1); Standard wie Migration ohne „Kopf“
const KOPF_STANDARD = { zeigen: true, titel: true, temperatur: 0, uhr: true, sekunden: false, datum: false, wochentag: false, wlan: true, text: 0 };
// Kamera (5.1)
const KAMERA_STANDARD = { url: '', benutzer: '', passwort: '', intervall: 10, vollbild_intervall: 2 };
// Spotify (schnittstelle-kacheln-4.md 2)
// Wetter (schnittstelle-kacheln-6.md 3): 0 = nur „jetzt“; Tagesspalten mind. ~70 px breit (4)
const WETTER_MAX_TAGE = 7, WETTER_SPALTE = 70, WETTER_REGEN = 0x4aa3ff;
const MAX_SPOTIFY_FAV = 12;
const SPOTIFY_HINWEIS = 'Symcon-Modul Spotify installieren und registrieren (Premium nötig).';
const MAX_ZUSTAENDE = 8;
const ZUSTAND_OPS = [['=', '='], ['!=', '≠'], ['<', '<'], ['<=', '≤'], ['>', '>'], ['>=', '≥'], ['*', 'immer']];
const TREND_STUFEN = [[0, 'aus'], [1, '1 h'], [6, '6 h'], [24, '24 h'], [168, '1 Woche']];
const TREND_ALTER = 5 * 60000, VORSCHAU_ALTER = 60000;
// Energie-Rollen (energie-kacheln.md 3.1): Name, Standardfarbe, Symbol, Suchwörter für Vorschläge
const ROLLEN = {
  pv: { name: 'Solar (PV)', farbe: 0xf2b33d, symbol: 'sun', such: ['pv', 'solar', 'photovoltaik'] },
  netz: { name: 'Netz (+ Bezug / − Einspeisung)', farbe: 0x3b82f6, symbol: 'bolt', such: ['netz', 'bezug', 'einspeis'] },
  netz_bezug: { name: 'Netzbezug', farbe: 0x3b82f6, symbol: 'bolt', such: ['bezug', 'netz', 'zähler'] },
  netz_einsp: { name: 'Einspeisung', farbe: 0xa855f7, symbol: 'bolt', such: ['einspeis', 'netz', 'zähler'] },
  akku: { name: 'Akku (+ Entladen / − Laden)', farbe: 0x2dd4bf, symbol: 'battery-half', such: ['akku', 'batterie', 'speicher'] },
  akku_laden: { name: 'Akku laden', farbe: 0xf472b6, symbol: 'battery-half', such: ['akku', 'batterie', 'speicher', 'lad'] },
  akku_entladen: { name: 'Akku entladen', farbe: 0x2dd4bf, symbol: 'battery-half', such: ['akku', 'batterie', 'speicher', 'entlad'] },
  akku_soc: { name: 'Akku-Ladestand', farbe: 0x2dd4bf, symbol: 'battery-half', such: ['ladestand', 'soc', 'akku', 'batterie'] },
  haus: { name: 'Haus (leer = berechnet)', farbe: 0xe8eaed, symbol: 'house', such: ['haus', 'verbrauch'] },
  gas: { name: 'Gas', farbe: 0x7f1d3a, symbol: 'fire', such: ['gas'] },
  wasser: { name: 'Wasser', farbe: 0x7dd3fc, symbol: 'droplet', such: ['wasser'] },
};
const ROLLEN_GRUPPEN = {
  energie: [['Leistung jetzt (Modus „Leistung“)', ['pv', 'netz', 'akku', 'akku_soc', 'haus', 'gas', 'wasser']],
    ['Zähler (Tagessummen, Modus „Tag“)', ['netz_bezug', 'netz_einsp', 'akku_laden', 'akku_entladen']]],
};
const EINHEITEN = [['W', 'W'], ['kW', 'kW'], ['Wh', 'Wh'], ['kWh', 'kWh'], ['l', 'l'], ['m3', 'm³'], ['%', '%']];
const EINHEIT_FAKTOR = { W: 1, kW: 1000, Wh: 1, kWh: 1000, l: 1, m3: 1000, '%': 1 };
const FARBE_CO2 = 0x4caf50;
const ARTEN = [
  ['alle', 'Alle'], ['licht', 'Licht'], ['schalter', 'Schalter'], ['status', 'Status'],
  ['dimmer', 'Dimmer'], ['rollo', 'Rollo'], ['heizung', 'Heizung'], ['wert', 'Wert'],
  ['auswahl', 'Auswahl'], ['text', 'Text'], ['skript', 'Skript'],
];
const ART_NAME = Object.fromEntries(ARTEN);

// ================================================================ Hilfen
const $ = (s, w = document) => w.querySelector(s);
const $$ = (s, w = document) => Array.from(w.querySelectorAll(s));

/** Element bauen: el('div', {class:'x', onclick:f}, kind1, 'Text') */
function el(tag, attr = {}, ...kinder) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attr)) {
    if (v === undefined || v === null || v === false) continue;
    if (k === 'class') e.className = v;
    else if (k === 'style') Object.assign(e.style, v);
    else if (k === 'text') e.textContent = v;
    else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
    else if (k in e && typeof v !== 'string') e[k] = v;
    else e.setAttribute(k, v === true ? '' : v);
  }
  for (const k of kinder.flat()) if (k !== null && k !== undefined && k !== false) e.append(k);
  return e;
}
const hex = (n) => '#' + (n >>> 0 & 0xffffff).toString(16).padStart(6, '0');
const vonHex = (s) => parseInt(String(s).replace('#', ''), 16) || 0;
const zahl = (v, d) => { if (v === null || v === undefined || v === '') return d; const n = Number(v); return Number.isFinite(n) ? n : d; };
const ganz = (v, d) => Math.trunc(zahl(v, d));
const grenze = (v, a, b) => Math.min(b, Math.max(a, v));
const hat = (o, k) => o && Object.prototype.hasOwnProperty.call(o, k);
let uidZaehler = 0;
const neueUid = () => 'k' + (++uidZaehler);

function textFarbe(bg) {
  const r = (bg >> 16) & 0xff, g = (bg >> 8) & 0xff, b = bg & 0xff;
  return (r * 299 + g * 587 + b * 114) / 1000 > 150 ? TEXT_DUNKEL : TEXT_HELL;
}

/** SVG-Element bauen: sv('line', {x1: 0, …}, kind) */
const SVGNS = 'http://www.w3.org/2000/svg';
function sv(tag, attr = {}, ...kinder) {
  const e = document.createElementNS(SVGNS, tag);
  for (const [k, v] of Object.entries(attr)) {
    if (v === undefined || v === null || v === false) continue;
    if (k === 'style') Object.assign(e.style, v); else e.setAttribute(k, String(v));
  }
  for (const k of kinder.flat()) if (k !== null && k !== undefined && k !== false) e.append(k);
  return e;
}
const dez = (z, s) => z.toLocaleString('de-DE', { minimumFractionDigits: s, maximumFractionDigits: s });

let meldungTimer = 0;
/** art: false = Hinweis, true = Fehler, 'warnung' = Warnung (gelb, länger sichtbar) */
function meldung(text, art = false) {
  const m = $('#meldung');
  m.textContent = text;
  m.classList.toggle('fehler', art === true);
  m.classList.toggle('warnung', art === 'warnung');
  m.hidden = false;
  clearTimeout(meldungTimer);
  meldungTimer = setTimeout(() => { m.hidden = true; }, art === 'warnung' ? 9000 : art ? 6000 : 3000);
}

/** Zoomstufen inkl. Standardzoom des Displaytyps (aufsteigend) */
function zoomStufen() {
  const s = [0.15, 0.2, 0.25, 0.3, 0.35, 0.5, 0.6, 0.75, 0.9, 1].filter((z) => Math.abs(z - ZOOM_STANDARD) > 0.01);
  return s.concat(ZOOM_STANDARD).sort((a, b) => a - b);
}
/** Zoom je Displaytyp und Ausrichtung merken (5 Zoll hochkant behält den bisherigen Schlüssel) */
function zoomSchluessel() {
  if (displayTyp === 'lcd5' && !displayQuer) return 'p4editor.zoom';
  return 'p4editor.zoom.' + (displayTyp || `${DISPLAY_B}x${DISPLAY_H}`) + (displayQuer ? '.quer' : '');
}
/** Displaytyp/Auflösung aus api=laden übernehmen (Rückfall 720 × 1280); breite/hoehe sind bereits
 *  nach der Ausrichtung getauscht (quer: breite > hoehe) */
function displaySetzen(d, ausrichtung) {
  d = d && typeof d === 'object' ? d : {};
  const b = ganz(d.breite, 720), h = ganz(d.hoehe, 1280);
  const ok = b >= 200 && b <= 4096 && h >= 200 && h <= 4096;
  DISPLAY_B = ok ? b : 720;
  DISPLAY_H = ok ? h : 1280;
  displayTyp = typeof d.typ === 'string' && d.typ ? d.typ : (DISPLAY_B === 720 && DISPLAY_H === 1280 ? 'lcd5' : '');
  displayName = typeof d.name === 'string' ? d.name : '';
  displayZoll = typeof d.zoll === 'string' || typeof d.zoll === 'number' ? String(d.zoll) : (DISPLAY_ZOLL[displayTyp] || '');
  const a = typeof d.ausrichtung === 'string' ? d.ausrichtung : ausrichtung;
  displayQuer = a === 'quer' || (a !== 'hoch' && DISPLAY_B > DISPLAY_H);
  ZOOM_STANDARD = standardZoom();
  ZOOM_STUFEN = zoomStufen();
  ui.zoom = grenze(zahl(localStorage.getItem(zoomSchluessel()), ZOOM_STANDARD), 0.1, 1.5);
  document.documentElement.style.setProperty('--dv-b', DISPLAY_B + 'px');
  document.documentElement.style.setProperty('--dv-h', DISPLAY_H + 'px');
}
/** Kurzbezeichnung für den Kopf, z. B. „4 Zoll · 720 × 720“, „10,1 Zoll · 1280 × 800 quer“ */
function displayText() {
  const z = displayZoll ? displayZoll + ' Zoll · ' : '';
  const a = DISPLAY_B === DISPLAY_H ? '' : (displayQuer ? ' quer' : ' hoch');
  return z + `${DISPLAY_B} × ${DISPLAY_H}` + a;
}

// ================================================================ Geometrie (reine Funktionen)

/** Rastermaße einer Seite in Display-Pixeln (wie ui.c: Innenabstand 20, Kopfzeile, 12 px, Lücke 16/8);
 *  Kopfzeile aus → Raster beginnt bei y0 = 20 (schnittstelle-kacheln-3.md 4.2) */
function rasterGeometrie(sp, ze) {
  const luecke = (sp > 5 || ze > 5) ? 8 : 16;
  const x0 = 20, y0 = kopfZeigen() ? 20 + KOPF_H + 12 : 20;
  const breite = DISPLAY_B - 40, hoehe = DISPLAY_H - 20 - y0;
  return {
    sp, ze, luecke, x0, y0, breite, hoehe,
    zb: (breite - luecke * (sp - 1)) / sp,
    zh: (hoehe - luecke * (ze - 1)) / ze,
  };
}

/** Rechteck (Display-Pixel) für Feld x,y mit Größe b×h */
function zellRechteck(g, x, y, b, h) {
  return {
    left: g.x0 + x * (g.zb + g.luecke),
    top: g.y0 + y * (g.zh + g.luecke),
    width: b * g.zb + (b - 1) * g.luecke,
    height: h * g.zh + (h - 1) * g.luecke,
  };
}

/** Feld unter einem Punkt (Display-Pixel); Lücken werden je zur Hälfte zugeschlagen */
function zelleBei(g, px, py) {
  return {
    x: Math.floor((px - g.x0 + g.luecke / 2) / (g.zb + g.luecke)),
    y: Math.floor((py - g.y0 + g.luecke / 2) / (g.zh + g.luecke)),
  };
}

function innerhalb(r, sp, ze) {
  return r.x >= 0 && r.y >= 0 && r.b >= 1 && r.h >= 1 && r.x + r.b <= sp && r.y + r.h <= ze;
}

function ueberlappt(a, b) {
  return a.x < b.x + b.b && b.x < a.x + a.b && a.y < b.y + b.h && b.y < a.y + a.h;
}

/** Ist r auf Seite s frei? (ohne = uid der Kachel, die ignoriert wird) */
function istFrei(kacheln, s, sp, ze, r, ohne) {
  if (!innerhalb(r, sp, ze)) return false;
  return !kacheln.some((k) => k._uid !== ohne && k.seite === s && ueberlappt(k, r));
}

/** Erstes freies Feld für b×h, zeilenweise ab Index ab (mit Umlauf); null, wenn keines */
function erstesFreiesFeld(kacheln, s, sp, ze, b, h, ohne = null, ab = 0) {
  const n = sp * ze;
  for (let i = 0; i < n; i++) {
    const p = (ab + i) % n;
    const r = { x: p % sp, y: Math.floor(p / sp), b, h };
    if (istFrei(kacheln, s, sp, ze, r, ohne)) return { x: r.x, y: r.y };
  }
  return null;
}

/** Problem einer Kachel: '' | 'seite' (Seite fehlt) | 'aussen' | 'ueberlappt' */
function kachelProblem(k, kacheln, seiten) {
  const s = seiten[k.seite];
  if (!s) return 'seite';
  if (!innerhalb(k, s.spalten, s.zeilen)) return 'aussen';
  if (kacheln.some((o) => o !== k && o.seite === k.seite && ueberlappt(o, k))) return 'ueberlappt';
  return '';
}

/** Schriftgrößen nach Rastergröße (ui.c: schriften_fuer) */
function schriftenFuer(sp, ze) {
  const n = Math.max(sp, ze);
  if (n <= 2) return { sym: 72, wert: 40, text: 44 };
  if (n <= 3) return { sym: 60, wert: 32, text: 40 };
  if (n <= 4) return { sym: 44, wert: 28, text: 32 };
  if (n <= 6) return { sym: 30, wert: 22, text: 24 };
  return { sym: 22, wert: 16, text: 20 };
}

// ================================================================ Symbole und Textmessung
let symbole = { namen: {}, klassisch: {}, liste: [] };

/** Symbolname → Codepoint wie in der Firmware; null = kein/unbekanntes Symbol */
function symbolCode(name) {
  if (!name) return null;
  let n = String(name).trim().split(/\s+/).pop() || '';
  if (n.startsWith('fa-')) n = n.slice(3);
  n = n.toLowerCase();
  if (!n) return null;
  if (hat(symbole.namen, n)) return symbole.namen[n];
  const k = hat(symbole.klassisch, n) ? symbole.klassisch[n] : null;
  if (k && hat(symbole.namen, k)) return symbole.namen[k];
  return null;
}
const glyphe = (cp) => (cp ? String.fromCodePoint(cp) : '');

const messKontext = document.createElement('canvas').getContext('2d');
const messCache = new Map();
function textBreite(t, px) {
  const key = px + '|' + t;
  let w = messCache.get(key);
  if (w === undefined) {
    messKontext.font = `${px}px P4Text, P4Symbol, sans-serif`;
    if ('fontKerning' in messKontext) messKontext.fontKerning = 'none';
    w = messKontext.measureText(t).width;
    messCache.set(key, w);
  }
  return w;
}
const zeilenHoehe = (px, f = ZEILE_TEXT) => Math.round(px * f);

/** Zeilen beim Umbruch an Leerzeichen (lange Wörter werden zeichenweise gebrochen) */
function zeilenAnzahl(t, px, b) {
  const leer = textBreite(' ', px);
  let zeilen = 1, akt = -1;
  for (const w of t.split(' ')) {
    const ww = textBreite(w, px);
    if (akt >= 0 && akt + leer + ww <= b) { akt += leer + ww; continue; }
    if (akt >= 0) zeilen++;
    if (ww > b) { zeilen += Math.ceil(ww / b) - 1; akt = ww % b; } else akt = ww;
  }
  return zeilen;
}

/** Beschriftungsgröße wie ui.c text_einpassen() */
function textGroesse(t, b, h, f, hatSym, hatWert) {
  let hh = h;
  if (hatSym) hh -= zeilenHoehe(f.sym, ZEILE_SYM) + 4;
  if (hatWert) hh -= zeilenHoehe(f.wert) + 4;
  const mehrere = t.includes(' ');
  for (const s of TEXT_STUFEN) {
    if (s > f.text) continue;
    const z = zeilenHoehe(s);
    if (textBreite(t, s) <= b && z <= hh) return s;
    if (mehrere && 2 * z <= hh && zeilenAnzahl(t, s, b) <= 2) return s;
  }
  return TEXT_STUFEN[TEXT_STUFEN.length - 1];
}

// ================================================================ Zustand und Verlauf
let zustand = { seiten: [], kacheln: [], kopf: { ...KOPF_STANDARD } };   // Layout (rückgängig machbar)
let instanz = { id: 0, name: '', topic: '' };
let kopfTemp = '';                               // alter Modulstand: fertiger Temperaturtext statt Variablen-ID
let gespeicherteKacheln = [];                    // Kacheln des zuletzt gespeicherten Layouts (Kamera: erst nach Speichern)
let bibliothek = { raeume: [], kategorien: [], kalender: [], wetter: [], spotify: [], objekte: [] };
let bibIndex = new Map();                        // id → Bibliotheksobjekt
let katIndex = new Map();                        // Kategorie-ID → {id, name, pfad, eltern}
let werte = {};                                  // Variablen-ID → {wert, an, zahl}
let gespeichert = '';                            // JSON des zuletzt gespeicherten Layouts
let warnungen = [];                              // „warnungen“ aus dem letzten Speichern
let fehlerText = '';
let speichertGerade = false;
let geladen = false;
let rueck = [], vor = [], letzteGruppe = null, letzteGruppeZeit = 0;

const ui = {
  auswahl: null,         // uid der gewählten Kachel
  seite: 0,              // zuletzt gewählte Seite
  leer: null,            // gewähltes leeres Feld {seite, x, y}
  zoom: grenze(zahl(localStorage.getItem(zoomSchluessel()), ZOOM_STANDARD), 0.1, 1.5),   // nach laden: displaySetzen
  bibArt: 'alle', bibRaum: '', bibSuche: '', bibPlatzierte: false,
  bibAnsicht: localStorage.getItem('p4editor.ansicht') || 'passend',
  bibHoehe: grenze(zahl(localStorage.getItem('p4editor.bibhoehe'), 260), 120, 2000),
  bibZu: localStorage.getItem('p4editor.bibzu') === '1',
  vorlagenZu: localStorage.getItem('p4editor.vorlagenzu') === '1',
  einstOffen: false,     // schmale Bildschirme: Einstellungen ohne Auswahl offen
  kopfEinst: false,      // Einstellungsfeld „Kopfzeile“ offen (Klick auf eine Kopfzeile)
};

function neueKachel() {
  return {
    _uid: neueUid(), seite: 0, x: 0, y: 0, b: 1, h: 1, typ: 'schalter',
    text: '', variable: 0, skript: 0, symbol: '', symbol_aktiv: '',
    farbe: -1, farbe_aktiv: -1, min: 0, max: 100, optionen: {},
  };
}

const istObjekt = (o) => !!o && typeof o === 'object' && !Array.isArray(o);
const energieStandard = (typ) => (typ === 'balken'
  ? { ansicht: 'strom', quellen: [] }
  : { modus: 'leistung', umschalten: true, co2: true, schwelle_w: 10, quellen: [] });
const kalenderStandard = () => ({ instanz: (bibliothek.kalender[0] || {}).id || 0, tage: 7, max: 6 });
const wetterStandard = () => ({ instanz: ((bibliothek.wetter || [])[0] || {}).id || 0, tage: 5 });
const leereReihe = () => ({ variable: 0, name: '', farbe: -1, art: 'wert' });
const diagrammStandard = () => ({ zeitraum: '24h', gestapelt: false, legende: true, reihen: Array.from({ length: MAX_REIHEN }, leereReihe) });
// Werte-Kachel (schnittstelle-kacheln-5.md 2): im Editor immer genau 4 Reihen
const leererWert = () => ({ variable: 0, name: '', symbol: '', farbe: -1 });
const werteStandard = () => ({ reihen: Array.from({ length: MAX_REIHEN }, leererWert) });
const kameraStandard = () => ({ ...KAMERA_STANDARD });
const spotifyErste = () => ((bibliothek.spotify || [])[0] || {}).id || 0;
const spotifyStandard = () => ({ instanz: spotifyErste(), intervall: 5, cover: true, favoriten: [] });
const spotifyFavStandard = () => ({ instanz: spotifyErste(), uri: '', name: '' });
// Rollo / Heizung / Gehe zu Seite (schnittstelle-kacheln-7.md 2.1, 3.1, 4.1); Heizung min/max/schritt 0 = aus dem Profil
const rolloStandard = () => ({ zustand: 0, ziel: 0, hoch: '0', runter: '100', skript: 0 });
const heizungStandard = () => ({ soll: 0, ist: 0, min: 0, max: 0, schritt: 0 });
const seiteStandard = () => ({ ziel: 0 });

function rolloNormal(roh) {
  const r = istObjekt(roh) ? { ...roh } : {};
  for (const f of ['zustand', 'ziel', 'skript']) r[f] = Math.max(0, ganz(r[f], 0));
  r.hoch = r.hoch == null ? '0' : String(r.hoch).slice(0, MAX_TEXT);
  r.runter = r.runter == null ? '100' : String(r.runter).slice(0, MAX_TEXT);
  return r;
}
function heizungNormal(roh) {
  const h = istObjekt(roh) ? { ...roh } : {};
  for (const f of ['soll', 'ist']) h[f] = Math.max(0, ganz(h[f], 0));
  for (const f of ['min', 'max', 'schritt']) h[f] = zahl(h[f], 0);
  h.schritt = Math.max(0, h.schritt);
  return h;
}
const seiteOptNormal = (roh) => ({ ...(istObjekt(roh) ? roh : {}), ziel: Math.max(0, ganz(istObjekt(roh) ? roh.ziel : 0, 0)) });

/** Block „diagramm“ (3.1) vervollständigen; im Editor immer 4 Reihen (leere werden beim Speichern hinten abgeschnitten) */
function diagrammNormal(roh) {
  const d = istObjekt(roh) ? { ...roh } : {};
  d.zeitraum = ZEITRAEUME.some(([z]) => z === d.zeitraum) ? d.zeitraum : '24h';
  d.gestapelt = !!d.gestapelt;
  d.legende = d.legende !== false;
  const r = (Array.isArray(d.reihen) ? d.reihen : []).slice(0, MAX_REIHEN).map((x) => {
    const q = istObjekt(x) ? x : {};
    return { ...q, variable: Math.max(0, ganz(q.variable, 0)), name: q.name == null ? '' : String(q.name).slice(0, MAX_TEXT),
      farbe: ganz(q.farbe, -1), art: q.art === 'zaehler' ? 'zaehler' : 'wert' };
  });
  while (r.length < MAX_REIHEN) r.push(leereReihe());
  d.reihen = r;
  return d;
}

/** Block „werte“ (kacheln-5 2) vervollständigen; immer genau 4 Reihen */
function werteNormal(roh) {
  const w = istObjekt(roh) ? { ...roh } : {};
  const r = (Array.isArray(w.reihen) ? w.reihen : []).slice(0, MAX_REIHEN).map((x) => {
    const q = istObjekt(x) ? x : {};
    return { ...q, variable: Math.max(0, ganz(q.variable, 0)), name: q.name == null ? '' : String(q.name).slice(0, MAX_TEXT),
      symbol: q.symbol == null ? '' : String(q.symbol), farbe: ganz(q.farbe, -1) };
  });
  while (r.length < MAX_REIHEN) r.push(leererWert());
  w.reihen = r;
  return w;
}

function kameraNormal(roh) {
  const c = istObjekt(roh) ? { ...roh } : {};
  for (const f of ['url', 'benutzer', 'passwort']) c[f] = c[f] == null ? '' : String(c[f]);
  c.intervall = grenze(ganz(c.intervall, 10), 2, 300);
  c.vollbild_intervall = grenze(ganz(c.vollbild_intervall, 2), 1, 30);
  return c;
}

/** Block „spotify“ (kacheln-4 2) für beide Typen; uri/name (Favorit) nur, wenn vorhanden */
function spotifyNormal(roh) {
  const s = istObjekt(roh) ? { ...roh } : {};
  s.instanz = Math.max(0, ganz(s.instanz, 0));
  s.intervall = grenze(ganz(s.intervall, 5), 3, 60);
  s.cover = s.cover !== false && s.cover !== 0;
  s.favoriten = (Array.isArray(s.favoriten) ? s.favoriten : []).filter(istObjekt).slice(0, MAX_SPOTIFY_FAV)
    .map((f) => ({ uri: f.uri == null ? '' : String(f.uri).trim(), name: f.name == null ? '' : String(f.name).slice(0, MAX_TEXT) }));
  if (hat(s, 'uri')) s.uri = s.uri == null ? '' : String(s.uri).trim();
  if (hat(s, 'name')) s.name = s.name == null ? '' : String(s.name).slice(0, MAX_TEXT);
  return s;
}

/** Kopfzeilen-Einstellungen (4.1); unbekannte Felder bleiben */
function kopfNormal(roh) {
  const k = istObjekt(roh) ? { ...roh } : {};
  for (const f of ['zeigen', 'titel', 'uhr', 'sekunden', 'datum', 'wochentag', 'wlan']) k[f] = hat(k, f) ? !!k[f] : KOPF_STANDARD[f];
  for (const f of ['temperatur', 'text']) k[f] = Math.max(0, ganz(k[f], 0));
  return k;
}
const kopfZeigen = () => !(zustand.kopf && zustand.kopf.zeigen === false);

/** Alte Energie-Balken (optionen.energie) in optionen.diagramm umwandeln (schnittstelle-kacheln-3.md 1) */
function balkenUmwandeln(k) {
  const o = k.optionen;
  if (k.typ !== 'balken' || !o.energie || o.diagramm) return;
  const quellen = (o.energie.quellen || []).filter((q) => q.variable > 0).slice(0, MAX_REIHEN);
  o.diagramm = diagrammNormal({
    zeitraum: 'heute', gestapelt: o.energie.ansicht !== 'einfach', legende: true,
    reihen: quellen.map((q) => ({
      variable: q.variable, farbe: q.farbe,
      name: q.name || (ROLLEN[q.rolle] ? ROLLEN[q.rolle].name.split(' (')[0] : q.rolle),
      art: q.art === 'zaehler' ? 'zaehler' : 'wert',
    })),
  });
  delete o.energie;
}

/** Feld „optionen“ (schnittstelle-kacheln-2.md 2) vervollständigen; unbekannte Felder bleiben */
function optionenNormal(roh) {
  let o = roh;
  if (typeof o === 'string') { try { o = o.trim() ? JSON.parse(o) : {}; } catch (_) { o = {}; } }
  o = istObjekt(o) ? { ...o } : {};
  if (hat(o, 'zeile2')) o.zeile2 = String(o.zeile2 == null ? '' : o.zeile2).slice(0, MAX_TEXT);
  if (hat(o, 'zustaende')) {
    o.zustaende = (Array.isArray(o.zustaende) ? o.zustaende : []).filter(istObjekt).slice(0, MAX_ZUSTAENDE).map((r) => ({
      ...r,
      op: ZUSTAND_OPS.some(([x]) => x === r.op) ? r.op : '=',
      wert: r.wert == null ? '' : String(r.wert),
      text: r.text == null ? '' : String(r.text).slice(0, MAX_TEXT),
      farbe: ganz(r.farbe, -1),
      symbol: r.symbol == null ? '' : String(r.symbol),
    }));
  }
  if (hat(o, 'trend')) {
    const h = ganz(istObjekt(o.trend) ? o.trend.stunden : 0, 0);
    o.trend = { ...(istObjekt(o.trend) ? o.trend : {}), stunden: TREND_STUFEN.some(([s]) => s === h) ? h : 0 };
  }
  if (hat(o, 'energie')) {
    const e = istObjekt(o.energie) ? { ...o.energie } : {};
    e.quellen = (Array.isArray(e.quellen) ? e.quellen : []).filter(istObjekt).map((q) => ({
      ...q, rolle: String(q.rolle || ''), variable: ganz(q.variable, 0), farbe: ganz(q.farbe, -1), umkehren: !!q.umkehren,
    }));
    o.energie = e;
  }
  if (hat(o, 'kalender')) {
    const kal = istObjekt(o.kalender) ? o.kalender : {};
    o.kalender = { ...kal, instanz: ganz(kal.instanz, 0), tage: grenze(ganz(kal.tage, 7), 1, 31), max: grenze(ganz(kal.max, 6), 1, 20) };
  }
  if (hat(o, 'wetter')) {
    const w = istObjekt(o.wetter) ? o.wetter : {};
    o.wetter = { ...w, instanz: Math.max(0, ganz(w.instanz, 0)), tage: grenze(ganz(w.tage, 5), 0, WETTER_MAX_TAGE) };
  }
  if (hat(o, 'diagramm')) o.diagramm = diagrammNormal(o.diagramm);
  if (hat(o, 'werte')) o.werte = werteNormal(o.werte);
  if (hat(o, 'kamera')) o.kamera = kameraNormal(o.kamera);
  if (hat(o, 'spotify')) o.spotify = spotifyNormal(o.spotify);
  if (hat(o, 'rollo')) o.rollo = rolloNormal(o.rollo);
  if (hat(o, 'heizung')) o.heizung = heizungNormal(o.heizung);
  if (hat(o, 'seite')) o.seite = seiteOptNormal(o.seite);
  return o;
}

/** Leere Teile von „optionen“ weglassen (beim Speichern); Diagramm: unbelegte Reihen am Ende weg */
function optionenSauber(o) {
  const r = { ...(o || {}) };
  if (!r.zeile2) delete r.zeile2;
  if (!r.zustaende || !r.zustaende.length) delete r.zustaende;
  if (!r.trend || !r.trend.stunden) delete r.trend;
  if (r.diagramm) {
    const reihen = r.diagramm.reihen.slice();
    while (reihen.length && !(reihen[reihen.length - 1].variable > 0)) reihen.pop();
    r.diagramm = { ...r.diagramm, reihen };
  }
  // Spotify: Favoriten ohne URI weglassen
  if (r.spotify && Array.isArray(r.spotify.favoriten)) r.spotify = { ...r.spotify, favoriten: r.spotify.favoriten.filter((f) => f.uri) };
  return r;
}

/** Geladene Kachel vervollständigen; unbekannte Felder (z. B. id) bleiben erhalten */
function kachelNormal(roh) {
  const k = Object.assign(neueKachel(), roh || {});
  k._uid = neueUid();
  for (const f of ['seite', 'x', 'y', 'variable', 'skript']) k[f] = ganz(k[f], 0);
  k.b = Math.max(1, ganz(k.b, 1));
  k.h = Math.max(1, ganz(k.h, 1));
  if (!TYPEN.some(([t]) => t === k.typ)) k.typ = 'schalter';
  for (const f of ['text', 'symbol', 'symbol_aktiv']) k[f] = k[f] == null ? '' : String(k[f]);
  k.text = k.text.slice(0, MAX_TEXT);
  k.farbe = ganz(k.farbe, -1);
  k.farbe_aktiv = ganz(k.farbe_aktiv, -1);
  k.min = zahl(k.min, 0);
  k.max = zahl(k.max, 100);
  k.optionen = optionenNormal(k.optionen);
  balkenUmwandeln(k);
  typOptionen(k);
  return k;
}

/** Zum Typ gehörende Optionsblöcke anlegen (energie, diagramm, kalender, kamera, spotify, werte, wetter) */
function typOptionen(k) {
  const o = k.optionen;
  if (k.typ === 'werte' && !o.werte) o.werte = werteStandard();
  if (k.typ === 'energie' && !o.energie) o.energie = energieStandard('energie');
  if (DIAGRAMM.has(k.typ) && !o.diagramm) o.diagramm = diagrammStandard();
  if (k.typ === 'kalender' && !o.kalender) o.kalender = kalenderStandard();
  if (k.typ === 'wetter' && !o.wetter) o.wetter = wetterStandard();
  if (k.typ === 'kamera' && !o.kamera) o.kamera = kameraStandard();
  if (k.typ === 'spotify' && !o.spotify) o.spotify = spotifyStandard();
  if (k.typ === 'rollo' && !o.rollo) o.rollo = rolloStandard();
  if (k.typ === 'heizung' && !o.heizung) o.heizung = heizungStandard();
  if (k.typ === 'seite' && !o.seite) o.seite = seiteStandard();
  if (k.typ === 'spotify_fav') {
    if (!o.spotify) o.spotify = spotifyFavStandard();
    if (!hat(o.spotify, 'uri')) o.spotify.uri = '';
    if (!hat(o.spotify, 'name')) o.spotify.name = '';
  }
}

/** Mindestgröße unterschritten? → {b, h} der Mindestgröße, sonst null */
function zuKlein(k) {
  const m = MINDEST[k.typ];
  return m && (k.b < m.b || k.h < m.h) ? m : null;
}

function seiteNormal(roh) {
  return {
    ...(roh || {}),
    name: roh && roh.name != null ? String(roh.name) : 'Seite',
    spalten: grenze(ganz(roh && roh.spalten, 2), 2, 8),
    zeilen: grenze(ganz(roh && roh.zeilen, 3), 2, 8),
  };
}

/** Layout zum Speichern (ohne interne Felder) */
function layoutDaten() {
  return {
    seiten: zustand.seiten.map((s) => ({ ...s })),
    kacheln: zustand.kacheln.map(({ _uid, ...k }) => ({ ...k, optionen: optionenSauber(k.optionen) })),
    kopf: { ...zustand.kopf },
  };
}
const layoutJson = () => JSON.stringify(layoutDaten());
const ungespeichert = () => geladen && layoutJson() !== gespeichert;

const gewaehlt = () => zustand.kacheln.find((k) => k._uid === ui.auswahl) || null;
const kachelnAuf = (s) => zustand.kacheln.filter((k) => k.seite === s);

function schnappschuss() {
  return JSON.stringify({ z: zustand, a: ui.auswahl, s: ui.seite });
}
function wiederherstellen(json) {
  const d = JSON.parse(json);
  zustand = d.z;
  ui.auswahl = d.a;
  ui.seite = Math.min(d.s, zustand.seiten.length - 1);
  ui.leer = null;
}

/**
 * Jede Änderung am Layout läuft hierüber: Schnappschuss, Änderung, Neuzeichnen.
 * opt.gruppe: aufeinanderfolgende Änderungen derselben Gruppe (Tippen) = ein Schritt.
 * opt.teile: was neu gezeichnet wird (Standard: alles).
 */
function aendern(fn, opt = {}) {
  const jetzt = Date.now();
  const vorher = schnappschuss();
  const gruppiert = opt.gruppe && opt.gruppe === letzteGruppe && jetzt - letzteGruppeZeit < 2000;
  fn();
  if (schnappschuss() === vorher) return;      // nichts geändert
  if (!gruppiert) {
    rueck.push(vorher);
    if (rueck.length > MAX_VERLAUF) rueck.shift();
  }
  vor = [];
  letzteGruppe = opt.gruppe || null;
  letzteGruppeZeit = jetzt;
  fehlerText = '';
  zeichne(opt.teile || 'alles');
}

function rueckgaengig() {
  if (!rueck.length) return;
  vor.push(schnappschuss());
  wiederherstellen(rueck.pop());
  letzteGruppe = null;
  zeichne('alles');
}
function wiederholen() {
  if (!vor.length) return;
  rueck.push(schnappschuss());
  wiederherstellen(vor.pop());
  letzteGruppe = null;
  zeichne('alles');
}

/** Neuzeichnen: 'alles' oder Liste aus seiten, vorschau, einst, bib, kopf */
function zeichne(teile) {
  const t = teile === 'alles' ? ['seiten', 'einst', 'bib', 'kopf'] : teile;
  if (t.includes('seiten')) renderSeiten();
  else if (t.includes('vorschau')) renderVorschauen();
  if (t.includes('einst')) renderEinstellungen();
  if (t.includes('bib')) renderBibliothek();
  renderKopf();
}

function waehle(uid) {
  ui.auswahl = uid;
  const k = gewaehlt();
  if (k && zustand.seiten[k.seite]) ui.seite = k.seite;
  if (uid) { ui.leer = null; ui.kopfEinst = false; }
  zeichne(['vorschau', 'einst']);
}

/** Einstellungsfeld „Kopfzeile“ öffnen (Klick auf eine Kopfzeile oder Seitenmenü) */
function kopfEinstOeffnen(seite) {
  ui.kopfEinst = true;
  ui.auswahl = null; ui.leer = null; ui.einstOffen = true;
  if (zustand.seiten[seite]) ui.seite = seite;
  zeichne(['vorschau', 'einst']);
}

// ================================================================ Kopfleiste
function renderKopf() {
  $('#instanzName').textContent = instanz.name || 'Wanddisplay';
  const dt = $('#displayTyp');
  dt.textContent = geladen ? displayText() : '';
  dt.title = displayName ? `${displayName} (${DISPLAY_B} × ${DISPLAY_H} Pixel)` : `${DISPLAY_B} × ${DISPLAY_H} Pixel`;
  $('#instanzTopic').textContent = [instanz.topic, instanz.id ? 'ID ' + instanz.id : ''].filter(Boolean).join(' · ');
  $('#btnRueck').disabled = !rueck.length;
  $('#btnVor').disabled = !vor.length;
  $('#zoomWert').textContent = Math.round(ui.zoom * 100) + ' %';
  const st = $('#status');
  const offen = ungespeichert();
  st.className = 'status';
  if (!geladen) {
    st.textContent = fehlerText || 'Wird geladen …';
    if (fehlerText) st.classList.add('fehler');
  } else if (speichertGerade) {
    st.textContent = 'Wird gespeichert …';
  } else if (fehlerText) {
    st.textContent = fehlerText;
    st.classList.add('fehler');
  } else if (offen) {
    st.textContent = 'Ungespeicherte Änderungen';
    st.classList.add('ungespeichert');
  } else {
    st.textContent = 'Alles gespeichert';
    st.classList.add('ok');
  }
  st.title = st.textContent;
  $('#btnSpeichern').disabled = !geladen || speichertGerade || (!offen && !fehlerText);
}

// ================================================================ Vorschau (wie Display)

function wertFuer(k) {
  return k.variable > 0 && hat(werte, k.variable) ? werte[k.variable] : null;
}

// ---------------------------------------------------------------- Zustandsregeln (wie Modul, Vorgabe 2.2)
const zahlAusText = (s) => { const t = String(s == null ? '' : s).trim().replace(',', '.'); return t === '' ? NaN : Number(t); };

/** Rohwert der Kachel-Variable: {art: 'bool'|'zahl'|'text', v} */
function rohwert(k, w) {
  const o = bibIndex.get(k.variable);
  const vtyp = o ? o.vtyp : (typeof w.zahl === 'number' ? 2 : 3);
  if (vtyp === 0) return { art: 'bool', v: w.zahl != null ? !!Number(w.zahl) : !!w.an };
  if (vtyp === 3) return { art: 'text', v: String(w.wert == null ? '' : w.wert) };
  return { art: 'zahl', v: zahl(w.zahl, NaN) };
}

function regelPasst(r, roh) {
  if (r.op === '*') return true;
  if (!roh) return false;
  if (r.op === '=' || r.op === '!=') {
    let gleich;
    if (roh.art === 'bool') {
      const s = String(r.wert).trim().toLowerCase();
      const b = s === 'true' || s === '1' ? true : (s === 'false' || s === '0' ? false : null);
      gleich = b !== null && b === roh.v;
    } else if (roh.art === 'text') {
      gleich = roh.v.trim().toLowerCase() === String(r.wert).trim().toLowerCase();
    } else {
      const z = zahlAusText(r.wert);
      gleich = Number.isFinite(z) && Number.isFinite(roh.v) && Math.abs(z - roh.v) < 1e-9;
    }
    return r.op === '=' ? gleich : !gleich;
  }
  const a = roh.art === 'bool' ? (roh.v ? 1 : 0) : (roh.art === 'text' ? zahlAusText(roh.v) : roh.v);
  const b = zahlAusText(r.wert);
  if (!Number.isFinite(a) || !Number.isFinite(b)) return false;
  return r.op === '<' ? a < b : r.op === '<=' ? a <= b : r.op === '>' ? a > b : a >= b;
}

/** Erste passende Regel → {index, regel} oder null */
function zustandErgebnis(k, w) {
  const regeln = (k.optionen && k.optionen.zustaende) || [];
  if (!regeln.length || !(k.variable > 0)) return null;
  const roh = w ? rohwert(k, w) : null;
  const i = regeln.findIndex((r) => regelPasst(r, roh));
  return i < 0 ? null : { index: i, regel: regeln[i] };
}

// ---------------------------------------------------------------- Trend (api=verlauf) und Vorschau-Pakete (api=vorschau)
const trendCache = new Map();      // "id|stunden" → {p, min, max, fehler, zeit, laeuft}
const vorschauCache = new Map();   // Schlüssel → {paket, fehler, zeit, laeuft}
const letztesPaket = new Map();    // Kachel-uid → zuletzt gezeigtes echtes Paket (gegen Flackern)
let neuZeichnenRaf = 0, neuZeichnenEinst = false;

/** Nach Abschluss einer Abfrage Vorschau (und Einstellungen, wenn dort nichts fokussiert ist) neu zeichnen */
function spaeterNeuZeichnen(einst) {
  neuZeichnenEinst = neuZeichnenEinst || einst;
  if (neuZeichnenRaf) return;
  neuZeichnenRaf = requestAnimationFrame(() => {
    neuZeichnenRaf = 0;
    if (zug || !geladen) return;
    renderVorschauen();
    if (neuZeichnenEinst && gewaehlt() && !$('#einstellungen').contains(document.activeElement)) renderEinstellungen();
    neuZeichnenEinst = false;
  });
}

const trendStunden = (k) => (k.optionen && k.optionen.trend ? ganz(k.optionen.trend.stunden, 0) : 0);

/** Trenddaten einer Kachel (holt sie bei Bedarf); null = kein Trend eingestellt */
function trendFuer(k) {
  const h = trendStunden(k);
  if (!h || !(k.variable > 0) || SPEZIAL.has(k.typ)) return null;
  const o = bibIndex.get(k.variable);
  if (o && o.vtyp === 3) return { p: null, fehler: 'Text-Variablen haben keinen Trend.' };
  if (!geladen) return null;
  const key = k.variable + '|' + h;
  let c = trendCache.get(key);
  if (!c || (!c.laeuft && Date.now() - c.zeit > TREND_ALTER)) {
    const alt = c;
    c = { p: alt ? alt.p : null, min: alt ? alt.min : '', max: alt ? alt.max : '', fehler: '', zeit: Date.now(), laeuft: true };
    trendCache.set(key, c);
    holeJson(`?api=verlauf&id=${k.variable}&stunden=${h}`)
      .then((d) => {
        if (!d.ok) throw new Error(d.fehler || 'Kein Verlauf');
        c.p = Array.isArray(d.p) && d.p.length > 1 ? d.p.map((v) => grenze(zahl(v, 500), 0, 1000)) : null;
        c.min = d.min == null ? '' : String(d.min);
        c.max = d.max == null ? '' : String(d.max);
        if (!c.p) c.fehler = 'Keine Verlaufsdaten';
      })
      .catch((e) => { c.p = null; c.fehler = e.message; })
      .finally(() => { c.laeuft = false; c.zeit = Date.now(); spaeterNeuZeichnen(true); });
  }
  return c;
}

/** Trendlinie im unteren Drittel (Vorgabe 2.3): dünne Linie + leichte Füllung, Textfarbe 60 % */
function trendSvg(p, breite, hoehe, farbe) {
  const w = breite, h = Math.max(8, Math.round(hoehe / 3));
  const pts = p.map((v, i) => `${(i / (p.length - 1) * w).toFixed(1)},${(3 + (1 - v / 1000) * (h - 6)).toFixed(1)}`).join(' ');
  return sv('svg', { class: 'dv-trend', width: w, height: h, viewBox: `0 0 ${w} ${h}`, preserveAspectRatio: 'none' },
    sv('polygon', { points: `0,${h} ${pts} ${w},${h}`, fill: farbe, 'fill-opacity': 0.14 }),
    sv('polyline', { points: pts, fill: 'none', stroke: farbe, 'stroke-opacity': 0.6, 'stroke-width': 3, 'stroke-linejoin': 'round' }));
}

/** Energie-Beispiel nur mit Feldern der belegten Rollen (schnittstelle-kacheln-3.md 2), Rechnung wie Modul */
function energieBeispiel(e) {
  const belegt = new Set((e.quellen || []).filter((q) => q.variable > 0).map((q) => q.rolle));
  const ist = (...r) => r.some((x) => belegt.has(x));
  const p = { v: 1 };
  const z = (f) => p[f] || 0;
  if (e.modus === 'tag') {
    const B = { pv: 23400, bezug: 8200, einsp: 15100, laden: 3100, entl: 2400, haus: 14800, gas: 12300, wasser: 412 };
    const R = { pv: ['pv'], bezug: ['netz', 'netz_bezug'], einsp: ['netz', 'netz_einsp'], laden: ['akku', 'akku_laden'],
      entl: ['akku', 'akku_entladen'], haus: ['haus'], gas: ['gas'], wasser: ['wasser'] };
    for (const [f, r] of Object.entries(R)) if (ist(...r)) p[f] = B[f];
    if (p.haus === undefined && (hat(p, 'pv') || hat(p, 'bezug'))) p.haus = Math.max(0, z('bezug') + z('pv') + z('entl') - z('einsp') - z('laden'));
    const direkt = Math.max(0, z('pv') - z('einsp') - z('laden'));
    p.r = [z('bezug'), direkt, z('entl')];
    if (p.haus) p.co2 = Math.min(100, Math.round((direkt + z('entl')) / p.haus * 100));
    return p;
  }
  const B = { pv: 4210, netz: -1520, akku: -800, soc: 64, haus: 1890, gas: 1800, wasser: 120 };
  const R = { pv: 'pv', netz: 'netz', akku: 'akku', soc: 'akku_soc', haus: 'haus', gas: 'gas', wasser: 'wasser' };
  for (const [f, r] of Object.entries(R)) if (ist(r)) p[f] = B[f];
  if (p.haus === undefined && (hat(p, 'pv') || hat(p, 'netz') || hat(p, 'akku'))) p.haus = Math.max(0, z('netz') + z('pv') + z('akku'));
  const direkt = Math.max(0, z('pv') - Math.max(0, -z('netz')) - Math.max(0, -z('akku')));
  p.r = [Math.max(0, z('netz')), direkt, Math.max(0, z('akku'))];
  if (p.haus) p.co2 = Math.min(100, Math.round((direkt + Math.max(0, z('akku'))) / p.haus * 100));
  return p;
}

// ---------------------------------------------------------------- Diagramme (balken / linie)
/** Raster (Anzahl, Intervall s) nach Typ und Zeitraum (3.2) */
function diagrammRaster(typ, zeitraum) {
  const r = (DIAGRAMM_RASTER[zeitraum] || DIAGRAMM_RASTER['24h'])[typ === 'linie' ? 'linie' : 'balken'];
  return { n: r[0], dt: r[1] };
}
/** Belegte Reihen mit Index (für Standardfarbe) und aufgelöster Farbe */
function belegteReihen(k) {
  const d = (k.optionen && k.optionen.diagramm) || {};
  return (d.reihen || []).map((r, i) => ({ ...r, i, fb: r.farbe >= 0 ? r.farbe : REIHE_FARBEN[i % REIHE_FARBEN.length] }))
    .filter((r) => r.variable > 0);
}
/** „Schöne“ Achse mit 3–5 Beschriftungen; letzte mit Einheit */
function schoeneAchse(mn, mx, e) {
  if (!Number.isFinite(mn) || !Number.isFinite(mx)) { mn = 0; mx = 1; }
  if (mx - mn < 1e-9) { mx = mn + (Math.abs(mn) > 1 ? Math.abs(mn) * 0.2 : 1); }
  const roh = (mx - mn) / 4;
  const p10 = 10 ** Math.floor(Math.log10(roh));
  const schritt = [1, 2, 2.5, 5, 10].map((x) => x * p10).find((s) => s >= roh - 1e-12);
  const a = Math.floor(mn / schritt + 1e-9) * schritt, b = Math.ceil(mx / schritt - 1e-9) * schritt;
  const st = Math.min(3, (String(+schritt.toPrecision(3)).split('.')[1] || '').length);
  const txt = [];
  for (let v = a; v <= b + schritt / 2; v += schritt) txt.push(dez(Math.abs(v) < 1e-9 ? 0 : v, st));
  if (e && txt.length) txt[txt.length - 1] += ' ' + e;
  return { min: a, max: b, txt };
}
const pseudo = (s) => { const x = Math.sin(s * 12.9898) * 43758.5453; return x - Math.floor(x); };
/** Einheit aus dem formatierten Wert („21,5 °C“ → „°C“) */
function einheitAusWert(o) {
  const m = String(o && o.wert != null ? o.wert : '').match(/^-?[\d.,]+\s*(\S.*)$/);
  return m ? m[1] : '';
}

/** Beispielpaket wie MQTT diagramm/<id> (3.3), nur für belegte Reihen */
function diagrammBeispiel(k) {
  const d = (k.optionen && k.optionen.diagramm) || diagrammStandard();
  const { n, dt } = diagrammRaster(k.typ, d.zeitraum);
  const jetzt = Date.now() / 1000;
  let t0, ji;
  if (d.zeitraum === 'heute') {
    const t = new Date(); t.setHours(0, 0, 0, 0);
    t0 = t.getTime() / 1000;
    ji = grenze(Math.floor((jetzt - t0) / dt), 0, n - 1);
  } else if (dt >= 86400) {
    const t = new Date(); t.setHours(0, 0, 0, 0); t.setDate(t.getDate() - (n - 1));
    t0 = t.getTime() / 1000; ji = n - 1;
  } else {
    t0 = Math.floor(jetzt / dt) * dt - (n - 1) * dt; ji = n - 1;
  }
  const g = (x, m, b) => Math.exp(-((x - m) ** 2) / b);
  const reihen = belegteReihen(k);
  const p = { v: 1, t0: Math.round(t0), dt, n, jetzt: ji, r: [], lg: [] };
  reihen.forEach((rh, j) => {
    const o = bibIndex.get(rh.variable) || {};
    const wv = werte[rh.variable] || {};
    const basis = Number.isFinite(Number(wv.zahl)) && wv.zahl !== null ? Number(wv.zahl) : 20;
    const zaehler = rh.art === 'zaehler';
    const e = zaehler ? (/~Electricity/i.test(o.profil || '') || !o.profil ? 'kWh' : einheitAusWert(o)) : einheitAusWert(o);
    const w = [];
    for (let s = 0; s <= ji; s++) {
      const dz = new Date((t0 + s * dt) * 1000);
      const std = dz.getHours() + dz.getMinutes() / 60 + dt / 7200;
      let v;
      if (zaehler) {
        const kw = j % 2 === 0 ? Math.max(0, Math.sin(Math.PI * (std - 6) / 14)) * 3.2 * (std >= 6 && std <= 20 ? 1 : 0)
          : 0.3 + 0.9 * g(std, 7, 2) + 0.7 * g(std, 12.5, 3) + 1.4 * g(std, 19, 4);
        v = dt >= 86400 ? (j % 2 === 0 ? 17 : 12) * (0.6 + 0.8 * pseudo(s + j * 31)) : kw * dt / 3600 * (0.85 + 0.3 * pseudo(s + j * 7));
      } else {
        const amp = Math.max(Math.abs(basis) * 0.08, 1.5);
        v = basis + amp * Math.sin(2 * Math.PI * (std - 15) / 24) + (pseudo(s + j * 17) - 0.5) * amp * (dt >= 7200 ? 1.2 : 0.3);
      }
      w.push(Math.round(v * 1000) / 1000);
    }
    p.r.push({ w, e });
    const name = rh.name || o.name || `Reihe ${rh.i + 1}`;
    const summe = w.reduce((a, b) => a + b, 0);
    p.lg.push(zaehler ? `${name} ${dez(summe, summe < 100 ? 1 : 0)} ${e}`.trim() : `${name} ${wv.wert != null && wv.wert !== '' ? wv.wert : dez(w[w.length - 1] || 0, 1) + (e ? ' ' + e : '')}`);
  });
  p.y = diagrammAchse(k, p);
  return p;
}

/** Achse aus den Werten (Rückfall, wenn das Paket keine „y“ hat) */
function diagrammAchse(k, p) {
  const d = (k.optionen && k.optionen.diagramm) || {};
  const reihen = (p.r || []).map((r) => (Array.isArray(r.w) ? r.w : []));
  let mn = Infinity, mx = -Infinity;
  const stapel = k.typ === 'balken' && d.gestapelt;
  for (let s = 0; s < (p.n || 0); s++) {
    let summe = 0;
    for (const w of reihen) {
      const v = w[s];
      if (v === null || v === undefined || !Number.isFinite(Number(v))) continue;
      if (stapel) summe += Math.max(0, v); else { mn = Math.min(mn, v); mx = Math.max(mx, v); }
    }
    if (stapel) mx = Math.max(mx, summe);
  }
  if (k.typ === 'balken' || stapel) mn = Math.min(0, Number.isFinite(mn) ? mn : 0);
  const e = ((p.r || [])[0] || {}).e || '';
  return schoeneAchse(mn, mx, e);
}

/** Beispielpaket (wenn keine Quellen/keine Antwort), Formate wie energie-kacheln.md 2.2 / Vorgabe 4.5 */
function beispielPaket(k) {
  const e = (k.optionen && k.optionen.energie) || {};
  if (k.typ === 'energie') return energieBeispiel(e);
  if (DIAGRAMM.has(k.typ)) return diagrammBeispiel(k);
  if (k.typ === 'kamera') return {};
  if (k.typ === 'spotify') return spotifyBeispiel();
  if (k.typ === 'wetter') return wetterBeispiel(k);
  // kalender
  const t0 = new Date(); t0.setHours(0, 0, 0, 0);
  const s = (tag, h, m) => Math.floor(t0.getTime() / 1000) + tag * 86400 + h * 3600 + m * 60;
  const jetzt = Date.now() / 1000;
  const t = [
    { s: s(0, 15, 0), e: s(0, 16, 0), g: false, ti: 'Zahnarzt', o: 'Praxis Dr. M.', f: 0x3498db },
    { s: s(0, 19, 30), e: s(0, 21, 0), g: false, ti: 'Training', o: 'Sporthalle', f: 0x2ecc71 },
    { s: s(1, 0, 0), e: s(2, 0, 0), g: true, ti: 'Müllabfuhr Gelb', o: '', f: 0xf1c40f },
    { s: s(1, 18, 30), e: s(1, 20, 0), g: false, ti: 'Elternabend', o: 'Grundschule', f: -1 },
    { s: s(3, 0, 0), e: s(4, 0, 0), g: true, ti: 'Geburtstag Lea', o: '', f: 0xe74c3c },
    { s: s(5, 10, 0), e: s(5, 12, 0), g: false, ti: 'Flohmarkt', o: 'Marktplatz', f: -1 },
  ].filter((x) => x.e > jetzt);
  return { v: 1, ts: Math.floor(jetzt), t };
}

/** Beispielpaket wetter (schnittstelle-kacheln-6.md 2), „tage“ auf optionen.wetter.tage gekürzt */
function wetterBeispiel(k) {
  const o = (k.optionen && k.optionen.wetter) || {};
  const n = grenze(ganz(o.tage, 5), 0, WETTER_MAX_TAGE);
  const WT = ['So', 'Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa'];
  const roh = [   // Symbol, Text, Max, Min, Regen %, Regen mm
    ['cloud-rain', 'Regen', 6.1, 2.0, 80, 4.2], ['cloud-sun', 'Teilweise bewölkt', 7.0, 1.5, 20, 0.0],
    ['cloud', 'Bedeckt', 5.4, 0.8, 30, 0.3], ['sun', 'Klar', 3.2, -2.4, 0, 0.0],
    ['snowflake', 'Schnee', 0.9, -3.1, 70, 2.5], ['cloud-showers-heavy', 'Starkregen', 8.3, 3.9, 90, 12.4],
    ['cloud-sun', 'Überwiegend klar', 9.1, 4.2, 10, 0.0],
  ];
  const h = new Date();
  const tage = roh.slice(0, n).map(([sym, txt, max, min, rp, rmm], i) => {
    const d = new Date(h.getFullYear(), h.getMonth(), h.getDate() + i);
    const iso = `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
    return { d: iso, wt: WT[d.getDay()], sym, txt, max, min, rp, rmm };
  });
  return { v: 1, ts: Math.floor(Date.now() / 1000),
    jetzt: { t: 4.3, g: 1.2, rh: 87, wind: 14, n: 0.2, code: 61, sym: 'cloud-rain', txt: 'Regen' }, tage };
}

/** Hat die Kachel Datenquellen, für die sich eine Abfrage lohnt? */
function hatQuellen(k) {
  const o = k.optionen || {};
  if (k.typ === 'kalender') return !!(o.kalender && o.kalender.instanz > 0);
  if (k.typ === 'wetter') return !!(o.wetter && o.wetter.instanz > 0);
  if (DIAGRAMM.has(k.typ)) return belegteReihen(k).length > 0;
  if (k.typ === 'kamera') return false;
  if (k.typ === 'spotify') return spotifyInstanzDa(o.spotify && o.spotify.instanz);
  return ((o.energie && o.energie.quellen) || []).some((q) => q.variable > 0);
}

/** Paket für energie/balken/linie/kalender/spotify/wetter: echte Daten aus api=vorschau, sonst Beispiel */
function vorschauDaten(k) {
  if (!geladen || !hatQuellen(k)) return { paket: beispielPaket(k), beispiel: true, fehler: '' };
  const o = k.optionen || {};
  const key = JSON.stringify([k.typ, k.typ === 'kalender' ? o.kalender : k.typ === 'wetter' ? o.wetter : k.typ === 'spotify' ? o.spotify.instanz : DIAGRAMM.has(k.typ)
    ? [o.diagramm.zeitraum, o.diagramm.gestapelt, belegteReihen(k).map((r) => [r.variable, r.name, r.art])] : o.energie]);
  let c = vorschauCache.get(key);
  if (!c || (!c.laeuft && Date.now() - c.zeit > VORSCHAU_ALTER)) {
    const alt = c;
    c = { paket: alt ? alt.paket : null, fehler: '', zeit: Date.now(), laeuft: true };
    vorschauCache.set(key, c);
    if (vorschauCache.size > 80) vorschauCache.delete(vorschauCache.keys().next().value);
    const { _uid, ...body } = k;
    body.optionen = optionenSauber(body.optionen);
    holeJson('?api=vorschau', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) })
      .then((d) => {
        if (!d.ok || !istObjekt(d.paket)) throw new Error(d.fehler || 'Keine Vorschau');
        c.paket = d.paket;
      })
      .catch((e) => { c.paket = null; c.fehler = e.message; })
      .finally(() => { c.laeuft = false; c.zeit = Date.now(); spaeterNeuZeichnen(true); });
  }
  // Rückfall während einer neuen Abfrage nur bei gleicher Darstellung (Typ/Modus/Ansicht)
  const lk = [k._uid, k.typ, (o.energie && (o.energie.modus || o.energie.ansicht)) || '',
    o.diagramm ? o.diagramm.zeitraum + belegteReihen(k).length : ''].join('|');
  if (c.paket) { letztesPaket.set(lk, c.paket); return { paket: c.paket, beispiel: false, fehler: '' }; }
  if (c.laeuft && letztesPaket.has(lk)) return { paket: letztesPaket.get(lk), beispiel: false, fehler: '' };
  return { paket: beispielPaket(k), beispiel: true, fehler: c.laeuft ? '' : c.fehler };
}

// ---------------------------------------------------------------- Zahlenformate der Energiekacheln
function fmtW(w) {
  const a = Math.abs(w), sg = w < 0 ? '-' : '';
  if (a < 1000) return sg + Math.round(a) + ' W';
  return sg + dez(a / 1000, a < 10000 ? 2 : 1) + ' kW';
}
const fmtWh = (w) => (Math.abs(w) < 1000 ? Math.round(w) + ' Wh' : dez(w / 1000, Math.abs(w) < 100000 ? 1 : 0) + ' kWh');
const fmtLiter = (l, gas) => (gas || l >= 1000 ? dez(l / 1000, l < 10000 ? 2 : 1) + ' m³' : Math.round(l) + ' l');

/** Farbe einer Rolle: Quelle der Kachel (erste vorhandene der Liste) oder Standard */
function rollenFarbe(k, rollen) {
  const quellen = (k.optionen && k.optionen.energie && k.optionen.energie.quellen) || [];
  for (const r of rollen) {
    const q = quellen.find((x) => x.rolle === r);
    if (q && q.farbe >= 0) return q.farbe;
  }
  return ROLLEN[rollen[0]] ? ROLLEN[rollen[0]].farbe : FARBE_CO2;
}

const titelPx = (f) => grenze(Math.round(f.wert * 0.85), 14, 34);

function titelZeile(k, f, rechts) {
  if (!k.text && !rechts) return null;
  return el('div', { class: 'dv-titelzeile', style: { fontSize: titelPx(f) + 'px' } },
    el('span', { class: 'dv-titel', text: k.text }), rechts || null);
}

/** energie: Kreise im 3×3-Raster (energie-kacheln.md 5.3), Linien zum Haus, laufende Punkte im Modus „Leistung“ */
function energieInhalt(k, p, B, H, f, tf) {
  const e = (k.optionen && k.optionen.energie) || {};
  const tag = e.modus === 'tag';
  const th = k.text || e.umschalten ? Math.round(titelPx(f) * ZEILE_TEXT) + 12 : 8;
  const cw = (B - 16) / 3, ch = (H - th - 8) / 3;
  const vpx = grenze(Math.round(Math.min(cw, ch) * 0.17), 11, f.wert);
  const r = Math.max(6, Math.min(cw * 0.3, (ch - vpx * 2.2 - 4) / 2));
  const rh = Math.max(r, Math.min(cw * 0.46, ch * 0.5));
  const hat_ = (x) => p[x] !== undefined && p[x] !== null;
  const kn = [];
  const neu = (id, rollen, symbol, wert, zeile2, fluss) => kn.push({ id, rollen, symbol, wert, zeile2, fluss });
  if (tag) {
    if (hat_('pv')) neu('pv', ['pv'], 'sun', fmtWh(p.pv), null, 0);
    if (hat_('bezug') || hat_('einsp')) neu('netz', ['netz_bezug', 'netz'], 'bolt', '+' + fmtWh(p.bezug || 0), hat_('einsp') ? '-' + fmtWh(p.einsp) : null, 0);
    if (hat_('entl') || hat_('laden')) neu('akku', ['akku_entladen', 'akku'], 'battery-half', '+' + fmtWh(p.entl || 0), hat_('laden') ? '-' + fmtWh(p.laden) : null, 0);
    if (hat_('gas')) neu('gas', ['gas'], 'fire', fmtLiter(p.gas, true), null, 0);
    if (hat_('wasser')) neu('wasser', ['wasser'], 'droplet', fmtLiter(p.wasser), null, 0);
  } else {
    if (hat_('pv')) neu('pv', ['pv'], 'sun', fmtW(p.pv), null, p.pv);
    if (hat_('netz')) neu('netz', ['netz', 'netz_bezug'], 'bolt', fmtW(p.netz), null, p.netz);
    if (hat_('akku') || hat_('soc')) neu('akku', ['akku', 'akku_soc'], 'battery-half', hat_('akku') ? fmtW(p.akku) : p.soc + ' %', hat_('akku') && hat_('soc') ? p.soc + ' %' : null, p.akku || 0);
    if (hat_('gas')) neu('gas', ['gas'], 'fire', fmtW(p.gas), null, p.gas);
    if (hat_('wasser')) neu('wasser', ['wasser'], 'droplet', Math.round(p.wasser) + ' l/h', null, p.wasser * 10);
  }
  if (hat_('co2') && e.co2 !== false) neu('co2', ['co2'], 'leaf', p.co2 + ' %', 'CO₂-frei', 0);
  const POS = { co2: [0, 0], pv: [2, 0], gas: [0, 1], netz: [2, 1], wasser: [0, 2], akku: [2, 2] };
  const hx = 8 + cw * 1.5, hy = th + ch * 1.5;
  const s = sv('svg', { class: 'dv-energie', width: B, height: H, viewBox: `0 0 ${B} ${H}` });
  const linien = sv('g'), punkte = sv('g'), kreise = sv('g');
  s.append(linien, punkte, kreise);
  for (const n of kn) {
    const [c, z] = POS[n.id];
    n.x = 8 + cw * (c + 0.5);
    n.y = th + ch * (z + 0.5) - vpx * (n.zeile2 ? 1.05 : 0.6);
    n.farbe = hex(n.id === 'co2' ? FARBE_CO2 : rollenFarbe(k, n.rollen));
    if (n.id !== 'co2') {
      const dx = hx - n.x, dy = hy - n.y, l = Math.hypot(dx, dy) || 1;
      const a = { x: n.x + dx / l * (r + 4), y: n.y + dy / l * (r + 4) };
      const b = { x: hx - dx / l * (rh + 6), y: hy - dy / l * (rh + 6) };
      linien.append(sv('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, stroke: n.farbe, 'stroke-width': 3, 'stroke-opacity': 0.4 }));
      const P = Math.abs(n.fluss);
      if (!tag && P >= 20) {
        // Geschwindigkeit wie Firmware: 18 + 90·(log10(P)−1)/3 px/s, Punktabstand 28 px
        const v = grenze(18 + 90 * (Math.log10(P) - 1) / 3, 18, 120);
        const [q, zl] = n.fluss > 0 ? [a, b] : [b, a];
        punkte.append(sv('line', { x1: q.x, y1: q.y, x2: zl.x, y2: zl.y, stroke: n.farbe, 'stroke-width': 8,
          'stroke-linecap': 'round', 'stroke-dasharray': '0.1 28', class: 'dv-fluss', style: { animationDuration: (28 / v).toFixed(2) + 's' } }));
      }
    }
    kreise.append(sv('circle', { cx: n.x, cy: n.y, r, fill: 'rgba(0,0,0,0.22)', stroke: n.farbe, 'stroke-width': 3 }));
    kreise.append(sv('text', { x: n.x, y: n.y, 'text-anchor': 'middle', 'dominant-baseline': 'central', class: 'dv-svg-sym',
      'font-size': Math.round(r * 0.95), fill: n.farbe }, glyphe(symbolCode(n.symbol))));
    kreise.append(sv('text', { x: n.x, y: n.y + r + vpx * 0.95, 'text-anchor': 'middle', 'font-size': vpx, fill: tf }, n.wert));
    if (n.zeile2) {
      kreise.append(sv('text', { x: n.x, y: n.y + r + vpx * 2.0, 'text-anchor': 'middle', 'font-size': Math.round(vpx * 0.8), fill: tf, 'fill-opacity': 0.75 }, n.zeile2));
    }
  }
  // Haus mit Ring (Netz, PV, Akku)
  if (hat_('haus') || kn.length) {
    const fh = hex(rollenFarbe(k, ['haus']));
    const rr = rh - 3, C = 2 * Math.PI * rr;
    kreise.append(sv('circle', { cx: hx, cy: hy, r: rh - 8, fill: 'rgba(0,0,0,0.22)' }));
    kreise.append(sv('circle', { cx: hx, cy: hy, r: rr, fill: 'none', stroke: 'rgba(255,255,255,0.14)', 'stroke-width': 6 }));
    const ring = Array.isArray(p.r) ? p.r.map((x) => Math.max(0, zahl(x, 0))) : [];
    const summe = ring.reduce((a, b) => a + b, 0);
    if (summe > 0) {
      const farben = [rollenFarbe(k, ['netz', 'netz_bezug']), rollenFarbe(k, ['pv']), rollenFarbe(k, ['akku', 'akku_entladen'])];
      let start = 0;
      ring.forEach((x, i) => {
        const l = x / summe * C;
        if (l > 0.5) {
          kreise.append(sv('circle', { cx: hx, cy: hy, r: rr, fill: 'none', stroke: hex(farben[i] || 0x888888), 'stroke-width': 6,
            'stroke-dasharray': `${l.toFixed(2)} ${C.toFixed(2)}`, 'stroke-dashoffset': (-start).toFixed(2), transform: `rotate(-90 ${hx} ${hy})` }));
        }
        start += l;
      });
    }
    kreise.append(sv('text', { x: hx, y: hy - rh * 0.22, 'text-anchor': 'middle', 'dominant-baseline': 'central', class: 'dv-svg-sym',
      'font-size': Math.round(rh * 0.55), fill: fh }, glyphe(symbolCode('house'))));
    if (hat_('haus')) {
      kreise.append(sv('text', { x: hx, y: hy + rh * 0.42, 'text-anchor': 'middle', 'dominant-baseline': 'central', 'font-size': vpx, fill: tf },
        tag ? fmtWh(p.haus) : fmtW(p.haus)));
    }
  }
  const rechts = e.umschalten ? el('span', { class: 'dv-modus', text: tag ? 'heute' : 'jetzt' }) : null;
  const leer = !kn.length && !hat_('haus') ? hinweisElement('Variablen zuordnen', f) : null;
  return [s, titelZeile(k, f, rechts), leer];
}

/** Editor-Hinweis mitten in einer Spezialkachel (z. B. „Variablen zuordnen“) */
function hinweisElement(text, f, symbol) {
  return el('div', { class: 'dv-hinweis', style: { fontSize: grenze(Math.round(f.wert * 0.6), 13, 26) + 'px' } },
    symbol ? el('div', { class: 'dv-sym', text: glyphe(symbolCode(symbol)), style: { fontSize: Math.round(f.sym * 0.8) + 'px' } }) : null,
    el('div', { text }));
}

/** balken / linie (schnittstelle-kacheln-3.md 3.3): Achse links (y.txt), Zeitachse unten, Legende oben */
function diagrammInhalt(k, p, B, H, f, tf) {
  const d = (k.optionen && k.optionen.diagramm) || diagrammStandard();
  const reihen = belegteReihen(k);
  const titel = titelZeile(k, f);
  if (!reihen.length) return [titel, hinweisElement('Variablen zuordnen', f, k.typ === 'linie' ? 'chart-line' : 'chart-column')];
  const apx = grenze(Math.round(f.wert * 0.5), 11, 20);
  const n = grenze(ganz(p.n, 0), 0, 400), dt = Math.max(60, ganz(p.dt, 3600)), t0 = ganz(p.t0, 0);
  const daten = (Array.isArray(p.r) ? p.r : []).slice(0, reihen.length)
    .map((r) => (Array.isArray(r && r.w) ? r.w.map((v) => (v === null || v === undefined || !Number.isFinite(Number(v)) ? null : Number(v))) : []));
  const y = istObjekt(p.y) && Array.isArray(p.y.txt) && Number.isFinite(Number(p.y.min)) && Number.isFinite(Number(p.y.max)) && Number(p.y.max) > Number(p.y.min)
    ? { min: Number(p.y.min), max: Number(p.y.max), txt: p.y.txt.map(String) } : diagrammAchse(k, p);
  // Kopf: Titel, darunter Legende
  let oben = 8;
  if (titel) oben += Math.round(titelPx(f) * ZEILE_TEXT) + 4;
  let legende = null;
  if (d.legende) {
    const lpx = grenze(Math.round(f.wert * 0.55), 12, 22);
    const texte = Array.isArray(p.lg) ? p.lg.map(String) : [];
    legende = el('div', { class: 'dv-legende', style: { top: oben + 'px', fontSize: lpx + 'px' } },
      reihen.map((r, j) => el('span', { class: 'dv-leg' },
        el('span', { class: 'dv-leg-punkt', style: { background: hex(r.fb) } }),
        el('span', { class: 'dv-leg-text', text: texte[j] || r.name || (bibIndex.get(r.variable) || {}).name || `Reihe ${r.i + 1}` }))));
    oben += Math.round(lpx * ZEILE_TEXT) + 4;
  }
  const achseB = Math.max(...y.txt.map((t) => textBreite(t, apx)), 10);
  const x0 = 14 + achseB + 6, x1 = B - 16;
  const yo = oben + Math.round(apx * 0.6), yu = H - 12 - Math.round(apx * ZEILE_TEXT);
  const s = sv('svg', { class: 'dv-balken', width: B, height: H, viewBox: `0 0 ${B} ${H}` });
  if (yu - yo < 8 || x1 - x0 < 8 || !n) return [s, titel, legende];
  const yPos = (v) => yu - (grenze(v, y.min, y.max) - y.min) / (y.max - y.min) * (yu - yo);
  // Achse links mit Hilfslinien
  const m = y.txt.length;
  y.txt.forEach((t, i) => {
    const yy = m > 1 ? yu - i / (m - 1) * (yu - yo) : yu;
    s.append(sv('line', { x1: x0, y1: yy, x2: x1, y2: yy, stroke: tf, 'stroke-opacity': i === 0 ? 0.35 : 0.12, 'stroke-width': i === 0 ? 1.5 : 1 }));
    s.append(sv('text', { x: x0 - 6, y: yy, 'text-anchor': 'end', 'dominant-baseline': 'central', 'font-size': apx, fill: tf, 'fill-opacity': 0.6 }, t));
  });
  const slot = (x1 - x0) / n;
  const jetzt = p.jetzt == null ? n - 1 : ganz(p.jetzt, n - 1);
  if (k.typ === 'balken') {
    const luecke = Math.max(1, Math.min(4, slot * 0.2));
    const stapel = !!d.gestapelt;
    const bw = stapel ? slot - luecke : (slot - luecke) / Math.max(1, daten.length);
    const null_ = yPos(Math.max(y.min, Math.min(0, y.max)));
    for (let i = 0; i < n; i++) {
      const deck = i === jetzt ? 1 : 0.85;
      let summe = 0;
      daten.forEach((w, j) => {
        const v = w[i];
        if (v === null || v === undefined) return;
        const x = x0 + i * slot + luecke / 2 + (stapel ? 0 : j * bw);
        if (stapel) {
          const unten = yPos(summe), oben_ = yPos(summe + Math.max(0, v));
          summe += Math.max(0, v);
          if (unten - oben_ > 0.3) s.append(sv('rect', { x, y: oben_, width: bw, height: unten - oben_, fill: hex(reihen[j].fb), 'fill-opacity': deck }));
        } else {
          const yv = yPos(v);
          const top = Math.min(yv, null_), hh = Math.abs(null_ - yv);
          if (hh > 0.3) s.append(sv('rect', { x, y: top, width: Math.max(0.5, bw - (daten.length > 1 ? 0.5 : 0)), height: hh, fill: hex(reihen[j].fb), 'fill-opacity': deck }));
        }
      });
    }
  } else {
    daten.forEach((w, j) => {
      let pts = [];
      const fertig = () => {
        if (pts.length > 1) s.append(sv('polyline', { points: pts.join(' '), fill: 'none', stroke: hex(reihen[j].fb), 'stroke-width': 3, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' }));
        else if (pts.length === 1) { const [px, py] = pts[0].split(','); s.append(sv('circle', { cx: px, cy: py, r: 2.5, fill: hex(reihen[j].fb) })); }
        pts = [];
      };
      for (let i = 0; i < n; i++) {
        const v = w[i];
        if (v === null || v === undefined) { fertig(); continue; }
        pts.push(`${(x0 + (i + 0.5) * slot).toFixed(1)},${yPos(v).toFixed(1)}`);
      }
      fertig();
    });
  }
  // Zeitachse: 4–6 Marken, HH bzw. TT. bei Tagesraster
  const spanne = n * dt, tag = spanne > 2 * 86400;
  const marken = [];
  if (tag) {
    const schritt = [1, 2, 3, 5, 7, 10, 15].find((x) => spanne / 86400 / x <= 6) || 15;
    const start = new Date(t0 * 1000); start.setHours(0, 0, 0, 0);
    for (let i = 0, dz = new Date(start); i < 400; i++, dz.setDate(dz.getDate() + 1)) {
      const ts = dz.getTime() / 1000;
      if (ts >= t0 + spanne) break;
      if (ts < t0 || (i % schritt)) continue;
      marken.push([ts + (dt >= 86400 ? dt / 2 : 0), String(dz.getDate()).padStart(2, '0') + '.']);
    }
  } else {
    const schritt = [1, 2, 3, 4, 6, 8, 12].find((x) => spanne / 3600 / x <= 6) || 12;
    const dz = new Date(t0 * 1000); dz.setMinutes(0, 0, 0);
    for (let i = 0; i < 200; i++, dz.setHours(dz.getHours() + 1)) {
      const ts = dz.getTime() / 1000;
      if (ts >= t0 + spanne) break;
      if (ts < t0 || dz.getHours() % schritt) continue;
      marken.push([ts, String(dz.getHours()).padStart(2, '0')]);
    }
  }
  for (const [ts, t] of marken) {
    const x = x0 + (ts - t0) / dt * slot;
    const w = textBreite(t, apx);
    s.append(sv('text', { x: grenze(x, x0 + w / 2, x1 - w / 2), y: H - 10, 'text-anchor': 'middle', 'font-size': apx, fill: tf, 'fill-opacity': 0.6 }, t));
  }
  return [s, titel, legende];
}

// ---------------------------------------------------------------- Kamera (schnittstelle-kacheln-3.md 5)
const kameraBilder = new Map();   // Schlüssel → {img, zeit, fehler, intervall, laedt}

/** Gespeicherter Index der Kamerakachel (Bildabruf über den WebHook erst nach dem Speichern), sonst -1 */
function kameraIndex(k) {
  const i = zustand.kacheln.indexOf(k);
  const g = gespeicherteKacheln[i];
  if (i < 0 || !g || g.typ !== 'kamera') return -1;
  const a = (k.optionen && k.optionen.kamera) || {}, b = (g.optionen && g.optionen.kamera) || {};
  return a.url && a.url === b.url && a.benutzer === b.benutzer && a.passwort === b.passwort ? i : -1;
}

function kameraInhalt(k, B, H, f) {
  const c = (k.optionen && k.optionen.kamera) || {};
  const titel = titelZeile(k, f);
  if (!c.url) return [hinweisElement('Kamera-Adresse eintragen', f, 'camera'), titel];
  const idx = kameraIndex(k);
  if (idx < 0) return [hinweisElement('Erst speichern – dann Kamerabild', f, 'camera'), titel];
  const b = Math.round(B), h = Math.round(H);
  const key = `${idx}|${b}|${h}|${c.url}`;
  let e = kameraBilder.get(key);
  if (!e) {
    const img = el('img', { class: 'dv-kamera', alt: '', draggable: 'false' });
    e = { img, zeit: 0, fehler: '', laedt: false, idx, b, h };
    img.addEventListener('load', () => { e.laedt = false; e.fehler = ''; e.img.classList.remove('fehler'); kameraStatus(e); });
    img.addEventListener('error', () => { e.laedt = false; e.fehler = 'kein Bild'; e.img.classList.add('fehler'); kameraStatus(e); });
    kameraBilder.set(key, e);
    if (kameraBilder.size > 40) kameraBilder.delete(kameraBilder.keys().next().value);
  }
  e.intervall = grenze(ganz(c.intervall, 10), 2, 300);
  e.status = el('div', { class: 'dv-kamera-status', hidden: !e.fehler },
    el('span', { class: 'dv-sym', text: glyphe(symbolCode('camera')), style: { fontSize: Math.round(f.sym * 0.7) + 'px' } }),
    el('span', { text: e.fehler || 'kein Bild', style: { fontSize: grenze(Math.round(f.wert * 0.6), 13, 26) + 'px' } }));
  if (!e.zeit) kameraLaden(e);
  return [e.img, e.status, titel];
}
function kameraStatus(e) { if (e.status) e.status.hidden = !e.fehler; }
function kameraLaden(e) {
  e.zeit = Date.now();
  e.laedt = true;
  e.img.src = `${API}?kamera=${e.idx}&b=${e.b}&h=${e.h}&t=${e.zeit}`;
}
/** Bilder im Intervall nachladen – nur sichtbare (im Seitenbereich, Fenster sichtbar) */
function kamerasAktualisieren() {
  if (document.hidden || !kameraBilder.size) return;
  const bereich = $('#seitenBereich').getBoundingClientRect();
  for (const e of kameraBilder.values()) {
    if (e.laedt || !e.img.isConnected || Date.now() - e.zeit < e.intervall * 1000) continue;
    const r = e.img.getBoundingClientRect();
    if (r.right < bereich.left || r.left > bereich.right || r.bottom < bereich.top || r.top > bereich.bottom) continue;
    kameraLaden(e);
  }
}

// ---------------------------------------------------------------- Spotify (schnittstelle-kacheln-4.md)
const spotifyInstanzDa = (id) => id > 0 && (bibliothek.spotify || []).some((x) => x.id === id);

/** Beispiel wie MQTT spotify/<id> (4) */
function spotifyBeispiel() {
  return { v: 1, s: 'play', t: 'Bohemian Rhapsody', a: 'Queen', al: 'A Night at the Opera', len: 355, pos: 83,
    ts: Math.floor(Date.now() / 1000), vol: 40, vol_ok: 1, sh: 0, rp: 0, like: 1, dev: 'Küche', c: '', dis: [], err: '' };
}

/** Gespeicherter Index der Spotify-Kachel (Cover über den WebHook erst nach dem Speichern), sonst -1 */
function spotifyIndex(k) {
  const i = zustand.kacheln.indexOf(k);
  const g = gespeicherteKacheln[i];
  if (i < 0 || !g || g.typ !== 'spotify') return -1;
  const a = (k.optionen && k.optionen.spotify) || {}, b = (g.optionen && g.optionen.spotify) || {};
  return a.instanz > 0 && a.instanz === b.instanz && b.cover !== false ? i : -1;
}

const spotifyBilder = new Map();   // Schlüssel idx|Größe|Hash → img (no-store: nicht bei jedem Neuzeichnen neu laden)

/** Cover: echtes Bild über ?cover= (gespeicherte Kachel, echte Daten, Hash vorhanden), darunter immer graues Feld mit Note */
function spotifyCover(k, p, groesse, echt) {
  const g = Math.max(16, Math.round(groesse));
  const box = el('div', { class: 'dv-sp-cover', style: { width: g + 'px', height: g + 'px' } },
    el('div', { class: 'dv-sym', text: glyphe(symbolCode('music')), style: { fontSize: Math.round(g * 0.4) + 'px' } }));
  const idx = spotifyIndex(k);
  if (echt && p.c && idx >= 0) {
    const key = `${idx}|${g}|${p.c}`;
    let img = spotifyBilder.get(key);
    if (!img) {
      img = el('img', { class: 'dv-sp-bild', alt: '', draggable: 'false' });
      img.addEventListener('error', () => { img.hidden = true; });
      img.src = `${API}?cover=${idx}&b=${g}&h=${g}&c=${encodeURIComponent(String(p.c))}`;
      spotifyBilder.set(key, img);
      if (spotifyBilder.size > 20) spotifyBilder.delete(spotifyBilder.keys().next().value);
    }
    box.append(img);
  }
  return box;
}

/** spotify: h = 1 Cover links + Text/Tasten rechts, Balken unten; h ≥ 2 Cover oben, darunter Text, Fortschritt, Tasten (8) */
function spotifyInhalt(k, p, B, H, f, echt) {
  const aus = p.s === 'aus' || !p.s;
  const fehler = p.err ? String(p.err) : '';
  const quer = k.h === 1;
  const tpx = grenze(Math.round(f.wert * 0.8), 14, 34);
  const apx = grenze(Math.round(tpx * 0.8), 12, 28);
  // Tasten gross (wie Firmware: quer ~2/5 der Hoehe, hoch ~1/5 der Breite)
  const kpx = grenze(Math.round(k.h === 1 ? H * 0.3 : B * 0.16), 16, 96);
  const dis = new Set(Array.isArray(p.dis) ? p.dis.map(String) : []);
  const logo = symbolCode('spotify') || symbolCode('music');
  const titel = el('div', { class: 'dv-sp-titel', style: { fontSize: tpx + 'px' } },
    el('span', { class: 'dv-sym dv-sp-logo', text: glyphe(logo) }),
    el('span', { class: 'dv-sp-text', text: aus ? 'Kein Gerät aktiv' : String(p.t || '') }));
  // Fehler ersetzt die Interpretenzeile (rot)
  const zeile2 = fehler ? el('div', { class: 'dv-sp-zeile dv-sp-fehler', text: fehler, style: { fontSize: apx + 'px' } })
    : aus ? null : el('div', { class: 'dv-sp-zeile', text: String(p.a || ''), style: { fontSize: apx + 'px' } });
  const taste = (sym, gesperrt) => el('span', { class: 'dv-sp-taste' + (gesperrt ? ' aus' : ''), text: glyphe(symbolCode(sym)), style: { fontSize: kpx + 'px' } });
  const spielt = p.s === 'play';
  const tasten = aus
    ? el('div', { class: 'dv-sp-tasten' }, el('span', { class: 'dv-sp-geraet', text: 'Gerät wählen', style: { fontSize: apx + 'px' } }))
    : el('div', { class: 'dv-sp-tasten', style: { gap: Math.round(kpx * 0.9) + 'px' } }, taste('backward-step', dis.has('prev')),
      taste(spielt ? 'pause' : 'play', dis.has(spielt ? 'pause' : 'play')), taste('forward-step', dis.has('next')));
  const len = Math.max(0, zahl(p.len, 0));
  const jetzt = Date.now() / 1000;
  const pos = grenze(zahl(p.pos, 0) + (spielt ? Math.max(0, jetzt - zahl(p.ts, jetzt)) : 0), 0, len || 0);
  const balken = aus ? null : el('div', { class: 'dv-sp-balken' },
    el('div', { class: 'dv-sp-balken-voll', style: { width: (len > 0 ? pos / len * 100 : 0).toFixed(1) + '%' } }));
  const box = el('div', { class: 'dv-sp' + (quer ? ' quer' : '') });
  const pad = 12;
  if (quer) {
    const cg = H - 2 * pad - 8;
    box.append(aus || cg < 24 ? null : spotifyCover(k, p, cg, echt),
      el('div', { class: 'dv-sp-rechts' }, titel, zeile2, tasten), balken);
  } else {
    const textH = Math.round(tpx * ZEILE_TEXT) + (zeile2 ? Math.round(apx * ZEILE_TEXT) : 0) + Math.round(kpx * 1.2) + (balken ? 4 : 0) + 4 * 6;
    const cg = Math.min(B - 2 * pad, H - 2 * pad - textH);
    box.append(aus || cg < 24 ? null : spotifyCover(k, p, cg, echt), titel, zeile2, balken, tasten);
  }
  return [box];
}

/** kalender: 1 × 1 nächster Termin, größer Liste mit Tagesüberschriften (Vorgabe 5) */
function kalenderInhalt(k, p, B, H, f) {
  const box = el('div', { class: 'dv-kal' });
  const lpx = grenze(Math.round(f.wert * 0.75), 14, 30);
  const tz = { timeZone: 'Europe/Berlin' };
  const tagKey = (ms) => new Date(ms).toLocaleDateString('de-DE', tz);
  const hhmm = (s) => new Date(s * 1000).toLocaleTimeString('de-DE', { ...tz, hour: '2-digit', minute: '2-digit' });
  const jetzt = Date.now();
  const tagText = (s) => {
    const ms = Math.max(s * 1000, jetzt);
    if (tagKey(ms) === tagKey(jetzt)) return 'Heute';
    if (tagKey(ms) === tagKey(jetzt + 86400000)) return 'Morgen';
    const d = new Date(ms);
    return d.toLocaleDateString('de-DE', { ...tz, weekday: 'short' }).replace('.', '') + ' ' + d.toLocaleDateString('de-DE', { ...tz, day: '2-digit', month: '2-digit' });
  };
  const zeit = (t) => (t.g ? '' : (t.s * 1000 <= jetzt ? 'bis ' + hhmm(t.e) : hhmm(t.s)));
  const termine = (Array.isArray(p.t) ? p.t : []).filter(istObjekt);
  const titel = titelZeile(k, f);
  if (titel) box.append(titel);
  if (!termine.length) {
    box.append(el('div', { class: 'dv-kal-leer', text: 'Keine Termine', style: { fontSize: lpx + 'px' } }));
    return [box];
  }
  if (k.b === 1 && k.h === 1) {
    const t = termine[0];
    box.append(el('div', { class: 'dv-kal-zeit', text: tagText(t.s) + (zeit(t) ? ' ' + zeit(t) : ''), style: { fontSize: lpx + 'px' } }),
      el('div', { class: 'dv-kal-titel', text: String(t.ti || ''), style: { fontSize: Math.round(lpx * 1.15) + 'px' } }));
    return [box];
  }
  let tagAlt = '';
  for (const t of termine) {
    const tg = tagText(t.s);
    if (tg !== tagAlt) {
      box.append(el('div', { class: 'dv-kal-tag', text: tg, style: { fontSize: Math.round(lpx * 0.8) + 'px' } }));
      tagAlt = tg;
    }
    const fb = ganz(t.f, -1);
    box.append(el('div', { class: 'dv-kal-zeile', style: { fontSize: lpx + 'px' } },
      el('span', { class: 'dv-kal-punkt', style: { background: fb >= 0 ? hex(fb) : 'rgba(255,255,255,0.5)' } }),
      zeit(t) ? el('span', { class: 'dv-kal-uhr', text: zeit(t) }) : null,
      el('span', { class: 'dv-kal-ti', text: String(t.ti || '') })));
  }
  return [box];
}

/** Belegte Werte-Reihen (kacheln-5 2: Variable > 0 und vorhanden) mit Index i */
function belegteWerte(k) {
  const w = (k.optionen && k.optionen.werte) || {};
  const da = (id) => bibIndex.has(id) || hat(werte, id) || !bibliothek.objekte.length;
  return (w.reihen || []).map((r, i) => ({ ...r, i })).filter((r) => r.variable > 0 && da(r.variable));
}

/** werte (kacheln-5 5): Überschrift, bis 4 Reihen Name (klein, Symbol davor) und Wert (groß);
 *  breiter als hoch und n ≥ 3 → 2 × 2, sonst untereinander; 1 × 1: Name links, Wert rechts in einer Zeile */
function werteInhalt(k, B, H, f) {
  const belegt = belegteWerte(k);
  const zeilen = belegt.length ? belegt.map((r) => {
    const w = hat(werte, r.variable) ? werte[r.variable] : null;
    const o = bibIndex.get(r.variable);
    return { name: r.name || (o && o.name) || `#${r.variable}`, symbol: r.symbol, farbe: r.farbe,
      text: w && w.wert != null && w.wert !== '' ? String(w.wert) : '–' };
  }) : [{ name: 'Temperatur', symbol: 'temperature-half', farbe: -1, text: '21,5 °C' }];   // ohne Variable: Beispiel
  const box = el('div', { class: 'dv-werte' });
  const titel = titelZeile(k, f);
  if (titel) box.append(titel);
  const th = titel ? Math.round(titelPx(f) * ZEILE_TEXT) + 4 : 0;
  const n = zeilen.length;
  const raster = k.b > k.h && n >= 3;
  const sp = raster ? 2 : 1, ze = raster ? 2 : n;
  const lueckeX = 16, lueckeY = 4;
  const cw = (B - 32 - (sp - 1) * lueckeX) / sp;
  const ch = Math.max(10, (H - 16 - th - (ze - 1) * lueckeY) / ze);
  const eins = k.b === 1 && k.h === 1;
  // größte Schriftstufe, bei der alle Reihen ohne Rollen passen (untereinander bevorzugt, sonst nebeneinander)
  const namePx = (s) => TEXT_STUFEN.find((x) => x <= Math.round(s * 0.6)) || TEXT_STUFEN[TEXT_STUFEN.length - 1];
  const breitesterWert = (s) => Math.max(...zeilen.map((z) => textBreite(z.text, s)));
  let wahl = null;
  for (const s of TEXT_STUFEN) {
    const np = namePx(s);
    const wb = breitesterWert(s);
    if (!eins && zeilenHoehe(np) + zeilenHoehe(s) <= ch && wb <= cw) { wahl = { s, np, unter: true }; break; }
    if (zeilenHoehe(s) <= ch && wb <= cw * 0.6) { wahl = { s, np, unter: false }; break; }
  }
  if (!wahl) { const s = TEXT_STUFEN[TEXT_STUFEN.length - 1]; wahl = { s, np: s, unter: false }; }
  const gitter = el('div', { class: 'dv-werte-gitter', style: {
    top: (8 + th) + 'px', gridTemplateColumns: `repeat(${sp}, minmax(0, 1fr))`, gridTemplateRows: `repeat(${ze}, ${ch}px)`,
    columnGap: lueckeX + 'px', rowGap: lueckeY + 'px' } });
  for (const z of zeilen) {
    const cp = symbolCode(z.symbol);
    gitter.append(el('div', { class: 'dv-werte-reihe' + (wahl.unter ? ' unter' : '') },
      el('div', { class: 'dv-werte-name', style: { fontSize: wahl.np + 'px' } },
        cp ? el('span', { class: 'dv-werte-sym', text: glyphe(cp) }) : null,
        el('span', { class: 'dv-werte-nt', text: z.name })),
      el('div', { class: 'dv-werte-wert', text: z.text, style: { fontSize: wahl.s + 'px', color: z.farbe >= 0 ? hex(z.farbe) : null } })));
  }
  box.append(gitter);
  if (!belegt.length) box.append(el('div', { class: 'dv-beispiel', text: 'Beispiel', title: 'Keine Variable zugeordnet – das Display zeigt „Keine Werte“.' }));
  return [box];
}

/** wetter (kacheln-6 4): 1 × 1 Symbol, Temperatur, Text; breiter als hoch (b > h): links „jetzt“, rechts Tagesspalten
 *  (so viele, wie mit ≥ 70 px passen); sonst oben „jetzt“ groß, darunter Tageszeilen. Ohne Daten: Symbol cloud, „–“ */
function wetterInhalt(k, p, B, H, f) {
  const j = istObjekt(p.jetzt) ? p.jetzt : null;
  const tage = (Array.isArray(p.tage) ? p.tage : []).filter(istObjekt);
  const zahlDa = (z) => z !== null && z !== undefined && z !== '' && Number.isFinite(Number(z));
  const grad = (z) => (zahlDa(z) ? dez(Number(z), 1) + '°' : '–');
  const gradGanz = (z) => (zahlDa(z) ? (Math.round(Number(z)) || 0) + '°' : '–');
  const sym = (name) => glyphe(symbolCode(name) || symbolCode('cloud'));
  const regen = (t) => (zahlDa(t.rp) && Number(t.rp) >= 10 ? Math.round(Number(t.rp)) + ' %' : '');
  const temp = grad(j && j.t);
  const txt = j ? String(j.txt || '') : '';
  const gefuehlt = j && zahlDa(j.g) ? 'gefühlt ' + grad(j.g) : '';

  const box = el('div', { class: 'dv-wetter' });
  const titel = titelZeile(k, f);
  if (titel) box.append(titel);
  const th = titel ? Math.round(titelPx(f) * ZEILE_TEXT) + 4 : 0;
  const innenB = Math.max(10, B - 32), innenH = Math.max(10, H - 16 - th);
  const flaeche = el('div', { class: 'dv-wetter-flaeche', style: { top: (8 + th) + 'px' } });
  box.append(flaeche);
  const klein = grenze(Math.round(Math.min(innenH * 0.1, innenB * 0.07)), 14, 24);

  // „jetzt“: Symbol + Temperatur, so groß, dass beides in breite × hoehe passt (zeilen = weitere Textzeilen)
  const jetztKopf = (breite, hoehe, zeilen, nebeneinander) => {
    let spx = grenze(Math.round(hoehe * (nebeneinander ? 0.5 : 0.4)), 16, 140);
    let tpx = grenze(Math.round(spx * (nebeneinander ? 0.75 : 0.6)), 14, 96);
    const passt = () => {
      const h = nebeneinander ? Math.max(zeilenHoehe(spx, ZEILE_SYM), zeilenHoehe(tpx))
        : zeilenHoehe(spx, ZEILE_SYM) + zeilenHoehe(tpx);
      const b = nebeneinander ? spx * 1.3 + 8 + textBreite(temp, tpx) : Math.max(spx * 1.3, textBreite(temp, tpx));
      return h + zeilen * zeilenHoehe(klein) <= hoehe && b <= breite;
    };
    while ((spx > 16 || tpx > 14) && !passt()) { spx = Math.max(16, Math.round(spx * 0.9)); tpx = Math.max(14, Math.round(tpx * 0.9)); }
    return el('div', { class: 'dv-wetter-jk' + (nebeneinander ? ' neben' : '') },
      el('span', { class: 'dv-wetter-sym', text: sym(j && j.sym), style: { fontSize: spx + 'px' } }),
      el('span', { class: 'dv-wetter-temp', text: temp, style: { fontSize: tpx + 'px' } }));
  };
  const zeile = (text, cls = '') => (text ? el('div', { class: 'dv-wetter-z ' + cls, text, style: { fontSize: klein + 'px' } }) : null);

  // 1 × 1: großes Symbol, darunter Temperatur, darunter Zustandstext (gekürzt)
  if (k.b === 1 && k.h === 1) {
    flaeche.append(el('div', { class: 'dv-wetter-jetzt mitte' }, jetztKopf(innenB, innenH, txt ? 1 : 0, false), zeile(txt)));
    return [box];
  }

  // breiter als hoch: links „jetzt“, rechts Tagesspalten
  if (k.b > k.h) {
    const links = Math.round(Math.min(innenB * 0.45, Math.max(150, innenH * 1.2)));
    const n = Math.max(0, Math.min(tage.length, Math.floor((innenB - links - 12) / WETTER_SPALTE)));
    const lb = n ? links : innenB;
    const zeilen = (txt ? 1 : 0) + (gefuehlt ? 1 : 0);
    flaeche.append(el('div', { class: 'dv-wetter-jetzt', style: { width: lb + 'px' } },
      jetztKopf(lb, innenH, zeilen, true), zeile(txt), zeile(gefuehlt, 'blass')));
    if (n) {
      // Spalte: Wochentag, Symbol, Max, Min, Regen % – Schrift so, dass 4 Textzeilen + Symbol in die Höhe passen
      let cpx = grenze(Math.round(innenH * 0.12), 11, 26);
      let spx = grenze(Math.round(cpx * 1.6), 14, 48);
      while (cpx > 11 && 4 * zeilenHoehe(cpx) + zeilenHoehe(spx, ZEILE_SYM) > innenH) { cpx--; spx = grenze(Math.round(cpx * 1.6), 14, 48); }
      const spalten = el('div', { class: 'dv-wetter-spalten', style: { left: (lb + 12) + 'px' } });
      for (const t of tage.slice(0, n)) {
        spalten.append(el('div', { class: 'dv-wetter-spalte', style: { fontSize: cpx + 'px' }, title: String(t.txt || '') },
          el('div', { class: 'dv-wetter-wt', text: String(t.wt || '') }),
          el('div', { class: 'dv-wetter-sym', text: sym(t.sym), style: { fontSize: spx + 'px' } }),
          el('div', { class: 'dv-wetter-max', text: gradGanz(t.max) }),
          el('div', { class: 'dv-wetter-min', text: gradGanz(t.min) }),
          el('div', { class: 'dv-wetter-regen', text: regen(t) || ' ', style: { color: hex(WETTER_REGEN) } })));
      }
      flaeche.append(spalten);
    }
    return [box];
  }

  // höher als breit / 2 × 2 und größer: oben „jetzt“ groß, darunter Tageszeilen
  const details = [gefuehlt, j && zahlDa(j.rh) ? Math.round(Number(j.rh)) + ' %' : '', j && zahlDa(j.wind) ? Math.round(Number(j.wind)) + ' km/h' : '']
    .filter(Boolean).join(' · ');
  const zpx = grenze(Math.round(innenB * 0.065), 14, 26);
  const zeileH = zeilenHoehe(zpx) + 8;
  const obenH = Math.round(innenH * (tage.length ? 0.45 : 1));
  const zeilen = (txt ? 1 : 0) + (details ? 1 : 0);
  flaeche.append(el('div', { class: 'dv-wetter-jetzt mitte', style: { height: obenH + 'px' } },
    jetztKopf(innenB, obenH, zeilen, true), zeile(txt), zeile(details, 'blass')));
  const n = Math.max(0, Math.min(tage.length, Math.floor((innenH - obenH - 4) / zeileH)));
  if (n) {
    const liste = el('div', { class: 'dv-wetter-liste', style: { top: (obenH + 4) + 'px', fontSize: zpx + 'px' } });
    for (const t of tage.slice(0, n)) {
      liste.append(el('div', { class: 'dv-wetter-zeile', style: { height: zeileH + 'px' }, title: String(t.txt || '') },
        el('span', { class: 'dv-wetter-wt', text: String(t.wt || '') }),
        el('span', { class: 'dv-wetter-sym', text: sym(t.sym) }),
        el('span', { class: 'dv-wetter-regen', text: regen(t), style: { color: hex(WETTER_REGEN) } }),
        el('span', { class: 'dv-wetter-mm' },
          el('span', { class: 'dv-wetter-min', text: gradGanz(t.min) }), ' – ',
          el('span', { class: 'dv-wetter-max', text: gradGanz(t.max) }))));
    }
    flaeche.append(liste);
  }
  return [box];
}

/** energie / balken / linie / kalender / kamera / spotify / werte / wetter */
function spezialElement(k, breite, hoehe, f) {
  const bg = k.farbe >= 0 ? k.farbe : FARBE_KACHEL;
  const tf = textFarbe(bg);
  const e = el('div', { class: 'dv-kachel dv-spezial' + (k.typ === 'kamera' ? ' dv-kamera-kachel' : ''), style: {
    width: breite + 'px', height: hoehe + 'px', background: hex(bg), color: tf,
  } });
  if (k.typ === 'kamera') {
    e.append(...kameraInhalt(k, breite, hoehe, f).filter(Boolean));
    return e;
  }
  if (k.typ === 'werte') {
    e.append(...werteInhalt(k, breite, hoehe, f));
    return e;
  }
  const d = vorschauDaten(k);
  const p = istObjekt(d.paket) ? d.paket : {};
  const inhalt = k.typ === 'energie' ? energieInhalt(k, p, breite, hoehe, f, tf)
    : k.typ === 'spotify' ? spotifyInhalt(k, p, breite, hoehe, f, !d.beispiel)
      : k.typ === 'wetter' ? wetterInhalt(k, p, breite, hoehe, f)
        : DIAGRAMM.has(k.typ) ? diagrammInhalt(k, p, breite, hoehe, f, tf) : kalenderInhalt(k, p, breite, hoehe, f);
  e.append(...inhalt.filter(Boolean));
  const belegt = k.typ === 'kalender' || k.typ === 'spotify' || k.typ === 'wetter' || hatQuellen(k);
  if (d.beispiel && belegt) e.append(el('div', { class: 'dv-beispiel', text: 'Beispiel', title: d.fehler || 'Beispieldaten (keine Antwort von Symcon)' }));
  return e;
}

// ---------------------------------------------------------------- Rollo / Heizung / Gehe zu Seite (schnittstelle-kacheln-7.md)
/** Größte Schriftstufe ≤ max, bei der t in b × h passt */
const passPx = (t, b, h, max) => TEXT_STUFEN.find((s) => s <= max && textBreite(t, s) <= b && zeilenHoehe(s) <= h)
  || TEXT_STUFEN[TEXT_STUFEN.length - 1];
/** Formatierter Wert einer Variable aus api=bibliothek / api=werte ('' = keiner) */
const wertText = (id) => (id > 0 && hat(werte, id) && werte[id].wert != null && werte[id].wert !== '' ? String(werte[id].wert) : '');

/** rollo/heizung: api=vorschau → {paket, konfig} (Modul: rollo paket {t}, konfig {steuerbar};
 *  heizung paket {soll, st, it}, konfig {min, max, schritt, steuerbar, ist}); null = (noch) keine Antwort.
 *  Bis zur Antwort bzw. bei Fehler rechnet der Editor aus den Variablenwerten (api=bibliothek/werte). */
function eigenVorschau(k) {
  if (!geladen || k._bib) return null;   // Bibliotheksbilder: nur Variablenwerte, keine Abfrage je Objekt
  const o = (k.optionen && k.optionen[k.typ]) || {};
  if (k.typ === 'rollo' ? !(o.zustand > 0) : !(o.soll > 0 || o.ist > 0)) return null;
  const key = JSON.stringify([k.typ, o]);
  let c = vorschauCache.get(key);
  if (!c || (!c.laeuft && Date.now() - c.zeit > WERTE_INTERVALL)) {
    const alt = c;
    c = { paket: alt ? alt.paket : null, konfig: alt ? alt.konfig : null, fehler: '', zeit: Date.now(), laeuft: true };
    vorschauCache.set(key, c);
    if (vorschauCache.size > 80) vorschauCache.delete(vorschauCache.keys().next().value);
    const { _uid, ...body } = k;
    body.optionen = optionenSauber(body.optionen);
    holeJson('?api=vorschau', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) })
      .then((d) => {
        if (!d.ok || !istObjekt(d.paket)) throw new Error(d.fehler || 'Keine Vorschau');
        const neu = JSON.stringify([d.paket, d.konfig]) !== JSON.stringify([c.paket, c.konfig]);
        c.paket = d.paket; c.konfig = istObjekt(d.konfig) ? d.konfig : {};
        if (neu) spaeterNeuZeichnen(false);
      })
      .catch((e) => { c.paket = null; c.konfig = null; c.fehler = e.message; })
      .finally(() => { c.laeuft = false; c.zeit = Date.now(); });
  }
  return c.paket ? c : null;
}

/** Rollo steuerbar (2.2): Skript gesetzt oder Ziel-Variable (0 = Zustand) vorhanden mit Aktion */
function rolloSteuerbar(r) {
  if (r.skript > 0) return true;
  const id = r.ziel > 0 ? r.ziel : r.zustand;
  if (!(id > 0)) return false;
  const o = bibIndex.get(id);
  return o ? o.aktion !== false : !bibliothek.objekte.length;
}

/** Heizung: Bereich min/max/schritt (3.1): Editor-Feld > 0, sonst Profil der Soll-Variable (Bibliothek), sonst 5/30/0,5 */
function heizungBereich(h) {
  const o = h.soll > 0 ? bibIndex.get(h.soll) : null;
  const pmin = o ? zahl(o.min, NaN) : NaN, pmax = o ? zahl(o.max, NaN) : NaN;
  const profilOk = Number.isFinite(pmin) && Number.isFinite(pmax) && pmax > pmin;
  const min = h.min ? h.min : (profilOk ? pmin : HEIZUNG_STD.min);
  let max = h.max ? h.max : (profilOk ? pmax : HEIZUNG_STD.max);
  if (max <= min) max = min + 1;
  const ps = o ? zahl(o.schritt, 0) : 0;
  return { min, max, schritt: h.schritt > 0 ? h.schritt : (ps > 0 ? ps : HEIZUNG_STD.schritt) };
}

/** Paket wie MQTT heizung/<id> (3.3) aus den Variablenwerten: {soll, st, it}; ohne Soll-Variable Beispiel */
function heizungPaket(h) {
  if (!(h.soll > 0)) return { paket: { ...HEIZUNG_BEISPIEL }, beispiel: true };
  const p = {};
  const w = hat(werte, h.soll) ? werte[h.soll] : null;
  if (w && w.zahl != null && Number.isFinite(Number(w.zahl))) p.soll = Number(w.zahl);
  if (wertText(h.soll)) p.st = wertText(h.soll);
  if (h.ist > 0 && wertText(h.ist)) p.it = wertText(h.ist);
  return { paket: p, beispiel: false };
}

/** rollo (2.4): 1 × 1 / quadratisch Text, Zustand, Tasten nebeneinander; breiter als hoch: links Symbol/Text/Zustand,
 *  rechts Tasten übereinander; höher als breit: Text, Symbol, Zustand, darunter Tasten übereinander */
function rolloInhalt(k, B, H, f) {
  const r = (k.optionen && k.optionen.rollo) || rolloStandard();
  const beispiel = !(r.zustand > 0);
  const v = eigenVorschau(k);
  const zt = beispiel ? '45 %' : v ? String(v.paket.t == null || v.paket.t === '' ? '–' : v.paket.t) : (wertText(r.zustand) || '–');
  const aus = !beispiel && !(v && typeof v.konfig.steuerbar === 'boolean' ? v.konfig.steuerbar : rolloSteuerbar(r));
  const cp = symbolCode(k.symbol) || symbolCode('bars-staggered');
  const pad = 12, luecke = 8;
  const box = el('div', { class: 'dv-ro' + (k.b > k.h ? ' quer' : k.h > k.b ? ' hoch' : '') });
  const taste = (sym, b, h) => el('div', { class: 'dv-ro-taste' + (aus ? ' aus' : ''),
    style: { width: Math.round(b) + 'px', height: Math.round(h) + 'px', fontSize: Math.round(grenze(Math.min(b, h) * 0.45, 14, 64)) + 'px' } },
  glyphe(symbolCode(sym)));
  const tpx = titelPx(f);
  if (k.b > k.h) {
    const tb = Math.round(Math.max(B * 0.3, Math.min(B * 0.4, H * 0.9)));
    const th = (H - 2 * pad - luecke) / 2;
    const lb = B - tb - 3 * pad;
    const lh = H - 2 * pad;
    const spx = Math.round(grenze(Math.min(f.sym, lh * 0.3), 14, f.sym));
    const rest = lh - zeilenHoehe(spx, ZEILE_SYM) - (k.text ? zeilenHoehe(tpx) : 0) - 8;
    box.append(el('div', { class: 'dv-ro-links', style: { width: lb + 'px' } },
      cp ? el('div', { class: 'dv-sym', text: glyphe(cp), style: { fontSize: spx + 'px' } }) : null,
      k.text ? el('div', { class: 'dv-ro-text', text: k.text, style: { fontSize: tpx + 'px' } }) : null,
      el('div', { class: 'dv-ro-zustand', text: zt, style: { fontSize: passPx(zt, lb, Math.max(14, rest), Math.round(f.wert * 1.2)) + 'px' } })),
    el('div', { class: 'dv-ro-tasten', style: { width: tb + 'px' } }, taste('chevron-up', tb, th), taste('chevron-down', tb, th)));
  } else if (k.h > k.b) {
    const bb = B - 2 * pad;
    const th = Math.round(Math.max(H * 0.15, 44));
    const oben = H - 2 * pad - 2 * th - 2 * luecke;
    const spx = Math.round(grenze(Math.min(f.sym, oben * 0.3), 14, f.sym));
    const rest = oben - zeilenHoehe(spx, ZEILE_SYM) - (k.text ? zeilenHoehe(tpx) : 0) - 8;
    box.append(el('div', { class: 'dv-ro-oben' },
      k.text ? el('div', { class: 'dv-ro-text', text: k.text, style: { fontSize: tpx + 'px' } }) : null,
      cp ? el('div', { class: 'dv-sym', text: glyphe(cp), style: { fontSize: spx + 'px' } }) : null,
      el('div', { class: 'dv-ro-zustand', text: zt, style: { fontSize: passPx(zt, bb, Math.max(14, rest), Math.round(f.wert * 1.2)) + 'px' } })),
    el('div', { class: 'dv-ro-tasten' }, taste('chevron-up', bb, th), taste('chevron-down', bb, th)));
  } else {
    const th = Math.round(H * 0.32);
    const tb = (B - 2 * pad - luecke) / 2;
    const oben = H - 2 * pad - th - luecke;
    const rest = oben - (k.text ? zeilenHoehe(tpx) : 0);
    box.append(el('div', { class: 'dv-ro-oben' },
      k.text ? el('div', { class: 'dv-ro-text', text: k.text, style: { fontSize: tpx + 'px' } }) : null,
      el('div', { class: 'dv-ro-zustand', text: zt, style: { fontSize: passPx(zt, B - 2 * pad, Math.max(14, rest), Math.round(f.wert * 1.2)) + 'px' } })),
    el('div', { class: 'dv-ro-tasten neben' }, taste('chevron-up', tb, th), taste('chevron-down', tb, th)));
  }
  const teile = [box];
  if (beispiel) teile.push(el('div', { class: 'dv-beispiel', text: 'Beispiel', title: 'Keine Zustand-Variable – das Display zeigt „–“.' }));
  return teile;
}

/** Punkt auf dem Reglerbogen (Winkel in Grad, im Uhrzeigersinn ab 3 Uhr) */
const bogenPunkt = (cx, cy, r, w) => [cx + r * Math.cos(w * Math.PI / 180), cy + r * Math.sin(w * Math.PI / 180)];
function bogenPfad(cx, cy, r, w0, w1) {
  const [x0, y0] = bogenPunkt(cx, cy, r, w0), [x1, y1] = bogenPunkt(cx, cy, r, w1);
  return `M${x0.toFixed(1)},${y0.toFixed(1)} A${r.toFixed(1)},${r.toFixed(1)} 0 ${w1 - w0 > 180 ? 1 : 0} 1 ${x1.toFixed(1)},${y1.toFixed(1)}`;
}

/** heizung (3.4): Kacheltext oben, 270°-Bogen min..max mit Akzentfarbe bis Soll, Mitte Soll-Text (st), darunter „Ist …“;
 *  zu klein für den Bogen: kompakt „Soll …“ groß, „Ist …“ klein. Ohne Paket „–“ */
function heizungInhalt(k, B, H, f) {
  const h = (k.optionen && k.optionen.heizung) || heizungStandard();
  const v = eigenVorschau(k);
  const { paket: p, beispiel } = v ? { paket: v.paket, beispiel: false } : heizungPaket(h);
  const kf = v ? v.konfig : {};
  const ber = Number.isFinite(Number(kf.min)) && Number.isFinite(Number(kf.max)) && Number(kf.max) > Number(kf.min)
    ? { min: Number(kf.min), max: Number(kf.max), schritt: zahl(kf.schritt, HEIZUNG_STD.schritt) } : heizungBereich(h);
  const st = p.st || '–';
  const it = p.it ? 'Ist ' + p.it : '';
  const box = el('div', { class: 'dv-hz' });
  const titel = titelZeile(k, f);
  if (titel) box.append(titel);
  const th = titel ? Math.round(titelPx(f) * ZEILE_TEXT) + 4 : 0;
  const innenB = Math.max(10, B - 32), innenH = Math.max(10, H - 16 - th - 8);
  const flaeche = el('div', { class: 'dv-hz-flaeche', style: { top: (8 + th) + 'px' } });
  box.append(flaeche);
  const D = Math.min(innenB, innenH);
  if (D >= 110) {
    const sw = Math.round(grenze(D * 0.08, 6, 28));
    const r = D / 2 - sw / 2 - 2, cx = innenB / 2, cy = innenH / 2;
    const anteil = Number.isFinite(p.soll) ? grenze((p.soll - ber.min) / (ber.max - ber.min), 0, 1) : null;
    const svg = sv('svg', { class: 'dv-hz-bogen', width: innenB, height: innenH, viewBox: `0 0 ${innenB} ${innenH}` },
      sv('path', { d: bogenPfad(cx, cy, r, 135, 405), fill: 'none', stroke: 'currentColor', 'stroke-opacity': 0.18, 'stroke-width': sw, 'stroke-linecap': 'round' }));
    if (anteil !== null) {
      const w = 135 + 270 * anteil;
      if (anteil > 0.002) svg.append(sv('path', { d: bogenPfad(cx, cy, r, 135, w), fill: 'none', stroke: hex(FARBE_AKTIV), 'stroke-width': sw, 'stroke-linecap': 'round' }));
      const [kx, ky] = bogenPunkt(cx, cy, r, w);
      svg.append(sv('circle', { cx: kx.toFixed(1), cy: ky.toFixed(1), r: (sw * 0.85).toFixed(1), fill: '#ffffff' }));
    }
    const ib = r * 1.3;
    const spx = passPx(st, ib, r * 0.6, 44);
    const ipx = it ? passPx(it, ib, r * 0.3, Math.max(14, Math.round(spx * 0.5))) : 0;
    flaeche.append(svg, el('div', { class: 'dv-hz-mitte' },
      el('div', { class: 'dv-hz-soll', text: st, style: { fontSize: spx + 'px' } }),
      it ? el('div', { class: 'dv-hz-ist', text: it, style: { fontSize: ipx + 'px' } }) : null));
  } else {
    const s = p.st ? 'Soll ' + p.st : '–';
    const spx = passPx(s, innenB, innenH * (it ? 0.6 : 1), Math.round(f.wert * 1.2));
    const ipx = it ? passPx(it, innenB, innenH * 0.4, Math.max(14, Math.round(spx * 0.6))) : 0;
    flaeche.append(el('div', { class: 'dv-hz-mitte' },
      el('div', { class: 'dv-hz-soll', text: s, style: { fontSize: spx + 'px' } }),
      it ? el('div', { class: 'dv-hz-ist', text: it, style: { fontSize: ipx + 'px' } }) : null));
  }
  const teile = [box];
  if (beispiel) teile.push(el('div', { class: 'dv-beispiel', text: 'Beispiel', title: 'Keine Soll-Variable – das Display zeigt „–“.' }));
  return teile;
}

/** rollo / heizung / seite */
function eigenElement(k, breite, hoehe, f) {
  if (k.typ === 'seite') {
    // Darstellung wie Taster (4.2): Symbol + Text, Text leer = Name der Zielseite
    const z = ((k.optionen && k.optionen.seite) || seiteStandard()).ziel;
    const sd = zustand.seiten[z];
    const e = kachelElement({ ...k, typ: 'taster', variable: 0, symbol_aktiv: '', optionen: {},
      text: k.text || (sd ? sd.name : ''), symbol: k.symbol || 'arrow-right' }, breite, hoehe, f, null);
    if (!sd) e.append(el('div', { class: 'dv-beispiel', text: 'Ziel fehlt', title: 'Zielseite gibt es nicht – Tippen bewirkt nichts.' }));
    return e;
  }
  const bg = k.farbe >= 0 ? k.farbe : FARBE_KACHEL;
  const e = el('div', { class: 'dv-kachel dv-spezial', style: {
    width: breite + 'px', height: hoehe + 'px', background: hex(bg), color: textFarbe(bg),
  } });
  e.append(...(k.typ === 'rollo' ? rolloInhalt(k, breite, hoehe, f) : heizungInhalt(k, breite, hoehe, f)));
  return e;
}

/** Eine Kachel wie auf dem Display (Größe in Display-Pixeln) */
function kachelElement(k, breite, hoehe, f, wert) {
  if (SPEZIAL.has(k.typ)) return spezialElement(k, breite, hoehe, f);
  if (EIGEN.has(k.typ)) return eigenElement(k, breite, hoehe, f);
  const o = k.optionen || {};
  const an = !!(wert && wert.an);
  const aktiv = an && (k.typ === 'schalter' || k.typ === 'dimmer');
  const erg = zustandErgebnis(k, wert);
  let bg = aktiv ? (k.farbe_aktiv >= 0 ? k.farbe_aktiv : FARBE_AKTIV) : (k.farbe >= 0 ? k.farbe : FARBE_KACHEL);
  if (erg && erg.regel.farbe >= 0) bg = erg.regel.farbe;
  const tf = textFarbe(bg);
  const e = el('div', { class: 'dv-kachel', style: {
    width: breite + 'px', height: hoehe + 'px', background: hex(bg), color: tf,
  } });
  const sym = symbolCode(k.symbol), symAn = symbolCode(k.symbol_aktiv);
  let cp = (an && symAn) ? symAn : (sym || symAn);
  if (erg && erg.regel.symbol && symbolCode(erg.regel.symbol)) cp = symbolCode(erg.regel.symbol);
  // frei ohne Variable: kein Wert (Vorgabe 4.2); Taster nie
  const hatWert = k.typ !== 'taster' && k.typ !== 'spotify_fav' && !(k.typ === 'frei' && !(k.variable > 0));
  const z2 = o.zeile2 || '';
  const z2px = Math.max(14, Math.round(f.wert * 0.7));
  const tr = trendFuer(k);
  if (tr && tr.p) e.append(trendSvg(tr.p, breite, hoehe, tf));
  if (k.text) {
    const px = textGroesse(k.text, breite - 16, hoehe - 16 - (z2 ? zeilenHoehe(z2px) + 4 : 0), f, !!cp, hatWert);
    e.append(el('div', { class: 'dv-text', text: k.text, style: { fontSize: px + 'px' } }));
  }
  if (z2) e.append(el('div', { class: 'dv-z2', text: z2, style: { fontSize: z2px + 'px' } }));
  if (cp) e.append(el('div', { class: 'dv-sym', text: glyphe(cp), style: { fontSize: f.sym + 'px' } }));
  if (hatWert) {
    let t = wert && wert.wert != null && wert.wert !== '' ? String(wert.wert) : '--';
    if (erg && erg.regel.text) t = erg.regel.text.split('{wert}').join(t);
    e.append(el('div', { class: 'dv-wert', text: t, style: { fontSize: f.wert + 'px' } }));
  }
  return e;
}

/** Text der Uhr in der Kopfzeile nach den Kopf-Einstellungen (Wochentag, Datum, Uhrzeit) */
function kopfZeitText(kopf) {
  const d = new Date();
  const teile = [];
  if (kopf.wochentag) teile.push(['So', 'Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa'][d.getDay()]);
  if (kopf.datum) teile.push(String(d.getDate()).padStart(2, '0') + '.' + String(d.getMonth() + 1).padStart(2, '0') + '.');
  if (kopf.uhr) teile.push(d.toLocaleTimeString('de-DE', kopf.sekunden ? { hour: '2-digit', minute: '2-digit', second: '2-digit' } : { hour: '2-digit', minute: '2-digit' }));
  return teile.join(' ');
}

/** Wert einer Kopf-Variable (formatiert) oder '--' */
function kopfWert(id) {
  return id > 0 && hat(werte, id) && werte[id].wert != null && werte[id].wert !== '' ? String(werte[id].wert) : '--';
}

function kopfElement(i) {
  const kopf = zustand.kopf || KOPF_STANDARD;
  const gewaehlt_ = ui.kopfEinst ? ' gewaehlt' : '';
  if (kopf.zeigen === false) {
    // Editor-Marke im oberen Rand (auf dem Display: 3 s Halten oben öffnet die Einrichtung)
    return el('div', { class: 'dv-kopf-aus' + gewaehlt_, title: 'Kopfzeile ausgeblendet – klicken zum Einstellen', text: 'Kopfzeile aus' });
  }
  const s = zustand.seiten[i];
  const n = zustand.seiten.length;
  const titel = !kopf.titel ? '' : n > 1 ? `${s.name}  ${i + 1}/${n}` : s.name;
  const info = el('div', { class: 'dv-kopf-info' });
  const tc = symbolCode('temperature-half') || 0xf2c9;
  if (kopf.temperatur > 0) info.append(el('span', { text: glyphe(tc) + ' ' + kopfWert(kopf.temperatur) }));
  else if (kopfTemp) info.append(el('span', { text: glyphe(tc) + ' ' + kopfTemp }));
  if (kopf.text > 0) info.append(el('span', { class: 'dv-kopf-text', text: kopfWert(kopf.text) }));
  const zeit = kopfZeitText(kopf);
  if (zeit) info.append(el('span', { class: 'dv-zeit', text: zeit }));
  if (kopf.wlan) info.append(el('span', { class: 'dv-sym', text: glyphe(0xf1eb) }));
  return el('div', { class: 'dv-kopf' + gewaehlt_, title: 'Kopfzeile (gilt für alle Seiten) – klicken zum Einstellen' },
    el('div', { class: 'dv-kopf-titel', text: titel }), info);
}

/** Inhalt des Display-Elements einer Seite aufbauen */
function renderDisplay(dv, i) {
  const s = zustand.seiten[i];
  const g = rasterGeometrie(s.spalten, s.zeilen);
  const f = schriftenFuer(s.spalten, s.zeilen);
  dv.textContent = '';
  dv.style.transform = `scale(${ui.zoom})`;
  dv.style.setProperty('--inv', String(1 / ui.zoom));
  dv.append(kopfElement(i));

  const kacheln = kachelnAuf(i);
  // belegte Felder
  const belegt = new Set();
  for (const k of kacheln) {
    for (let y = k.y; y < k.y + k.h; y++) for (let x = k.x; x < k.x + k.b; x++) belegt.add(x + ',' + y);
  }
  // leere Felder (nur Editor)
  for (let y = 0; y < s.zeilen; y++) {
    for (let x = 0; x < s.spalten; x++) {
      if (belegt.has(x + ',' + y)) continue;
      const r = zellRechteck(g, x, y, 1, 1);
      const sel = ui.leer && ui.leer.seite === i && ui.leer.x === x && ui.leer.y === y;
      dv.append(el('div', {
        class: 'dv-leer' + (sel ? ' gewaehlt' : ''), text: '+ Leer',
        'data-x': x, 'data-y': y,
        style: { left: r.left + 'px', top: r.top + 'px', width: r.width + 'px', height: r.height + 'px' },
      }));
    }
  }
  // Kacheln (Beginn außerhalb des Rasters: auf dem Display unsichtbar → nur in der Warnung)
  for (const k of kacheln) {
    if (k.x < 0 || k.y < 0 || k.x >= s.spalten || k.y >= s.zeilen) continue;
    const b = Math.min(k.b, s.spalten - k.x), h = Math.min(k.h, s.zeilen - k.y);
    const r = zellRechteck(g, k.x, k.y, b, h);
    const e = kachelElement(k, r.width, r.height, f, wertFuer(k));
    e.style.left = r.left + 'px';
    e.style.top = r.top + 'px';
    e.dataset.uid = k._uid;
    if (kachelProblem(k, zustand.kacheln, zustand.seiten)) e.classList.add('problem');
    else if (zuKlein(k)) { e.classList.add('zu-klein'); e.title = 'Kleiner als die Mindestgröße – Darstellung wird abgeschnitten'; }
    if (k._uid === ui.auswahl) {
      e.classList.add('gewaehlt');
      for (const rt of ['o', 'u', 'e']) e.append(el('div', { class: 'dv-griff dv-griff-' + rt, 'data-griff': rt }));
    }
    dv.append(e);
  }
}

function problemeAuf(i) {
  const letzte = i === zustand.seiten.length - 1;
  return zustand.kacheln.filter((k) => {
    const p = kachelProblem(k, zustand.kacheln, zustand.seiten);
    return p && (k.seite === i || (p === 'seite' && letzte));
  });
}

function warnungElement(i) {
  const p = problemeAuf(i);
  if (!p.length) return el('span', { class: 'seite-warn-platz' });
  return el('button', {
    class: 'seite-warn-platz seite-warnung',
    text: `⚠ ${p.length}`,
    title: `${p.length} Kachel(n) außerhalb des Rasters, überlappend oder ohne Seite – anklicken zum Auswählen`,
    onclick: () => waehle(p[0]._uid),
  });
}

/** Nur die Display-Inhalte neu (Leisten bleiben, Fokus in Eingabefeldern bleibt) */
function renderVorschauen() {
  const karten = $$('#seiten .seite-karte');
  if (karten.length !== zustand.seiten.length) { renderSeiten(); return; }
  karten.forEach((karte, i) => {
    renderDisplay($('.dv', karte), i);
    $('.seite-warn-platz', karte).replaceWith(warnungElement(i));
    karte.classList.toggle('aktiv', i === ui.seite);
  });
}

// ================================================================ Seiten
function rasterAuswahl(wert, onwahl) {
  const s = el('select', { onchange: (e) => onwahl(Number(e.target.value)) });
  for (let n = 2; n <= 8; n++) s.append(el('option', { value: String(n), text: String(n), selected: n === wert }));
  return s;
}

function renderSeiten() {
  const c = $('#seiten');
  c.textContent = '';
  const bz = Math.round(DISPLAY_B * ui.zoom), hz = Math.round(DISPLAY_H * ui.zoom);
  zustand.seiten.forEach((s, i) => {
    const name = el('input', {
      type: 'text', class: 'seite-name', value: s.name, maxlength: '47', title: 'Seitenname',
      oninput: (e) => aendern(() => { zustand.seiten[i].name = e.target.value; },
        { gruppe: 'seitenname' + i, teile: ['vorschau', 'kopf'] }),
      onkeydown: (e) => { if (e.key === 'Enter' || e.key === 'Escape') e.target.blur(); },
    });
    const leiste = el('div', { class: 'seite-leiste' },
      el('span', { class: 'seite-nr', text: `Seite ${i + 1}` }),
      name,
      el('span', { class: 'seite-raster', title: 'Raster Spalten × Zeilen' },
        rasterAuswahl(s.spalten, (n) => rasterAendern(i, n, s.zeilen)), '×',
        rasterAuswahl(s.zeilen, (n) => rasterAendern(i, s.spalten, n))),
      warnungElement(i),
      el('button', { class: 'knopf knopf-icon knopf-flach seite-menue-knopf', text: '⋯', title: 'Seitenmenü',
        onclick: (e) => seitenMenue(i, e.currentTarget) }),
    );
    const dv = el('div', { class: 'dv' });
    const rahmen = el('div', { class: 'dv-rahmen', 'data-seite': i, style: { width: bz + 'px', height: hz + 'px' } }, dv);
    const karte = el('div', { class: 'seite-karte' + (i === ui.seite ? ' aktiv' : ''), 'data-seite': i,
      style: { width: bz + 18 + 'px' } }, leiste, rahmen);
    c.append(karte);
    renderDisplay(dv, i);
  });
  c.append(el('button', {
    class: 'seite-neu', disabled: zustand.seiten.length >= MAX_SEITEN,
    style: { width: Math.max(bz, 120) + 'px', height: hz + 'px', marginTop: '46px' },
    title: zustand.seiten.length >= MAX_SEITEN ? `Höchstens ${MAX_SEITEN} Seiten` : '',
    onclick: seiteHinzufuegen,
  }, el('span', { text: '+', style: { fontSize: '32px' } }), el('span', { text: 'Seite hinzufügen' })));
}

function seiteHinzufuegen() {
  if (zustand.seiten.length >= MAX_SEITEN) return meldung(`Höchstens ${MAX_SEITEN} Seiten.`, true);
  const letzte = zustand.seiten[zustand.seiten.length - 1];
  aendern(() => {
    zustand.seiten.push({ name: `Seite ${zustand.seiten.length + 1}`,
      spalten: letzte ? letzte.spalten : 2, zeilen: letzte ? letzte.zeilen : 3 });
    ui.seite = zustand.seiten.length - 1;
    ui.auswahl = null;
  });
  requestAnimationFrame(() => { const b = $('#seitenBereich'); b.scrollLeft = b.scrollWidth; });
}

function rasterAendern(i, sp, ze) {
  const s = zustand.seiten[i];
  const raus = kachelnAuf(i).filter((k) => innerhalb(k, s.spalten, s.zeilen) && !innerhalb(k, sp, ze)).length;
  if (raus && !confirm(`${raus} Kachel(n) liegen mit ${sp} × ${ze} außerhalb des Rasters und werden auf dem Display nicht angezeigt. Trotzdem ändern?`)) {
    renderSeiten();
    renderEinstellungen();
    return;
  }
  aendern(() => { s.spalten = sp; s.zeilen = ze; ui.seite = i; });
}

function seiteVerschieben(i, d) {
  const j = i + d;
  if (j < 0 || j >= zustand.seiten.length) return;
  aendern(() => {
    const t = zustand.seiten[i];
    zustand.seiten[i] = zustand.seiten[j];
    zustand.seiten[j] = t;
    for (const k of zustand.kacheln) {
      if (k.seite === i) k.seite = j; else if (k.seite === j) k.seite = i;
      // Gehe zu Seite (kacheln-7 4.1): Ziel mitführen
      const z = k.optionen && k.optionen.seite;
      if (z) { if (z.ziel === i) z.ziel = j; else if (z.ziel === j) z.ziel = i; }
    }
    ui.seite = j;
  });
}

function seiteLoeschen(i) {
  if (zustand.seiten.length <= 1) return meldung('Die letzte Seite kann nicht gelöscht werden.', true);
  const n = kachelnAuf(i).length;
  if (n && !confirm(`Seite ${i + 1} „${zustand.seiten[i].name}“ mit ${n} Kachel(n) löschen?`)) return;
  const ohneZiel = [];
  aendern(() => {
    zustand.kacheln = zustand.kacheln.filter((k) => k.seite !== i);
    zustand.kacheln.forEach((k, nr) => {
      if (k.seite > i) k.seite--;
      // Gehe zu Seite (kacheln-7 4.1): Ziel mitführen, gelöschte Zielseite → 0
      const z = k.optionen && k.optionen.seite;
      if (!z) return;
      if (z.ziel === i) {
        z.ziel = 0;
        if (k.typ === 'seite') ohneZiel.push(`Kachel ${nr + 1}: Zielseite fehlt`);
      } else if (z.ziel > i) z.ziel--;
    });
    zustand.seiten.splice(i, 1);
    if (!gewaehlt()) ui.auswahl = null;
    ui.seite = Math.min(ui.seite, zustand.seiten.length - 1);
    ui.leer = null;
  });
  if (ohneZiel.length) {
    meldung(`${ohneZiel.join(' · ')} – Ziel auf Seite 1 „${zustand.seiten[0].name}“ gesetzt.`, 'warnung');
  }
}

let offenesMenue = null;
function menueSchliessen() { if (offenesMenue) { offenesMenue.remove(); offenesMenue = null; } }
function seitenMenue(i, knopf) {
  menueSchliessen();
  const n = zustand.seiten.length;
  const punkt = (text, fn, aus) => el('button', { text, disabled: !!aus, onclick: () => { menueSchliessen(); fn(); } });
  const m = el('div', { class: 'menue' },
    punkt('Seiteneinstellungen', () => { ui.seite = i; ui.auswahl = null; ui.kopfEinst = false; ui.einstOffen = true; zeichne(['vorschau', 'einst']); }),
    punkt('Kopfzeile (alle Seiten)', () => kopfEinstOeffnen(i)),
    punkt('Nach links verschieben', () => seiteVerschieben(i, -1), i === 0),
    punkt('Nach rechts verschieben', () => seiteVerschieben(i, 1), i === n - 1),
    punkt('Seite löschen', () => seiteLoeschen(i), n <= 1),
  );
  document.body.append(m);
  const r = knopf.getBoundingClientRect();
  m.style.left = Math.min(r.right - m.offsetWidth, innerWidth - m.offsetWidth - 8) + 'px';
  m.style.top = Math.min(r.bottom + 4, innerHeight - m.offsetHeight - 8) + 'px';
  offenesMenue = m;
}

function zoomSetzen(z) {
  ui.zoom = grenze(z, 0.1, 1.5);
  localStorage.setItem(zoomSchluessel(), String(ui.zoom));
  renderSeiten();
  renderKopf();
}
function zoomSchritt(d) {
  const i = ZOOM_STUFEN.findIndex((s) => s >= ui.zoom - 0.001);
  let j = i < 0 ? ZOOM_STUFEN.length - 1 : i;
  if (d > 0) j = ZOOM_STUFEN[j] > ui.zoom + 0.001 ? j : j + 1;
  else j = j - 1;
  zoomSetzen(ZOOM_STUFEN[grenze(j, 0, ZOOM_STUFEN.length - 1)]);
}

// ================================================================ Kachel-Aktionen
function kachelLoeschen() {
  const k = gewaehlt();
  if (!k) return;
  aendern(() => {
    zustand.kacheln = zustand.kacheln.filter((o) => o !== k);
    ui.auswahl = null;
  });
}

function kachelDuplizieren() {
  const k = gewaehlt();
  if (!k) return;
  if (zustand.kacheln.length >= MAX_KACHELN) return meldung(`Höchstens ${MAX_KACHELN} Kacheln.`, true);
  const s = zustand.seiten[k.seite] ? k.seite : ui.seite;
  const sd = zustand.seiten[s];
  const ab = k.seite === s ? k.y * sd.spalten + k.x + 1 : 0;
  let b = Math.min(k.b, sd.spalten), h = Math.min(k.h, sd.zeilen);
  let p = erstesFreiesFeld(zustand.kacheln, s, sd.spalten, sd.zeilen, b, h, null, ab);
  if (!p) { b = h = 1; p = erstesFreiesFeld(zustand.kacheln, s, sd.spalten, sd.zeilen, 1, 1, null, ab); }
  if (!p) return meldung(`Seite ${s + 1} ist voll – kein freies Feld zum Duplizieren.`, true);
  aendern(() => {
    const { id, ...rest } = k;     // eine eventuelle Kachel-ID gehört nur dem Original
    const neu = { ...rest, optionen: JSON.parse(JSON.stringify(rest.optionen || {})), _uid: neueUid(), seite: s, x: p.x, y: p.y, b, h };
    zustand.kacheln.push(neu);
    ui.auswahl = neu._uid;
  });
}

function kachelPfeil(dx, dy) {
  const k = gewaehlt();
  if (!k) return;
  const s = zustand.seiten[k.seite];
  if (!s) return;
  const r = { x: k.x + dx, y: k.y + dy, b: k.b, h: k.h };
  if (!istFrei(zustand.kacheln, k.seite, s.spalten, s.zeilen, r, k._uid)) return;
  aendern(() => { k.x = r.x; k.y = r.y; }, { gruppe: 'pfeil' + k._uid });
}

/** Kachel ohne gültigen Platz ins erste freie Feld legen */
function inFreiesFeld(k) {
  const s = zustand.seiten[k.seite] ? k.seite : ui.seite;
  const sd = zustand.seiten[s];
  let b = Math.min(k.b, sd.spalten), h = Math.min(k.h, sd.zeilen);
  let p = erstesFreiesFeld(zustand.kacheln, s, sd.spalten, sd.zeilen, b, h, k._uid);
  if (!p) { b = h = 1; p = erstesFreiesFeld(zustand.kacheln, s, sd.spalten, sd.zeilen, 1, 1, k._uid); }
  if (!p) return meldung(`Seite ${s + 1} ist voll.`, true);
  aendern(() => Object.assign(k, { seite: s, x: p.x, y: p.y, b, h }));
}

/** Vorbelegung einer neuen Kachel aus einem Bibliotheksobjekt (laut Schnittstelle) */
function vorbelegung(o) {
  const k = neueKachel();
  k.text = String(o.name || '').slice(0, MAX_TEXT);
  k.symbol = o.symbol ? String(o.symbol) : '';
  const art = o.objekt === 'skript' ? 'skript' : o.art;
  const minmax = () => {
    k.min = zahl(o.min, 0);
    k.max = zahl(o.max, 100);
  };
  // Rollladen-Profil/Darstellung → rollo; Float-Temperatur mit Aktion → heizung (schnittstelle-kacheln-7.md 5)
  if (o.objekt !== 'skript' && (art === 'rollo' || /^~Shutter/i.test(String(o.profil || '')))) {
    k.typ = 'rollo';
    k.optionen = { rollo: { ...rolloStandard(), zustand: ganz(o.id, 0) } };
    k.variable = ganz(o.id, 0);   // Modul spiegelt rollo.zustand in kachel.variable
    if (!k.symbol) k.symbol = 'bars-staggered';
    return k;
  }
  if (art === 'heizung' && o.aktion && (o.vtyp === 2 || o.vtyp === undefined)) {
    k.typ = 'heizung';
    k.symbol = '';
    k.optionen = { heizung: { ...heizungStandard(), soll: ganz(o.id, 0) } };
    return k;
  }
  switch (art) {
    case 'licht': case 'schalter': k.typ = 'schalter'; break;
    case 'dimmer': k.typ = 'dimmer'; minmax(); break;
    case 'heizung': k.typ = o.aktion ? 'dimmer' : 'anzeige'; if (o.aktion) minmax(); break;
    case 'skript': k.typ = 'taster'; break;
    default: k.typ = 'anzeige';
  }
  if (art === 'skript') { k.skript = ganz(o.id, 0); k.variable = 0; } else k.variable = ganz(o.id, 0);
  return k;
}

// Vorlagen der Spalte „Freie Kacheln“ (Kachel ohne Symcon-Objekt, wird im Einstellungsfeld mit Leben gefüllt)
const VORLAGEN = [
  { name: 'Freie Kachel', info: 'Text, 2. Zeile, Symbol, Farbe', symbol: 'star',
    kachel: () => ({ typ: 'frei', text: 'Freie Kachel', symbol: 'star', optionen: { zeile2: 'Zeile 2' } }) },
  { name: 'Taster mit Skript', info: 'Tippen startet ein Skript', symbol: 'hand-pointer',
    kachel: () => ({ typ: 'taster', text: 'Taster', symbol: 'play' }) },
  { name: 'Anzeige mit Zuständen', info: 'Farbe/Text/Symbol je Wert', symbol: 'circle-half-stroke',
    kachel: () => ({ typ: 'anzeige', text: 'Anzeige', symbol: 'gauge', optionen: { zustaende: [
      { op: '>=', wert: '25', text: '{wert} – warm', farbe: 0xe74c3c, symbol: 'temperature-full' },
      { op: '<', wert: '18', text: '{wert} – kalt', farbe: 0x3498db, symbol: 'temperature-low' },
      { op: '*', wert: '', text: '', farbe: -1, symbol: '' }] } }) },
  // schnittstelle-kacheln-7.md 1 (eine Vorlage „Dimmer“ gibt es hier nicht – daher hinter den einfachen Kacheln)
  { name: 'Rollo', info: 'Zustand, Pfeil hoch/runter', symbol: 'bars-staggered',   // in fa_symbole.h vorhanden
    kachel: () => ({ typ: 'rollo', text: 'Rollo', symbol: 'bars-staggered', optionen: { rollo: rolloStandard() } }) },
  { name: 'Heizung', info: 'Soll/Ist, Drehregler', symbol: 'temperature-half',
    kachel: () => ({ typ: 'heizung', text: 'Heizung', optionen: { heizung: heizungStandard() } }) },
  { name: 'Gehe zu Seite', info: 'Sprung auf andere Seite', symbol: 'arrow-right',
    kachel: () => ({ typ: 'seite', text: '', symbol: 'arrow-right', optionen: { seite: { ziel: zustand.seiten.length > 1 ? 1 : 0 } } }) },
  { name: 'Anzeige Werte', info: 'bis 4 Werte mit Namen', symbol: 'list',
    kachel: () => ({ typ: 'werte', text: '', b: 2, optionen: { werte: werteStandard() } }) },
  { name: 'Energiefluss', info: 'PV, Netz, Akku, Haus …', symbol: 'bolt',
    kachel: () => ({ typ: 'energie', text: 'Energie', b: 2, h: 2, optionen: { energie: energieStandard('energie') } }) },
  { name: 'Balkendiagramm', info: 'bis 4 Variablen, Zeitraum, Legende', symbol: 'chart-column',
    kachel: () => ({ typ: 'balken', text: 'Verbrauch', b: 2, optionen: { diagramm: diagrammStandard() } }) },
  { name: 'Liniendiagramm', info: 'bis 4 Variablen, Zeitraum, Legende', symbol: 'chart-line',
    kachel: () => ({ typ: 'linie', text: 'Verlauf', b: 2, optionen: { diagramm: diagrammStandard() } }) },
  { name: 'Kalender', info: 'Termine einer Kalender-Instanz', symbol: 'calendar-days',
    kachel: () => ({ typ: 'kalender', text: 'Termine', symbol: 'calendar-days', b: 2, optionen: { kalender: kalenderStandard() } }) },
  { name: 'Wetter', info: 'jetzt + Vorhersage', symbol: 'cloud-sun',
    kachel: () => ({ typ: 'wetter', text: '', symbol: 'cloud-sun', b: 2, optionen: { wetter: wetterStandard() } }) },
  { name: 'Kamera', info: 'Standbild, Antippen = Vollbild', symbol: 'camera',
    kachel: () => ({ typ: 'kamera', text: '', symbol: 'camera', b: 2, optionen: { kamera: kameraStandard() } }) },
  { name: 'Spotify', info: 'Titel, Cover, Tasten, Vollbild', symbol: 'music',
    kachel: () => ({ typ: 'spotify', text: '', symbol: 'music', b: 2, h: 2, optionen: { spotify: spotifyStandard() } }) },
  { name: 'Spotify-Favorit', info: 'Tippen spielt Playlist/Album', symbol: 'music',
    kachel: () => ({ typ: 'spotify_fav', text: 'Favorit', symbol: 'music', optionen: { spotify: spotifyFavStandard() } }) },
];

function vorlageKachel(v) {
  const k = Object.assign(neueKachel(), v.kachel());
  k.optionen = optionenNormal(k.optionen);
  typOptionen(k);
  return k;
}

/** Bibliotheksobjekt hinzufügen: ziel {seite,x,y} oder gewähltes leeres Feld oder erstes freies Feld */
function bibHinzufuegen(o, ziel) {
  kachelEinfuegen(vorbelegung(o), ziel);
}

/** Neue Kachel k (mit Größe b×h) einfügen: ziel, gewähltes leeres Feld oder erstes freies Feld
 *  (passt b×h nicht mehr, dann Mindestgröße bzw. 1 × 1) */
function kachelEinfuegen(k, ziel) {
  if (zustand.kacheln.length >= MAX_KACHELN) return meldung(`Höchstens ${MAX_KACHELN} Kacheln.`, true);
  let p = ziel;
  if (!p && ui.leer) {
    const s = zustand.seiten[ui.leer.seite];
    if (s && istFrei(zustand.kacheln, ui.leer.seite, s.spalten, s.zeilen, { ...ui.leer, b: k.b, h: k.h })) p = ui.leer;
  }
  if (!p) {
    const s = zustand.seiten[ui.seite];
    if (!s) return;
    for (const g of [{ b: k.b, h: k.h }, MINDEST[k.typ] || { b: 1, h: 1 }, { b: 1, h: 1 }]) {
      const b = Math.min(g.b, s.spalten), h = Math.min(g.h, s.zeilen);
      const f = erstesFreiesFeld(zustand.kacheln, ui.seite, s.spalten, s.zeilen, b, h);
      if (f) { p = { seite: ui.seite, ...f }; k.b = b; k.h = h; break; }
    }
    if (!p) return meldung(`Seite ${ui.seite + 1} „${s.name}“ ist voll. Andere Seite wählen oder Raster vergrößern.`, true);
  }
  aendern(() => {
    Object.assign(k, { seite: p.seite, x: p.x, y: p.y });
    zustand.kacheln.push(k);
    ui.auswahl = k._uid;
    ui.seite = p.seite;
    ui.leer = null;
  });
}

// ================================================================ Drag-and-drop (Pointer Events)
let zug = null;   // laufender Zug: {art:'kachel'|'bib'|'groesse'|'bibhoehe', …}
const SCHWELLE = 5;

/** Display-Rahmen unter einem Bildschirmpunkt → {seite, px, py} in Display-Pixeln */
function seiteUnter(cx, cy) {
  for (const r of $$('#seiten .dv-rahmen')) {
    const b = r.getBoundingClientRect();
    if (cx >= b.left && cx <= b.right && cy >= b.top && cy <= b.bottom) {
      return { seite: Number(r.dataset.seite), px: (cx - b.left) / ui.zoom, py: (cy - b.top) / ui.zoom, rahmen: r };
    }
  }
  return null;
}

function zielMarke(seite, r, ok, masse) {
  zielEntfernen();
  const rahmen = $(`#seiten .dv-rahmen[data-seite="${seite}"]`);
  if (!rahmen) return;
  const s = zustand.seiten[seite];
  const q = zellRechteck(rasterGeometrie(s.spalten, s.zeilen), r.x, r.y, r.b, r.h);
  const m = el('div', { class: 'dv-ziel' + (ok ? '' : ' belegt'), style: {
    left: q.left + 'px', top: q.top + 'px', width: q.width + 'px', height: q.height + 'px',
  } }, masse ? el('div', { class: 'dv-masse', text: masse }) : null);
  $('.dv', rahmen).append(m);
}
function zielEntfernen() { $$('.dv-ziel').forEach((e) => e.remove()); }

function geistSetzen(inhalt, skala, ox, oy) {
  const g = el('div', { class: 'geist' });
  const innen = el('div', { style: { transform: `scale(${skala})`, transformOrigin: '0 0' } }, inhalt);
  g.append(innen);
  document.body.append(g);
  zug.geist = g;
  zug.ox = ox; zug.oy = oy;
}
function geistBewegen(cx, cy) {
  if (zug.geist) zug.geist.style.transform = `translate(${cx - zug.ox}px, ${cy - zug.oy}px)`;
}

function zugStart(e, daten) {
  if (e.button !== undefined && e.button !== 0) return;
  if (zug) return;
  zug = { ...daten, sx: e.clientX, sy: e.clientY, aktiv: false, ziel: null, quelle: e.currentTarget, id: e.pointerId };
  try { e.currentTarget.setPointerCapture(e.pointerId); } catch (_) { /* egal */ }
  e.preventDefault();
}

function zugBeginnen(e) {
  zug.aktiv = true;
  document.body.classList.add('zieht');
  menueSchliessen();
  if (zug.art === 'kachel') {
    const k = zug.kachel;
    const r = zug.quelle.getBoundingClientRect();
    const s = zustand.seiten[k.seite];
    const g = rasterGeometrie(s.spalten, s.zeilen);
    // Feld innerhalb der Kachel, an dem gegriffen wurde
    const gx = (zug.sx - r.left) / ui.zoom, gy = (zug.sy - r.top) / ui.zoom;
    zug.griff = { x: grenze(Math.floor(gx / (g.zb + g.luecke)), 0, k.b - 1), y: grenze(Math.floor(gy / (g.zh + g.luecke)), 0, k.h - 1) };
    const kl = zug.quelle.cloneNode(true);
    kl.classList.remove('gewaehlt', 'problem');
    $$('.dv-griff', kl).forEach((x) => x.remove());
    kl.style.left = '0'; kl.style.top = '0';
    kl.style.position = 'relative';
    geistSetzen(kl, ui.zoom, zug.sx - r.left, zug.sy - r.top);
    zug.quelle.classList.add('wird-gezogen');
  } else if (zug.art === 'bib') {
    zug.griff = { x: 0, y: 0 };
    zug.kachel = zug.vorlage ? vorlageKachel(zug.vorlage) : vorbelegung(zug.obj);
    // Größe relativ zum Standardzoom (bei Standardzoom gleich groß wie beim 5-Zoll-Display: 520/1280)
    const groesse = Math.round(BIB_VORSCHAU * Math.max(ui.zoom / ZOOM_STANDARD * 520 / 1280, 0.3));
    const kb = Math.min(zug.kachel.b, 2), kh = Math.min(zug.kachel.h, 2);
    const kl = zug.vorlage
      ? kachelElement(zug.kachel, BIB_VORSCHAU * kb, BIB_VORSCHAU * kh, schriftenFuer(3, 3), null)
      : bibKachelBild(zug.obj, BIB_VORSCHAU);
    kl.style.position = 'relative';
    kl.style.left = '0'; kl.style.top = '0';
    const sk = groesse / BIB_VORSCHAU;
    geistSetzen(kl, sk, groesse / 2, groesse / 2);
  }
  zugBewegen(e);
  autoScrollStart();
}

function zugBewegen(e) {
  zug.cx = e.clientX; zug.cy = e.clientY;
  if (zug.art === 'bibhoehe') {
    ui.bibHoehe = grenze(innerHeight - e.clientY, 120, Math.round(innerHeight * 0.75));
    $('#bibliothek').style.setProperty('--bib-hoehe', ui.bibHoehe + 'px');
    return;
  }
  if (zug.art === 'groesse') return groesseBewegen(e);
  geistBewegen(e.clientX, e.clientY);
  zug.werteZiel = null;
  // Bibliotheksvariable auf ein Ablagefeld im Einstellungsfeld (Variable, Energie-Rolle)
  if (zug.art === 'bib' && zug.obj) {
    const unter = document.elementFromPoint(e.clientX, e.clientY);
    const ab = unter && unter.closest ? unter.closest('[data-ablage]') : null;
    $$('.ablage-aktiv').forEach((x) => { if (x !== ab) x.classList.remove('ablage-aktiv'); });
    zug.ablage = ab ? ab.dataset.ablage : null;
    if (ab) { ab.classList.add('ablage-aktiv'); zug.ziel = null; zielEntfernen(); return; }
  }
  const u = seiteUnter(e.clientX, e.clientY);
  if (!u) { zug.ziel = null; zielEntfernen(); return; }
  const s = zustand.seiten[u.seite];
  const g = rasterGeometrie(s.spalten, s.zeilen);
  const c = zelleBei(g, u.px, u.py);
  // Bibliotheksvariable über einer Werte-Kachel: erste freie Reihe füllen (kacheln-5 6);
  // über Rollo/Heizung: Zustand bzw. Soll (Soll belegt → Ist) setzen (kacheln-7 5)
  if (zug.art === 'bib' && zug.obj && zug.obj.objekt === 'variable') {
    const wk = zustand.kacheln.find((x) => (x.typ === 'werte' || x.typ === 'rollo' || x.typ === 'heizung') && x.seite === u.seite
      && c.x >= x.x && c.x < x.x + x.b && c.y >= x.y && c.y < x.y + x.h);
    if (wk) {
      let frei = true, text;
      if (wk.typ === 'werte') {
        frei = wk.optionen.werte.reihen.some((x) => !(x.variable > 0));
        text = frei ? 'Wert hinzufügen' : 'Werte voll';
      } else if (wk.typ === 'rollo') text = 'Zustand setzen';
      else text = wk.optionen.heizung && wk.optionen.heizung.soll > 0 ? 'Ist setzen' : 'Soll setzen';
      zug.werteZiel = wk;
      zug.ziel = null;
      zielMarke(u.seite, { x: wk.x, y: wk.y, b: wk.b, h: wk.h }, frei, text);
      return;
    }
  }
  const k = zug.kachel;
  const r = { x: c.x - zug.griff.x, y: c.y - zug.griff.y, b: k.b, h: k.h };
  // passt die Kachel nicht ins neue Raster, aber 1×1 schon: nichts erzwingen (rot zeigen)
  const ok = istFrei(zustand.kacheln, u.seite, s.spalten, s.zeilen, r, zug.art === 'kachel' ? k._uid : null);
  zug.ziel = { seite: u.seite, ...r, ok };
  zielMarke(u.seite, r, ok);
}

function groesseBewegen(e) {
  const k = zug.kachel;
  const s = zustand.seiten[k.seite];
  const rahmen = $(`#seiten .dv-rahmen[data-seite="${k.seite}"]`);
  if (!rahmen) return;
  const b0 = rahmen.getBoundingClientRect();
  const px = (e.clientX - b0.left) / ui.zoom, py = (e.clientY - b0.top) / ui.zoom;
  const g = rasterGeometrie(s.spalten, s.zeilen);
  const q = zellRechteck(g, k.x, k.y, 1, 1);
  let b = k.b, h = k.h;
  if (zug.richtung !== 'u') b = grenze(Math.round((px - q.left + g.luecke) / (g.zb + g.luecke)), 1, s.spalten - k.x);
  if (zug.richtung !== 'o') h = grenze(Math.round((py - q.top + g.luecke) / (g.zh + g.luecke)), 1, s.zeilen - k.y);
  // nur freie Größen: größte freie Größe ≤ gewünschter suchen
  let beste = null;
  for (let bb = b; bb >= 1 && !beste; bb--) {
    for (let hh = h; hh >= 1; hh--) {
      if (zug.richtung === 'o' && hh !== k.h) continue;
      if (zug.richtung === 'u' && bb !== k.b) continue;
      if (istFrei(zustand.kacheln, k.seite, s.spalten, s.zeilen, { x: k.x, y: k.y, b: bb, h: hh }, k._uid)) {
        if (!beste || bb * hh > beste.b * beste.h) beste = { b: bb, h: hh };
      }
    }
  }
  if (!beste) beste = { b: k.b, h: k.h };
  zug.ziel = { seite: k.seite, x: k.x, y: k.y, ...beste, ok: true };
  zielMarke(k.seite, zug.ziel, true, `${beste.b} × ${beste.h}`);
}

function zugEnde(e, abbruch) {
  const z = zug;
  zug = null;
  autoScrollStopp();
  document.body.classList.remove('zieht');
  if (z.geist) z.geist.remove();
  zielEntfernen();
  try { z.quelle.releasePointerCapture(z.id); } catch (_) { /* egal */ }
  if (z.art === 'bibhoehe') { localStorage.setItem('p4editor.bibhoehe', String(ui.bibHoehe)); return; }
  $$('.ablage-aktiv').forEach((x) => x.classList.remove('ablage-aktiv'));

  if (!z.aktiv) {            // Klick
    if (abbruch) return;
    if (z.art === 'kachel') waehle(z.kachel._uid);
    else if (z.art === 'bib' && z.vorlage) kachelEinfuegen(vorlageKachel(z.vorlage));
    else if (z.art === 'bib') bibHinzufuegen(z.obj);
    else if (z.art === 'groesse') waehle(z.kachel._uid);
    return;
  }
  if (!abbruch && z.ablage && ablagen.has(z.ablage)) { ablagen.get(z.ablage)(z.obj); return; }
  if (!abbruch && z.werteZiel) {
    if (z.werteZiel.typ === 'werte') werteAblegen(z.werteZiel, z.obj); else eigenAblegen(z.werteZiel, z.obj);
    return;
  }
  const t = z.ziel;
  if (abbruch || !t || !t.ok) {
    if (z.quelle) z.quelle.classList.remove('wird-gezogen');
    if (!abbruch && t && !t.ok) meldung('Ziel ist belegt oder liegt außerhalb des Rasters.');
    return;
  }
  if (z.art === 'kachel') {
    const k = z.kachel;
    if (k.seite === t.seite && k.x === t.x && k.y === t.y) {
      z.quelle.classList.remove('wird-gezogen');
      return waehle(k._uid);
    }
    aendern(() => {
      Object.assign(k, { seite: t.seite, x: t.x, y: t.y });
      ui.auswahl = k._uid; ui.seite = t.seite; ui.leer = null;
    });
  } else if (z.art === 'bib') {
    kachelEinfuegen(z.kachel, { seite: t.seite, x: t.x, y: t.y });
  } else if (z.art === 'groesse') {
    const k = z.kachel;
    if (k.b === t.b && k.h === t.h) return;
    aendern(() => { k.b = t.b; k.h = t.h; ui.auswahl = k._uid; });
  }
}

// Seitenbereich beim Ziehen am Rand automatisch rollen
let scrollRaf = 0;
function autoScrollStart() {
  const schritt = () => {
    if (!zug || !zug.aktiv) return;
    const b = $('#seitenBereich');
    const r = b.getBoundingClientRect();
    const rand = 50;
    let dx = 0;
    if (zug.cx < r.left + rand) dx = -Math.ceil((r.left + rand - zug.cx) / 4);
    else if (zug.cx > r.right - rand && zug.cy < r.bottom) dx = Math.ceil((zug.cx - (r.right - rand)) / 4);
    if (zug.cy < r.top || zug.cy > r.bottom) dx = 0;
    if (dx) {
      b.scrollLeft += dx;
      zugBewegen({ clientX: zug.cx, clientY: zug.cy });
    }
    scrollRaf = requestAnimationFrame(schritt);
  };
  scrollRaf = requestAnimationFrame(schritt);
}
function autoScrollStopp() { cancelAnimationFrame(scrollRaf); }

function seitenEreignisse() {
  const c = $('#seiten');
  c.addEventListener('pointerdown', (e) => {
    const griff = e.target.closest('.dv-griff');
    const kachel = e.target.closest('.dv-kachel');
    const rahmen = e.target.closest('.dv-rahmen');
    if (griff && kachel) {
      const k = zustand.kacheln.find((x) => x._uid === kachel.dataset.uid);
      if (k) zugStart(e, { art: 'groesse', kachel: k, richtung: griff.dataset.griff });
      return;
    }
    if (kachel) {
      const k = zustand.kacheln.find((x) => x._uid === kachel.dataset.uid);
      if (k) zugStart(e, { art: 'kachel', kachel: k });
      return;
    }
    const kopf = e.target.closest('.dv-kopf, .dv-kopf-aus');
    if (kopf && rahmen) {
      kopfEinstOeffnen(Number(rahmen.dataset.seite));
      return;
    }
    const leer = e.target.closest('.dv-leer');
    if (leer && rahmen) {
      const s = Number(rahmen.dataset.seite);
      ui.leer = { seite: s, x: Number(leer.dataset.x), y: Number(leer.dataset.y) };
      ui.auswahl = null;
      ui.kopfEinst = false;
      ui.seite = s;
      zeichne(['vorschau', 'einst']);
      if (e.pointerType === 'mouse') setTimeout(() => $('#bibSuche').focus(), 0);
      return;
    }
    const karte = e.target.closest('.seite-karte');
    if (karte && (rahmen || e.target === karte)) {
      ui.seite = Number(karte.dataset.seite);
      ui.auswahl = null; ui.leer = null; ui.kopfEinst = false;
      zeichne(['vorschau', 'einst']);
    }
  });
}

// ================================================================ Bibliothek
function platziertZaehlen() {
  const m = new Map();
  for (const k of zustand.kacheln) {
    const quellen = (k.optionen && k.optionen.energie && k.optionen.energie.quellen) || [];
    const reihen = (k.optionen && k.optionen.diagramm && k.optionen.diagramm.reihen) || [];
    const wr = (k.optionen && k.optionen.werte && k.optionen.werte.reihen) || [];
    for (const id of new Set([k.variable, k.skript, ...quellen.map((q) => q.variable), ...reihen.map((r) => r.variable), ...wr.map((r) => r.variable),
      ...eigeneIds(k)])) if (id > 0) m.set(id, (m.get(id) || 0) + 1);
  }
  const kopf = zustand.kopf || {};
  for (const id of [kopf.temperatur, kopf.text]) if (id > 0) m.set(id, (m.get(id) || 0) + 1);
  return m;
}

/** Kategorie-Filter (Vorgabe 3.1): gewählt = Objekte, deren „kat“ die ID enthält; ohne Kategorien wie bisher nach Raum */
function inKategorie(o) {
  if (!ui.bibRaum) return true;
  if (bibliothek.kategorien.length) {
    const id = Number(ui.bibRaum);
    if (Array.isArray(o.kat)) return o.kat.includes(id);
    const kat = katIndex.get(id);
    return !!kat && o.pfad.startsWith(kat.pfad + ' / ');
  }
  return o.raum === ui.bibRaum;
}

/** Spalte „Freie Kacheln“ */
function renderVorlagen() {
  const app = $('#app');
  app.classList.toggle('vorlagen-zu', ui.vorlagenZu);
  $('#btnVorlagenKlappe').innerHTML = ui.vorlagenZu ? '&#x25B8;' : '&#x25C2;';
  const c = $('#vorlagenListe');
  c.textContent = '';
  for (const v of VORLAGEN) {
    const k = v.kachel();
    const groesse = `${k.b || 1} × ${k.h || 1}`;
    const item = el('div', { class: 'vorlage', title: `${v.name} (${groesse})\n${v.info}\nKlicken: hinzufügen · Ziehen: auf eine Seite legen` },
      el('span', { class: 'vorlage-sym', text: glyphe(symbolCode(v.symbol)) }),
      el('span', { class: 'vorlage-text' },
        el('span', { class: 'vorlage-name', text: v.name }),
        el('span', { class: 'vorlage-info', text: `${groesse} · ${v.info}` })));
    item.addEventListener('pointerdown', (e) => zugStart(e, { art: 'bib', vorlage: v }));
    c.append(item);
  }
}

/** Bibliotheksobjekt als Display-Kachel (1×1-Optik) in BIB_VORSCHAU Display-Pixeln */
function bibKachelBild(o, groesse) {
  const k = vorbelegung(o);
  k._bib = true;
  const w = hat(werte, o.id) ? werte[o.id] : { wert: o.wert, an: o.an };
  const e = kachelElement(k, groesse, groesse, schriftenFuer(3, 3), k.variable > 0 ? w : null);
  e.style.left = '0'; e.style.top = '0';
  return e;
}

function bibGefiltert() {
  const such = ui.bibSuche.trim().toLowerCase();
  const platziert = platziertZaehlen();
  const basis = bibliothek.objekte.filter((o) => {
    if (!inKategorie(o)) return false;
    if (ui.bibPlatzierte && platziert.has(o.id)) return false;
    if (such) {
      const heu = `${o.name || ''}\n${o.pfad || ''}\n${o.id}`.toLowerCase();
      if (!such.split(/\s+/).every((w) => heu.includes(w))) return false;
    }
    return true;
  });
  const anzahl = { alle: basis.length };
  for (const o of basis) {
    const a = o.objekt === 'skript' ? 'skript' : o.art;
    anzahl[a] = (anzahl[a] || 0) + 1;
  }
  const liste = ui.bibArt === 'alle' ? basis
    : basis.filter((o) => (o.objekt === 'skript' ? 'skript' : o.art) === ui.bibArt);
  return { liste, anzahl, platziert };
}

function renderBibliothek() {
  const bib = $('#bibliothek');
  bib.classList.toggle('zu', ui.bibZu);
  bib.style.setProperty('--bib-hoehe', ui.bibHoehe + 'px');
  $('#btnBibKlappe').innerHTML = ui.bibZu ? '&#x25B4;' : '&#x25BE;';
  $$('#bibAnsicht button').forEach((b) => b.classList.toggle('aktiv', b.dataset.ansicht === ui.bibAnsicht));
  $('#bibPlatzierte').checked = ui.bibPlatzierte;
  if (ui.bibZu) return;

  const { liste, anzahl, platziert } = bibGefiltert();

  // Arten
  const arten = $('#bibArten');
  arten.textContent = '';
  for (const [id, name] of ARTEN) {
    const n = anzahl[id] || 0;
    arten.append(el('button', {
      class: ui.bibArt === id ? 'aktiv' : '', disabled: !n && id !== 'alle' && ui.bibArt !== id,
      onclick: () => { ui.bibArt = id; renderBibliothek(); },
    }, el('span', { text: name }), el('span', { class: 'anzahl', text: String(n) })));
  }
  // Kategorien (alle Ordner aus Symcon, eingerückt nach Pfad); ohne Kategorien: Räume wie bisher
  const raum = $('#bibRaum');
  raum.textContent = '';
  if (bibliothek.kategorien.length) {
    $('#bibRaumLabel').textContent = 'Kategorie';
    const anzahlKat = new Map();
    for (const o of bibliothek.objekte) {
      for (const id of (Array.isArray(o.kat) ? o.kat : [])) anzahlKat.set(id, (anzahlKat.get(id) || 0) + 1);
    }
    raum.append(el('option', { value: '', text: 'Alle Kategorien' }));
    for (const kat of bibliothek.kategorien) {
      const tiefe = kat.pfad.split(' / ').length - 1;
      const n = anzahlKat.get(kat.id) || 0;
      raum.append(el('option', { value: String(kat.id), title: kat.pfad, selected: String(kat.id) === ui.bibRaum,
        text: ' '.repeat(tiefe * 2) + (tiefe ? '└ ' : '') + kat.name + (n ? ` (${n})` : '') }));
    }
  } else {
    $('#bibRaumLabel').textContent = 'Raum';
    const raeume = Array.from(new Set([...(bibliothek.raeume || []), ...bibliothek.objekte.map((o) => o.raum).filter(Boolean)]))
      .sort((a, b) => a.localeCompare(b, 'de'));
    raum.append(el('option', { value: '', text: 'Alle Räume' }));
    for (const r of raeume) raum.append(el('option', { value: r, text: r, selected: r === ui.bibRaum }));
  }
  raum.value = ui.bibRaum;
  if (raum.value !== ui.bibRaum) { ui.bibRaum = ''; raum.value = ''; }

  // Einträge
  const c = $('#bibListe');
  const rolle = c.scrollTop;
  requestAnimationFrame(() => { c.scrollTop = rolle; });
  c.textContent = '';
  if (!bibliothek.objekte.length) {
    c.append(el('div', { class: 'bib-leer', text: 'Die Bibliothek ist leer (keine Variablen/Skripte gefunden oder Laden fehlgeschlagen).' }));
    return;
  }
  if (!liste.length) {
    c.append(el('div', { class: 'bib-leer', text: 'Keine Treffer.' }));
    return;
  }
  const max = ui.bibAnsicht === 'liste' ? 500 : 250;
  const zeige = liste.slice(0, max);
  const haken = (id) => { const n = platziert.get(id) || 0; return n ? (n > 1 ? `✓×${n}` : '✓') : ''; };

  if (ui.bibAnsicht === 'liste') {
    const tb = el('tbody');
    for (const o of zeige) {
      const art = o.objekt === 'skript' ? 'skript' : o.art;
      const cp = symbolCode(o.symbol);
      const w = hat(werte, o.id) ? werte[o.id].wert : o.wert;
      const tr = el('tr', { class: 'bib-zeile', title: 'Klicken: hinzufügen · Ziehen: auf eine Seite legen' },
        el('td', { class: 'zelle-sym', text: glyphe(cp) }),
        el('td', {}, el('span', { class: 'art-marke', text: ART_NAME[art] || art || '?' })),
        el('td', { text: o.name || '' }),
        el('td', { class: 'zelle-leise', text: o.pfad || '' }),
        el('td', { text: w == null ? '' : String(w) }),
        el('td', { class: 'zelle-leise', text: String(o.id) }),
        el('td', { class: 'zelle-haken', text: haken(o.id) }));
      tr.addEventListener('pointerdown', (e) => zugStart(e, { art: 'bib', obj: o }));
      tb.append(tr);
    }
    c.append(el('table', { class: 'bib-zeilen' },
      el('thead', {}, el('tr', {}, ['', 'Art', 'Name', 'Pfad', 'Wert', 'ID', ''].map((t) => el('th', { text: t })))), tb));
  } else {
    const box = el('div', { class: 'bib-passend' });
    const groesse = parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--bib-kachel')) || 104;
    for (const o of zeige) {
      const bild = bibKachelBild(o, BIB_VORSCHAU);
      bild.style.transform = `scale(${groesse / BIB_VORSCHAU})`;
      bild.style.transformOrigin = '0 0';
      const h = haken(o.id);
      const item = el('div', { class: 'bib-kachel', title: `${o.name || ''}\n${o.pfad || ''}\nID ${o.id}\nKlicken: hinzufügen · Ziehen: auf eine Seite legen` },
        h ? el('span', { class: 'bib-haken', text: h }) : null,
        el('div', { class: 'bib-kachel-dv' }, bild),
        el('div', { class: 'bib-kachel-name', text: o.pfad || o.name || '' }));
      item.addEventListener('pointerdown', (e) => zugStart(e, { art: 'bib', obj: o }));
      box.append(item);
    }
    c.append(box);
  }
  if (liste.length > max) {
    c.append(el('div', { class: 'bib-mehr', text: `… und ${liste.length - max} weitere – Suche oder Filter verfeinern.` }));
  }
}

function bibEreignisse() {
  const suche = $('#bibSuche');
  suche.addEventListener('input', () => { ui.bibSuche = suche.value; renderBibliothek(); });
  suche.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') { suche.value = ''; ui.bibSuche = ''; renderBibliothek(); suche.blur(); e.preventDefault(); }
  });
  $('#bibRaum').addEventListener('change', (e) => { ui.bibRaum = e.target.value; renderBibliothek(); });
  $('#bibPlatzierte').addEventListener('change', (e) => { ui.bibPlatzierte = e.target.checked; renderBibliothek(); });
  $$('#bibAnsicht button').forEach((b) => b.addEventListener('click', () => {
    ui.bibAnsicht = b.dataset.ansicht;
    localStorage.setItem('p4editor.ansicht', ui.bibAnsicht);
    renderBibliothek();
  }));
  $('#btnBibKlappe').addEventListener('click', () => {
    ui.bibZu = !ui.bibZu;
    localStorage.setItem('p4editor.bibzu', ui.bibZu ? '1' : '0');
    renderBibliothek();
  });
  $('#bibGriff').addEventListener('pointerdown', (e) => zugStart(e, { art: 'bibhoehe' }));
}

function bibSucheStarten(zeichen) {
  if (ui.bibZu) { ui.bibZu = false; renderBibliothek(); }
  const s = $('#bibSuche');
  s.focus();
  if (zeichen) {
    s.value += zeichen;
    ui.bibSuche = s.value;
    renderBibliothek();
  }
}

// ================================================================ Einstellungen
function feld(label, ...inhalt) {
  return el('div', {}, el('label', { class: 'feld-label', text: label }), ...inhalt);
}

/** Änderung an der gewählten Kachel (nur Vorschau neu, Einstellungen bleiben stehen) */
function kachelSetzen(k, fn, gruppe, extra = []) {
  aendern(fn, { gruppe: gruppe ? gruppe + k._uid : null, teile: ['vorschau', 'kopf', ...extra] });
}

function objektBeschreibung(id) {
  const o = bibIndex.get(id);
  if (o) return { name: o.name || `#${id}`, pfad: `${o.pfad || ''} · ID ${id}` };
  return { name: `ID ${id}`, pfad: 'nicht in der Bibliothek' };
}

// Ablagefelder im Einstellungsfeld: Bibliotheksobjekt darauf ziehen (Variable, Energie-Rolle)
const ablagen = new Map();
let ablageZaehler = 0;
function ablageZiel(elem, fn) {
  const id = 'a' + (++ablageZaehler);
  elem.dataset.ablage = id;
  elem.title = elem.title || 'Variable aus der Bibliothek hierher ziehen';
  ablagen.set(id, fn);
  return elem;
}

/** Suchfeld mit Vorschlägen aus der Bibliothek (objektArt: 'variable' | 'skript');
 *  filter(o): nur passende Objekte; worte: Suchwörter, deren Treffer zuerst kommen */
function objektwahl(aktuell, objektArt, onwahl, filter = null, worte = null) {
  const box = el('div', { class: 'objektwahl' });
  if (aktuell > 0) {
    const d = objektBeschreibung(aktuell);
    const w = objektArt === 'variable' && hat(werte, aktuell) ? werte[aktuell].wert : null;
    box.append(el('div', { class: 'objekt-gewaehlt' },
      el('div', { class: 'og-text' },
        el('div', { class: 'og-name', text: d.name + (w != null && w !== '' ? ` = ${w}` : '') }),
        el('div', { class: 'og-pfad', text: d.pfad })),
      el('button', { class: 'knopf knopf-icon knopf-flach', text: '×', title: 'Entfernen', onclick: () => onwahl(0) })));
  }
  const eingabe = el('input', { type: 'search', autocomplete: 'off', spellcheck: false,
    placeholder: aktuell > 0 ? 'Ändern: Name, Pfad oder ID …' : 'Suchen: Name, Pfad oder ID …' });
  const vorschlaege = el('div', { class: 'vorschlaege', hidden: true });
  let treffer = [], markiert = 0;

  const zeigen = () => {
    const q = eingabe.value.trim().toLowerCase();
    treffer = bibliothek.objekte.filter((o) => o.objekt === objektArt && (!filter || filter(o)) &&
      (!q || q.split(/\s+/).every((w) => `${o.name}\n${o.pfad}\n${o.id}`.toLowerCase().includes(w))));
    if (worte) {
      const passt = (o) => worte.some((w) => `${o.name} ${o.pfad}`.toLowerCase().includes(w));
      treffer = [...treffer.filter(passt), ...treffer.filter((o) => !passt(o))];
    }
    treffer = treffer.slice(0, 60);
    markiert = 0;
    vorschlaege.textContent = '';
    if (!treffer.length) {
      const id = /^\d+$/.test(q) ? Number(q) : 0;
      vorschlaege.append(el('div', { class: 'vorschlag-leer',
        text: id ? `Nicht in der Bibliothek – Enter übernimmt ID ${id}.` : 'Keine Treffer.' }));
    }
    treffer.forEach((o, i) => {
      const w = hat(werte, o.id) ? werte[o.id].wert : o.wert;
      const v = el('div', { class: 'vorschlag' + (i === 0 ? ' markiert' : '') },
        el('div', { class: 'vorschlag-zeile' },
          el('span', { class: 'vorschlag-name', text: o.name || '' }),
          el('span', { class: 'vorschlag-wert', text: w == null ? '' : String(w) })),
        el('div', { class: 'vorschlag-pfad', text: `${o.pfad || ''} · ID ${o.id}` }));
      v.addEventListener('pointerdown', (e) => { e.preventDefault(); onwahl(o.id, o); });
      vorschlaege.append(v);
    });
    vorschlaege.hidden = false;
  };
  const markieren = (d) => {
    const v = $$('.vorschlag', vorschlaege);
    if (!v.length) return;
    markiert = grenze(markiert + d, 0, v.length - 1);
    v.forEach((x, i) => x.classList.toggle('markiert', i === markiert));
    v[markiert].scrollIntoView({ block: 'nearest' });
  };
  eingabe.addEventListener('focus', zeigen);
  eingabe.addEventListener('input', zeigen);
  eingabe.addEventListener('blur', () => { vorschlaege.hidden = true; });
  eingabe.addEventListener('keydown', (e) => {
    if (e.key === 'ArrowDown') { markieren(1); e.preventDefault(); }
    else if (e.key === 'ArrowUp') { markieren(-1); e.preventDefault(); }
    else if (e.key === 'Escape') { eingabe.value = ''; eingabe.blur(); }
    else if (e.key === 'Enter') {
      e.preventDefault();
      if (treffer[markiert]) onwahl(treffer[markiert].id, treffer[markiert]);
      else if (/^\d+$/.test(eingabe.value.trim())) onwahl(Number(eingabe.value.trim()));
    }
  });
  box.append(eingabe, vorschlaege);
  return box;
}

function symbolKnopf(wert, onwahl, leer = 'kein Symbol') {
  const cp = symbolCode(wert);
  return el('button', { class: 'knopf symbol-knopf', title: wert && !cp ? 'Unbekanntes Symbol – wird nicht angezeigt' : 'Symbol wählen',
    onclick: () => symbolDialogOeffnen(wert, onwahl) },
  el('span', { class: 'symbol-glyphe', text: glyphe(cp) }),
  el('span', { class: 'og-name', text: wert ? wert : leer }),
  wert ? el('span', { class: 'knopf-flach', text: '×', title: 'Entfernen',
    onclick: (e) => { e.stopPropagation(); onwahl(''); } }) : null);
}

function symbolFeld(label, wert, onwahl) {
  const unbekannt = wert && !symbolCode(wert);
  return feld(label, symbolKnopf(wert, onwahl),
    unbekannt ? el('div', { class: 'feld-fehler', text: 'Unbekanntes Symbol – wird nicht angezeigt.' }) : null);
}

/** Farbwähler mit „Standard“-Haken (-1) ohne Beschriftung */
function farbWahl(wert, standard, onwert, stdText = 'Standard') {
  const farbe = el('input', { type: 'color', value: hex(wert >= 0 ? wert : standard), disabled: wert < 0 });
  const std = el('input', { type: 'checkbox', checked: wert < 0 });
  farbe.addEventListener('input', () => onwert(vonHex(farbe.value)));
  std.addEventListener('change', () => {
    farbe.disabled = std.checked;
    onwert(std.checked ? -1 : vonHex(farbe.value));
  });
  return el('div', { class: 'farb-feld' }, farbe, el('label', { class: 'schalter-feld' }, std, stdText));
}

function farbFeld(label, wert, standard, onwert) {
  return feld(label, farbWahl(wert, standard, onwert));
}

/** Segmentauswahl (Knöpfe nebeneinander) */
function segment(optionen, aktuell, onwahl) {
  return el('div', { class: 'segment segment-voll' }, optionen.map(([wert, text]) => el('button', {
    class: wert === aktuell ? 'aktiv' : '', text, onclick: () => { if (wert !== aktuell) onwahl(wert); },
  })));
}

// ---------------------------------------------------------------- Einstellungen: Zustände, Trend, Energie, Kalender
function zustaendeAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Zustände' }));
  const regeln = (k.optionen && k.optionen.zustaende) || [];
  const erg = zustandErgebnis(k, wertFuer(k));
  c.append(el('p', { class: 'einst-hinweis klein', text: k.variable > 0
    ? 'Erste passende Regel (von oben) gilt. Text: {wert} = formatierter Wert, leer = Wert unverändert. „immer“ gehört ans Ende.'
    : 'Zustände werten die Variable der Kachel aus – zuerst oben eine Variable zuordnen.' }));
  const liste = () => k.optionen.zustaende;
  regeln.forEach((r, i) => {
    const setz = (fn, gruppe) => kachelSetzen(k, () => fn(liste()[i]), gruppe ? `zust${i}${gruppe}` : null);
    const wertFeld = el('input', { type: 'text', class: 'regel-wert', value: r.wert, placeholder: 'Wert', disabled: r.op === '*',
      oninput: (e) => setz((x) => { x.wert = e.target.value; }, 'wert') });
    const op = el('select', { class: 'regel-op', title: 'Bedingung',
      onchange: (e) => {
        const v = e.target.value;
        wertFeld.disabled = v === '*';
        if (v === '*') wertFeld.value = '';
        setz((x) => { x.op = v; if (v === '*') x.wert = ''; });
      } }, ZUSTAND_OPS.map(([v, t]) => el('option', { value: v, text: t, selected: r.op === v })));
    const schieben = (d) => aendern(() => { const l = liste(); const [x] = l.splice(i, 1); l.splice(i + d, 0, x); });
    const kopf = el('div', { class: 'regel-kopf' },
      el('span', { class: 'regel-nr', text: 'Wert' }), op, wertFeld,
      el('button', { class: 'knopf knopf-icon knopf-flach knopf-mini', text: '↑', title: 'Nach oben', disabled: i === 0, onclick: () => schieben(-1) }),
      el('button', { class: 'knopf knopf-icon knopf-flach knopf-mini', text: '↓', title: 'Nach unten', disabled: i === regeln.length - 1, onclick: () => schieben(1) }),
      el('button', { class: 'knopf knopf-icon knopf-flach knopf-mini knopf-gefahr', text: '×', title: 'Regel löschen',
        onclick: () => aendern(() => { liste().splice(i, 1); }) }));
    const text = el('input', { type: 'text', value: r.text, maxlength: String(MAX_TEXT), placeholder: 'Text (leer = Wert), z. B. {wert} – warm',
      oninput: (e) => setz((x) => { x.text = e.target.value.slice(0, MAX_TEXT); }, 'text') });
    const fuss = el('div', { class: 'regel-fuss' },
      farbWahl(r.farbe, k.farbe >= 0 ? k.farbe : FARBE_KACHEL, (v) => setz((x) => { x.farbe = v; }, 'farbe'), 'Farbe bleibt'),
      symbolKnopf(r.symbol, (n) => aendern(() => { liste()[i].symbol = n; }), 'Symbol bleibt'));
    c.append(el('div', { class: 'regel' + (erg && erg.index === i ? ' aktiv' : '') },
      erg && erg.index === i ? el('span', { class: 'regel-marke', text: 'gilt jetzt' }) : null, kopf, text, fuss));
  });
  c.append(el('div', { class: 'knopf-zeile' },
    el('button', { class: 'knopf knopf-klein', text: '+ Zustand', disabled: regeln.length >= MAX_ZUSTAENDE,
      title: regeln.length >= MAX_ZUSTAENDE ? `Höchstens ${MAX_ZUSTAENDE} Zustände` : 'Regel hinzufügen',
      onclick: () => aendern(() => {
        const l = (k.optionen.zustaende = k.optionen.zustaende || []);
        const neu = { op: '=', wert: '', text: '', farbe: -1, symbol: '' };
        const imm = l.length && l[l.length - 1].op === '*';
        l.splice(imm ? l.length - 1 : l.length, 0, neu);
      }) }),
    el('span', { class: 'zaehler', text: `${regeln.length}/${MAX_ZUSTAENDE}` })));
}

function trendAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Trend' }));
  const h = trendStunden(k);
  c.append(segment(TREND_STUFEN, h, (s) => aendern(() => {
    if (s) k.optionen.trend = { ...(k.optionen.trend || {}), stunden: s }; else delete k.optionen.trend;
  })));
  let hinweis = 'Linie im unteren Drittel der Kachel, aus dem Archiv der Variable.';
  let warn = false;
  if (h) {
    const o = bibIndex.get(k.variable);
    const tr = trendFuer(k);
    if (!(k.variable > 0)) { hinweis = 'Trend braucht eine Variable (Zahl oder Bool), die archiviert wird.'; warn = true; }
    else if (o && o.vtyp === 3) { hinweis = 'Text-Variablen haben keinen Trend.'; warn = true; }
    else if (tr && tr.fehler) { hinweis = 'Kein Trend: ' + tr.fehler; warn = true; }
    else if (tr && tr.p) hinweis = `Bereich ${tr.min} – ${tr.max} (48 Punkte)`;
    else hinweis = 'Verlauf wird geladen …';
  }
  c.append(el('div', { class: warn ? 'feld-warnung' : 'einst-hinweis klein', text: hinweis }));
}

/** Einheit aus Profil oder formatiertem Wert raten (energie-kacheln.md 3.2) */
function einheitRaten(o) {
  const p = String(o.profil || '');
  if (/~Watt/i.test(p)) return 'W';
  if (/~Electricity/i.test(p)) return 'kWh';
  if (/~Gas|~Water/i.test(p)) return 'm3';
  if (/~Battery|~Intensity|~Humidity/i.test(p)) return '%';
  const m = String(o.wert == null ? '' : o.wert).match(/\d\s*(kWh|Wh|kW|W|m³|m3|%|l)\s*$/);
  return m ? (m[1] === 'm³' ? 'm3' : m[1]) : null;
}
const artFuer = (ein) => (['Wh', 'kWh', 'l', 'm3'].includes(ein) ? 'zaehler' : ein === '%' ? 'wert' : 'leistung');

/** Zeile einer Energie-Rolle: Variablenauswahl (+ Ziehen aus der Bibliothek), Einheit, umkehren, Farbe, Name */
function rolleZeile(k, rolle) {
  const info = ROLLEN[rolle];
  const quellen = (k.optionen.energie && k.optionen.energie.quellen) || [];
  const q = quellen.find((x) => x.rolle === rolle) || null;
  const finde = () => k.optionen.energie.quellen.find((x) => x.rolle === rolle);
  const setz = (fn, gruppe) => kachelSetzen(k, () => { const x = finde(); if (x) fn(x); }, gruppe ? `q${rolle}${gruppe}` : null);
  const variableSetzen = (id, o) => aendern(() => {
    const e = (k.optionen.energie = k.optionen.energie || energieStandard(k.typ));
    e.quellen = e.quellen || [];
    const i = e.quellen.findIndex((x) => x.rolle === rolle);
    if (!id) { if (i >= 0) e.quellen.splice(i, 1); return; }
    const neu = i >= 0 ? e.quellen[i] : { rolle, variable: 0, art: 'leistung', einheit: 'W', faktor: 1, umkehren: false, farbe: -1 };
    neu.variable = id;
    const ein = o ? einheitRaten(o) : null;
    if (ein) { neu.einheit = ein; neu.faktor = EINHEIT_FAKTOR[ein]; neu.art = artFuer(ein); }
    if (i < 0) e.quellen.push(neu);
  });
  const fz = q && q.farbe >= 0 ? q.farbe : info.farbe;
  const box = el('div', { class: 'rolle' + (q ? ' belegt' : '') },
    el('div', { class: 'rolle-kopf' },
      el('span', { class: 'rolle-punkt', style: { background: hex(fz) } }),
      el('span', { class: 'rolle-name', text: info.name }),
      el('span', { class: 'rolle-id', text: rolle })));
  const wahl = objektwahl(q ? q.variable : 0, 'variable', variableSetzen, (o) => o.vtyp === 1 || o.vtyp === 2, info.such);
  box.append(ablageZiel(wahl, (o) => {
    if (o.objekt !== 'variable') return meldung('Hier passen nur Variablen.', true);
    variableSetzen(o.id, o);
  }));
  if (q) {
    const einheit = el('select', { title: 'Einheit der Variable (Faktor auf W/Wh/Liter)',
      onchange: (e) => setz((x) => { x.einheit = e.target.value; x.faktor = EINHEIT_FAKTOR[x.einheit] || 1; x.art = artFuer(x.einheit); }) },
    EINHEITEN.map(([v, t]) => el('option', { value: v, text: t, selected: q.einheit === v })));
    const umk = el('input', { type: 'checkbox', checked: !!q.umkehren, onchange: (e) => setz((x) => { x.umkehren = e.target.checked; }) });
    box.append(el('div', { class: 'rolle-details' },
      einheit,
      el('label', { class: 'schalter-feld', title: 'Vorzeichen drehen' }, umk, 'umkehren'),
      farbWahl(q.farbe, info.farbe, (v) => setz((x) => { x.farbe = v; }, 'farbe'))));
    box.append(el('input', { type: 'text', class: 'rolle-name-feld', value: q.name || '', maxlength: '20', placeholder: `Name (Standard: ${info.name.split(' (')[0]})`,
      oninput: (e) => setz((x) => { if (e.target.value) x.name = e.target.value; else delete x.name; }, 'name') }));
  }
  return box;
}

function energieAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Energie' }));
  const e = k.optionen.energie || energieStandard(k.typ);
  const block = (fn) => aendern(() => { fn(k.optionen.energie = k.optionen.energie || energieStandard(k.typ)); });
  c.append(feld('Modus', segment([['leistung', 'Leistung jetzt'], ['tag', 'Tag (Summen)']], e.modus === 'tag' ? 'tag' : 'leistung',
    (m) => block((x) => { x.modus = m; }))));
  const ums = el('input', { type: 'checkbox', checked: e.umschalten !== false, onchange: (ev) => block((x) => { x.umschalten = ev.target.checked; }) });
  const schw = el('input', { type: 'number', min: '1', max: '10000', step: '1', value: String(ganz(e.schwelle_w, 10)), style: { width: '90px' },
    onchange: (ev) => block((x) => { x.schwelle_w = grenze(ganz(ev.target.value, 10), 1, 10000); }) });
  const co2 = el('input', { type: 'checkbox', checked: e.co2 !== false, onchange: (ev) => block((x) => { x.co2 = ev.target.checked; }) });
  c.append(el('div', { class: 'energie-optionen' },
    el('label', { class: 'schalter-feld' }, ums, 'Antippen wechselt Modus'),
    el('label', { class: 'schalter-feld', title: 'Anteil des Hausverbrauchs aus PV direkt und Akku-Entladung' }, co2, 'CO₂-frei anzeigen'),
    el('label', { class: 'schalter-feld', title: 'An das Display senden erst ab dieser Änderung (Standard 10 W)' }, 'Schwelle', schw, 'W')));
  const gruppen = ROLLEN_GRUPPEN.energie;
  const d = vorschauDaten(k);
  c.append(el('div', { class: d.beispiel ? 'feld-warnung' : 'einst-hinweis klein',
    text: !hatQuellen(k) ? 'Es werden nur Kreise mit zugeordneter Variable gezeigt – Variablen den Rollen zuordnen.'
      : d.beispiel ? 'Vorschau zeigt Beispieldaten' + (d.fehler ? ` (${d.fehler})` : '.') : 'Vorschau mit echten Daten aus Symcon.' }));
  for (const [titel, rollen] of gruppen) {
    c.append(el('div', { class: 'rollen-titel', text: titel }));
    for (const r of rollen) c.append(rolleZeile(k, r));
  }
  const fremd = (e.quellen || []).filter((q) => q.variable > 0 && !gruppen.some(([, rl]) => rl.includes(q.rolle)));
  if (fremd.length) {
    c.append(el('p', { class: 'einst-hinweis klein', text: `Weitere belegte Rollen (in dieser Ansicht nicht genutzt): ${fremd.map((q) => q.rolle).join(', ')}` }));
  }
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Variable aus der Bibliothek auf eine Rolle ziehen oder suchen. Einheit wird aus dem Profil vorbelegt. CO₂-frei = Anteil des Hausverbrauchs aus PV direkt und Akku (Festlegung, keine Norm).' }));
}

function kalenderAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Kalender' }));
  const kal = k.optionen.kalender || kalenderStandard();
  const block = (fn, gruppe) => kachelSetzen(k, () => { fn(k.optionen.kalender = k.optionen.kalender || kalenderStandard()); }, gruppe, ['einst']);
  const liste = bibliothek.kalender || [];
  const wahl = el('select', { onchange: (e) => block((x) => { x.instanz = ganz(e.target.value, 0); }) },
    el('option', { value: '0', text: liste.length ? '– Kalender wählen –' : '– kein Kalender vorhanden –', selected: !kal.instanz }),
    liste.map((x) => el('option', { value: String(x.id), text: `${x.name} (#${x.id})`, selected: x.id === kal.instanz })));
  if (kal.instanz > 0 && !liste.some((x) => x.id === kal.instanz)) {
    wahl.append(el('option', { value: String(kal.instanz), text: `#${kal.instanz} (fehlt)`, selected: true }));
  }
  c.append(feld('Kalender-Instanz', wahl));
  if (!liste.length) c.append(el('div', { class: 'feld-warnung', text: 'Keine Instanz des Moduls „Kalender“ gefunden. In Symcon eine Kalender-Instanz (iCal-Adresse) anlegen.' }));
  else if (!kal.instanz || !liste.some((x) => x.id === kal.instanz)) c.append(el('div', { class: 'feld-warnung', text: 'Ohne gültige Kalender-Instanz lehnt Symcon das Speichern ab.' }));
  const zf = (wert, min, max, fn) => el('input', { type: 'number', min: String(min), max: String(max), step: '1', value: String(wert), style: { width: '100%' },
    onchange: (e) => block((x) => fn(x, grenze(ganz(e.target.value, wert), min, max))) });
  c.append(el('div', { class: 'einst-reihe', style: { marginTop: '4px' } },
    feld('Tage voraus (1–31)', zf(kal.tage, 1, 31, (x, v) => { x.tage = v; })),
    feld('Termine (1–20)', zf(kal.max, 1, 20, (x, v) => { x.max = v; }))));
  const d = vorschauDaten(k);
  if (d.beispiel && d.fehler) c.append(el('div', { class: 'feld-warnung', text: `Vorschau zeigt Beispieldaten (${d.fehler})` }));
}

/** Wetter (schnittstelle-kacheln-6.md 3): Instanz des Moduls „Wetter (Open-Meteo)“, Anzahl Tage 0–7 */
function wetterAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Wetter' }));
  const w = k.optionen.wetter || wetterStandard();
  const block = (fn, gruppe) => kachelSetzen(k, () => { fn(k.optionen.wetter = k.optionen.wetter || wetterStandard()); }, gruppe, ['einst']);
  const liste = bibliothek.wetter || [];
  const wahl = el('select', { onchange: (e) => block((x) => { x.instanz = ganz(e.target.value, 0); }) },
    el('option', { value: '0', text: liste.length ? '– Wetter-Instanz wählen –' : '– keine Wetter-Instanz vorhanden –', selected: !w.instanz }),
    liste.map((x) => el('option', { value: String(x.id), text: `${x.name} (#${x.id})`, selected: x.id === w.instanz })));
  if (w.instanz > 0 && !liste.some((x) => x.id === w.instanz)) {
    wahl.append(el('option', { value: String(w.instanz), text: `#${w.instanz} (fehlt)`, selected: true }));
  }
  c.append(feld('Wetter-Instanz', wahl));
  if (!liste.length) c.append(el('div', { class: 'feld-warnung', text: 'Keine Wetter-Instanz gefunden. In Symcon eine Instanz des Moduls „Wetter (Open-Meteo)“ anlegen.' }));
  else if (!w.instanz || !liste.some((x) => x.id === w.instanz)) c.append(el('div', { class: 'feld-warnung', text: 'Ohne gültige Wetter-Instanz zeigt das Display nur „–“.' }));
  const tage = el('select', { onchange: (e) => block((x) => { x.tage = grenze(ganz(e.target.value, 5), 0, WETTER_MAX_TAGE); }) },
    Array.from({ length: WETTER_MAX_TAGE + 1 }, (_, i) => el('option', { value: String(i),
      text: i === 0 ? '0 (nur „jetzt“)' : i === 1 ? '1 (heute)' : `${i} Tage`, selected: i === w.tage })));
  c.append(feld('Vorhersage (Tage)', tage));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Breiter als hoch: links „jetzt“, rechts so viele Tage, wie nebeneinander passen. Höher als breit: Tage als Zeilen. 1 × 1: nur „jetzt“.' }));
  const d = vorschauDaten(k);
  if (d.beispiel && d.fehler) c.append(el('div', { class: 'feld-warnung', text: `Vorschau zeigt Beispieldaten (${d.fehler})` }));
}

/** Variablenfeld mit Suche und Ablage (Ziehen aus der Bibliothek) */
function variablenFeld(aktuell, onwahl, filter = null, worte = null) {
  return ablageZiel(objektwahl(aktuell, 'variable', onwahl, filter, worte), (o) => {
    if (o.objekt !== 'variable') return meldung('Hier passen nur Variablen.', true);
    onwahl(o.id, o);
  });
}

const intervallText = (dt) => (dt < 3600 ? `${dt / 60} min` : dt < 86400 ? `${dt / 3600} h` : '1 Tag');

/** Eine Diagramm-Reihe: Variable, Legendentext, Art, Farbe */
function reiheZeile(k, i) {
  const r = k.optionen.diagramm.reihen[i];
  const std = REIHE_FARBEN[i % REIHE_FARBEN.length];
  const fz = r.farbe >= 0 ? r.farbe : std;
  const setz = (fn, gruppe, extra = []) => kachelSetzen(k, () => fn(k.optionen.diagramm.reihen[i]), gruppe ? `r${i}${gruppe}` : null, extra);
  const variableSetzen = (id, o) => {
    aendern(() => {
      const x = k.optionen.diagramm.reihen[i];
      x.variable = id;
      if (id && o) x.art = o.zaehler === true || (o.zaehler === undefined && artFuer(einheitRaten(o)) === 'zaehler') ? 'zaehler' : 'wert';
    });
    werteHolen();
  };
  const o = r.variable > 0 ? bibIndex.get(r.variable) : null;
  const box = el('div', { class: 'rolle' + (r.variable > 0 ? ' belegt' : '') },
    el('div', { class: 'rolle-kopf' },
      el('span', { class: 'rolle-punkt', style: { background: hex(fz) } }),
      el('span', { class: 'rolle-name', text: `Reihe ${i + 1}` }),
      el('span', { class: 'rolle-id', text: r.variable > 0 ? (r.art === 'zaehler' ? 'Zähler' : 'Wert') : 'leer' })));
  box.append(variablenFeld(r.variable, variableSetzen, (x) => x.vtyp === 1 || x.vtyp === 2));
  if (r.variable > 0) {
    box.append(el('input', { type: 'text', class: 'rolle-name-feld', value: r.name, maxlength: '32',
      placeholder: `Legende (leer = ${o && o.name ? o.name : 'Variablenname'})`,
      oninput: (e) => setz((x) => { x.name = e.target.value.slice(0, 32); }, 'name') }));
    const art = el('select', { title: 'Zähler: Verbrauch je Intervall (wachsender Zählerstand) · Wert: Mittelwert je Intervall',
      onchange: (e) => setz((x) => { x.art = e.target.value; }, null, ['einst']) },
    [['zaehler', 'Zähler'], ['wert', 'Wert']].map(([v, t]) => el('option', { value: v, text: t, selected: r.art === v })));
    box.append(el('div', { class: 'rolle-details' }, art, farbWahl(r.farbe, std, (v) => setz((x) => { x.farbe = v; }, 'farbe'))));
    if (o && o.archiviert === false) {
      box.append(el('div', { class: 'feld-warnung', text: 'Variable wird nicht archiviert – ohne Archiv bleibt die Reihe leer.' }));
    }
  }
  return box;
}

function diagrammAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: k.typ === 'linie' ? 'Liniendiagramm' : 'Balkendiagramm' }));
  const d = k.optionen.diagramm;
  const block = (fn) => kachelSetzen(k, () => fn(k.optionen.diagramm), null, ['einst']);
  const { n, dt } = diagrammRaster(k.typ, d.zeitraum);
  c.append(el('div', { class: 'einst-reihe' },
    feld('Zeitraum', el('select', { onchange: (e) => block((x) => { x.zeitraum = e.target.value; }) },
      ZEITRAEUME.map(([z, t]) => el('option', { value: z, text: t, selected: z === d.zeitraum })))),
    el('div', { class: 'einst-hinweis klein', style: { marginTop: '28px' }, text: `${n} × ${intervallText(dt)}` })));
  const opt = el('div', { class: 'energie-optionen' });
  if (k.typ === 'balken') {
    opt.append(el('label', { class: 'schalter-feld' }, el('input', { type: 'checkbox', checked: d.gestapelt,
      onchange: (e) => block((x) => { x.gestapelt = e.target.checked; }) }), 'Gestapelt (Reihen übereinander)'));
  }
  opt.append(el('label', { class: 'schalter-feld' }, el('input', { type: 'checkbox', checked: d.legende,
    onchange: (e) => block((x) => { x.legende = e.target.checked; }) }), 'Legende zeigen'));
  c.append(opt);
  const v = vorschauDaten(k);
  c.append(el('div', { class: v.beispiel && hatQuellen(k) ? 'feld-warnung' : 'einst-hinweis klein',
    text: !hatQuellen(k) ? 'Bis zu 4 Variablen zuordnen (suchen oder aus der Bibliothek ziehen). Unbelegte Reihen werden nicht gezeigt.'
      : v.beispiel ? 'Vorschau zeigt Beispieldaten' + (v.fehler ? ` (${v.fehler})` : '.') : 'Vorschau mit echten Daten aus dem Archiv.' }));
  d.reihen.forEach((_, i) => c.append(reiheZeile(k, i)));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Art „Zähler“ = Verbrauch je Intervall (Archiv-Aggregation Zähler), „Wert“ = Mittelwert. Vorbelegung aus dem Archiv. Legende: leer = Variablenname, dazu Summe bzw. aktueller Wert.' }));
}

/** Eine Zeile der Werte-Kachel: Variable, Name, Symbol, Farbe, „ד leert die Zeile (kacheln-5 6) */
function werteZeile(k, i) {
  const r = k.optionen.werte.reihen[i];
  const setz = (fn, gruppe, extra = []) => kachelSetzen(k, () => fn(k.optionen.werte.reihen[i]), gruppe ? `w${i}${gruppe}` : null, extra);
  const variableSetzen = (id) => {
    aendern(() => { k.optionen.werte.reihen[i].variable = id; });
    werteHolen();
  };
  const o = r.variable > 0 ? bibIndex.get(r.variable) : null;
  const box = el('div', { class: 'rolle' + (r.variable > 0 ? ' belegt' : '') },
    el('div', { class: 'rolle-kopf' },
      el('span', { class: 'rolle-name', text: `Wert ${i + 1}` }),
      el('span', { class: 'rolle-id', text: r.variable > 0 ? '' : 'leer' }),
      r.variable > 0 || r.name || r.symbol || r.farbe >= 0
        ? el('button', { class: 'knopf knopf-icon knopf-flach', text: '×', title: 'Zeile leeren',
          onclick: () => aendern(() => { k.optionen.werte.reihen[i] = leererWert(); }) }) : null));
  box.append(variablenFeld(r.variable, variableSetzen));
  if (r.variable > 0) {
    box.append(el('input', { type: 'text', class: 'rolle-name-feld', value: r.name, maxlength: String(MAX_TEXT),
      placeholder: `Name (leer = ${o && o.name ? o.name : 'Variablenname'})`,
      oninput: (e) => setz((x) => { x.name = e.target.value.slice(0, MAX_TEXT); }, 'name') }));
    box.append(el('div', { class: 'rolle-details' },
      symbolKnopf(r.symbol, (nm) => aendern(() => { k.optionen.werte.reihen[i].symbol = nm; })),
      farbWahl(r.farbe, 0xffffff, (v) => setz((x) => { x.farbe = v; }, 'farbe'))));
    if (r.symbol && !symbolCode(r.symbol)) box.append(el('div', { class: 'feld-fehler', text: 'Unbekanntes Symbol – wird nicht angezeigt.' }));
  }
  return box;
}

function werteAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Werte' }));
  const n = belegteWerte(k).length;
  c.append(el('div', { class: n ? 'einst-hinweis klein' : 'feld-warnung',
    text: n ? `${n} von ${MAX_REIHEN} Werten belegt. Unbelegte Zeilen werden nicht angezeigt.`
      : 'Bis zu 4 Variablen zuordnen (suchen oder aus der Bibliothek auf die Zeile oder die Kachel ziehen). Ohne Variable zeigt das Display „Keine Werte“.' }));
  k.optionen.werte.reihen.forEach((_, i) => c.append(werteZeile(k, i)));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Wert = formatierter Text aus Symcon (Profil/Darstellung). Name: leer = Variablenname. Farbe = Textfarbe des Werts (Standard weiß).' }));
}

/** Bibliotheksvariable auf eine Werte-Kachel gezogen: erste freie Reihe füllen (kacheln-5 6) */
function werteAblegen(k, o) {
  if (o.objekt !== 'variable') return meldung('Auf eine Werte-Kachel passen nur Variablen.', true);
  const reihen = k.optionen.werte.reihen;
  const i = reihen.findIndex((r) => !(r.variable > 0));
  if (i < 0) return meldung(`Alle ${MAX_REIHEN} Werte sind belegt – zuerst eine Zeile leeren.`, true);
  aendern(() => {
    k.optionen.werte.reihen[i] = { ...leererWert(), variable: ganz(o.id, 0) };
    ui.auswahl = k._uid;
  });
  werteHolen();
  meldung(`„${o.name || o.id}“ als Wert ${i + 1} eingetragen.`);
}

// ---------------------------------------------------------------- Rollo / Heizung / Gehe zu Seite (schnittstelle-kacheln-7.md 5)
/** Objekt-IDs in optionen.rollo / optionen.heizung (nur passend zum Typ) */
function eigeneIds(k) {
  const o = k.optionen || {};
  if (k.typ === 'rollo' && o.rollo) return [o.rollo.zustand, o.rollo.ziel, o.rollo.skript];
  if (k.typ === 'heizung' && o.heizung) return [o.heizung.soll, o.heizung.ist];
  return [];
}

/** Bibliotheksvariable auf Rollo (→ zustand) bzw. Heizung (→ soll, belegt → ist) gezogen */
function eigenAblegen(k, o) {
  if (o.objekt !== 'variable') return meldung('Hier passen nur Variablen.', true);
  const id = ganz(o.id, 0);
  let wo = '';
  aendern(() => {
    if (k.typ === 'rollo') {
      k.optionen.rollo = { ...(k.optionen.rollo || rolloStandard()), zustand: id };
      k.variable = id;
      wo = 'Zustand';
    } else {
      const h = k.optionen.heizung = k.optionen.heizung || heizungStandard();
      if (h.soll > 0 && h.soll !== id) { h.ist = id; wo = 'Ist'; } else { h.soll = id; wo = 'Soll'; }
    }
    if (!k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
    ui.auswahl = k._uid;
  });
  werteHolen();
  meldung(`„${o.name || o.id}“ als ${wo} eingetragen.`);
}

/** Typwechsel: Kachel-Variable ↔ rollo.zustand / heizung.soll übertragen (Rollo/Heizung haben keine Kachel-Variable) */
function typVariableUebertragen(k, alt) {
  const o = k.optionen;
  const feldVon = (t) => (t === 'rollo' ? [o.rollo, 'zustand'] : t === 'heizung' ? [o.heizung, 'soll'] : null);
  const neu = feldVon(k.typ), vorher = feldVon(alt);
  if (neu && neu[0] && k.variable > 0) {
    if (!(neu[0][neu[1]] > 0)) neu[0][neu[1]] = k.variable;
    k.variable = k.typ === 'rollo' ? neu[0][neu[1]] : 0;   // Rollo: Modul spiegelt zustand in variable
  } else if (!EIGEN.has(k.typ) && !SPEZIAL.has(k.typ) && vorher && vorher[0] && !(k.variable > 0) && vorher[0][vorher[1]] > 0) {
    k.variable = vorher[0][vorher[1]];
  }
  if (k.typ === 'rollo' && o.rollo) k.variable = o.rollo.zustand;
}

/** Zahlenfeld, leer = 0 (= automatisch) */
function autoZahl(wert, platzhalter, onwert) {
  return el('input', { type: 'number', step: 'any', value: wert ? String(wert) : '', placeholder: platzhalter, style: { width: '100%' },
    onchange: (e) => {
      const t = e.target.value.trim();
      const v = t === '' ? 0 : zahl(t.replace(',', '.'), NaN);
      if (!Number.isFinite(v)) { e.target.value = wert ? String(wert) : ''; return; }
      onwert(v);
    } });
}

function rolloAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Rollo' }));
  const r = k.optionen.rollo || rolloStandard();
  const setz = (fn, gruppe, extra = ['einst']) => kachelSetzen(k, () => { fn(k.optionen.rollo = k.optionen.rollo || rolloStandard()); }, gruppe, extra);
  const wahl = (feldName) => (id, o) => {
    aendern(() => {
      const x = k.optionen.rollo = k.optionen.rollo || rolloStandard();
      x[feldName] = id;
      if (feldName === 'zustand') k.variable = id;   // wie Modul gespiegelt
      if (o && feldName === 'zustand' && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
    });
    werteHolen();
  };
  c.append(feld('Zustand (Anzeige)', variablenFeld(r.zustand, wahl('zustand'))));
  if (!(r.zustand > 0)) c.append(el('div', { class: 'feld-warnung', text: 'Ohne Zustand-Variable zeigt das Display „–“.' }));
  c.append(feld('Skript (optional, statt Variable)', objektwahl(r.skript, 'skript', (id) => aendern(() => {
    (k.optionen.rollo = k.optionen.rollo || rolloStandard()).skript = id;
  }))));
  if (r.skript > 0) {
    c.append(el('p', { class: 'einst-hinweis klein', text: 'Das Skript bekommt $_IPS[\'VALUE\'] = „hoch“ oder „runter“, dazu SENDER = „Wanddisplay“ und KACHEL = Kachel-ID.' }));
  } else {
    c.append(feld('Ziel-Variable (leer = Zustand-Variable)', variablenFeld(r.ziel, wahl('ziel'))));
    const txt = (name, f) => feld(name, el('input', { type: 'text', value: r[f], maxlength: String(MAX_TEXT), spellcheck: false, style: { width: '100%' },
      oninput: (e) => setz((x) => { x[f] = e.target.value.slice(0, MAX_TEXT); }, 'ro' + f, []) }));
    c.append(el('div', { class: 'einst-reihe' }, txt('Wert für „hoch“', 'hoch'), txt('Wert für „runter“', 'runter')));
    c.append(el('p', { class: 'einst-hinweis klein', text: 'Wird per RequestAction gesetzt und passend zum Variablentyp umgewandelt (bool: true/1, Zahl mit Komma oder Punkt, Text). Standard: hoch = 0, runter = 100 (Rollladen-Darstellung: 0 % = offen).' }));
    const zid = r.ziel > 0 ? r.ziel : r.zustand;
    const o = zid > 0 ? bibIndex.get(zid) : null;
    if (zid > 0 && o && o.aktion === false) {
      c.append(el('div', { class: 'feld-warnung', text: `${r.ziel > 0 ? 'Ziel' : 'Zustand'}-Variable hat keine Aktion – die Pfeile erscheinen ausgegraut. Ziel-Variable mit Aktion oder ein Skript wählen.` }));
    }
  }
}

function heizungAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Heizung' }));
  const h = k.optionen.heizung || heizungStandard();
  const setz = (fn) => kachelSetzen(k, () => { fn(k.optionen.heizung = k.optionen.heizung || heizungStandard()); }, null, ['einst']);
  const wahl = (feldName) => (id, o) => {
    aendern(() => {
      const x = k.optionen.heizung = k.optionen.heizung || heizungStandard();
      x[feldName] = id;
      if (o && feldName === 'soll' && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
    });
    werteHolen();
  };
  const zahlVar = (x) => x.vtyp === 1 || x.vtyp === 2;
  c.append(feld('Soll (Float-Variable mit Aktion)', variablenFeld(h.soll, wahl('soll'), zahlVar, ['soll', 'temperatur'])));
  const so = h.soll > 0 ? bibIndex.get(h.soll) : null;
  if (!(h.soll > 0)) c.append(el('div', { class: 'feld-warnung', text: 'Ohne Soll-Variable zeigt das Display „–“ und ist nicht bedienbar.' }));
  else if (so && so.aktion === false) c.append(el('div', { class: 'feld-warnung', text: 'Soll-Variable hat keine Aktion – der Regler ist nicht bedienbar.' }));
  else if (so && so.vtyp !== 2) c.append(el('div', { class: 'feld-warnung', text: 'Soll-Variable ist keine Float-Variable.' }));
  c.append(feld('Ist (optional, nur Anzeige)', variablenFeld(h.ist, wahl('ist'), zahlVar, ['ist', 'temperatur'])));
  const ber = heizungBereich({ ...h, min: 0, max: 0, schritt: 0 });
  c.append(el('div', { class: 'einst-reihe' },
    feld('Min', autoZahl(h.min, dez(ber.min, ber.min % 1 ? 1 : 0), (v) => setz((x) => { x.min = v; }))),
    feld('Max', autoZahl(h.max, dez(ber.max, ber.max % 1 ? 1 : 0), (v) => setz((x) => { x.max = v; }))),
    feld('Schritt', autoZahl(h.schritt, dez(ber.schritt, ber.schritt % 1 ? 1 : 0), (v) => setz((x) => { x.schritt = Math.max(0, v); })))));
  if (h.min && h.max && h.max <= h.min) c.append(el('div', { class: 'feld-fehler', text: 'Max muss größer als Min sein.' }));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Leer = aus Profil/Darstellung der Soll-Variable, sonst 5 / 30 / 0,5. Ab 2 × 2 (kürzere Seite ≥ 260 px) ist der Regler direkt auf der Kachel bedienbar, kleiner öffnet Tippen eine Vollbild-Karte mit Regler und −/+.' }));
}

function seiteAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Seite' }));
  const z = (k.optionen.seite || seiteStandard()).ziel;
  const wahl = el('select', { onchange: (e) => kachelSetzen(k, () => {
    (k.optionen.seite = k.optionen.seite || seiteStandard()).ziel = ganz(e.target.value, 0);
  }, null, ['einst']) }, zustand.seiten.map((sd, i) => el('option', { value: String(i), text: `${i + 1}: ${sd.name}`, selected: i === z })));
  if (!zustand.seiten[z]) wahl.append(el('option', { value: String(z), text: `${z + 1}: (fehlt)`, selected: true }));
  c.append(feld('Zielseite', wahl));
  if (!zustand.seiten[z]) c.append(el('div', { class: 'feld-warnung', text: 'Zielseite fehlt – Tippen bewirkt auf dem Display nichts.' }));
  else if (z === k.seite) c.append(el('div', { class: 'feld-warnung', text: 'Die Zielseite ist die Seite der Kachel selbst.' }));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Beschriftung leer = Name der Zielseite. Beim Verschieben oder Löschen von Seiten wird das Ziel mitgeführt.' }));
}

function kameraAbschnitt(c, k) {
  c.append(el('div', { class: 'einst-abschnitt', text: 'Kamera' }));
  const cam = k.optionen.kamera;
  const setz = (fn, gruppe, extra = []) => kachelSetzen(k, () => fn(k.optionen.kamera), gruppe, extra);
  c.append(feld('Snapshot-Adresse (JPEG)', el('input', { type: 'text', value: cam.url, spellcheck: false, autocomplete: 'off',
    placeholder: 'http://192.168.2.20:1984/api/frame.jpeg?src=haustuer',
    oninput: (e) => setz((x) => { x.url = e.target.value.trim(); }, 'kurl') })));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'RTSP-Kameras über go2rtc: …/api/frame.jpeg?src=<name>, sonst die Snapshot-Adresse der Kamera. Die Adresse bleibt in Symcon; das Display holt das Bild verkleinert über den WebHook.' }));
  // Formular nur, damit der Browser das Passwortfeld nicht anmahnt
  c.append(el('form', { class: 'einst-reihe', autocomplete: 'off', onsubmit: (e) => e.preventDefault() },
    feld('Benutzer (optional)', el('input', { type: 'text', value: cam.benutzer, autocomplete: 'off', spellcheck: false,
      oninput: (e) => setz((x) => { x.benutzer = e.target.value; }, 'kben') })),
    feld('Passwort (optional)', el('input', { type: 'password', value: cam.passwort, autocomplete: 'new-password',
      oninput: (e) => setz((x) => { x.passwort = e.target.value; }, 'kpw') }))));
  const zf = (wert, min, max, fn) => el('input', { type: 'number', min: String(min), max: String(max), step: '1', value: String(wert), style: { width: '100%' },
    onchange: (e) => setz((x) => fn(x, grenze(ganz(e.target.value, wert), min, max)), null, ['einst']) });
  c.append(el('div', { class: 'einst-reihe' },
    feld('Kachel alle (2–300 s)', zf(cam.intervall, 2, 300, (x, v) => { x.intervall = v; })),
    feld('Vollbild alle (1–30 s)', zf(cam.vollbild_intervall, 1, 30, (x, v) => { x.vollbild_intervall = v; }))));
  const idx = kameraIndex(k);
  c.append(el('div', { class: cam.url && idx < 0 ? 'feld-warnung' : 'einst-hinweis klein',
    text: !cam.url ? 'Ohne Adresse zeigt die Kachel nur das Kamerasymbol.'
      : idx < 0 ? 'Vorschaubild erst nach „Speichern & senden“ – das Bild kommt über den WebHook des Moduls.'
        : 'Vorschau holt das Bild über den WebHook, im eingestellten Intervall, solange es sichtbar ist. Antippen auf dem Display = Vollbild.' }));
}

/** Abschnitt „Spotify“ bzw. „Spotify-Favorit“ (schnittstelle-kacheln-4.md 9) */
function spotifyAbschnitt(c, k) {
  const fav = k.typ === 'spotify_fav';
  c.append(el('div', { class: 'einst-abschnitt', text: fav ? 'Spotify-Favorit' : 'Spotify' }));
  const sp = k.optionen.spotify || (fav ? spotifyFavStandard() : spotifyStandard());
  const setz = (fn, gruppe, extra = ['einst']) => kachelSetzen(k, () => {
    k.optionen.spotify = k.optionen.spotify || (fav ? spotifyFavStandard() : spotifyStandard());
    fn(k.optionen.spotify);
  }, gruppe, extra);
  const liste = bibliothek.spotify || [];
  const inst = liste.find((x) => x.id === sp.instanz) || null;
  const wahl = el('select', { onchange: (e) => setz((x) => { x.instanz = ganz(e.target.value, 0); }) },
    el('option', { value: '0', text: liste.length ? '– Spotify-Instanz wählen –' : '– keine Spotify-Instanz –', selected: !sp.instanz }),
    liste.map((x) => el('option', { value: String(x.id), text: `${x.name} (#${x.id})`, selected: x.id === sp.instanz })));
  if (sp.instanz > 0 && !inst) wahl.append(el('option', { value: String(sp.instanz), text: `#${sp.instanz} (fehlt)`, selected: true }));
  c.append(feld('Spotify-Instanz', wahl));
  if (!liste.length) c.append(el('div', { class: 'feld-warnung', text: SPOTIFY_HINWEIS }));
  else if (!inst) c.append(el('div', { class: 'feld-warnung', text: 'Ohne gültige Spotify-Instanz bleibt die Kachel leer (Warnung beim Speichern).' }));
  const symconFav = inst && Array.isArray(inst.favoriten) ? inst.favoriten : [];

  if (fav) {
    const fw = el('select', { onchange: (e) => {
      const f = symconFav[ganz(e.target.value, -1)];
      if (!f) return;
      aendern(() => {
        const x = k.optionen.spotify;
        const alt = x.name;
        x.uri = String(f.uri || '');
        x.name = String(f.name || '').slice(0, MAX_TEXT);
        if (!k.text || k.text === alt || k.text === 'Favorit') k.text = x.name;
      });
    } },
    el('option', { value: '-1', text: symconFav.length ? '– Favorit aus Symcon wählen –' : '– keine Favoriten in Symcon –',
      selected: !symconFav.some((f) => f.uri === sp.uri) }),
    symconFav.map((f, i) => el('option', { value: String(i), text: f.name || f.uri, selected: !!sp.uri && f.uri === sp.uri })));
    c.append(feld('Favorit', fw));
    c.append(el('div', { class: 'einst-reihe' },
      feld('Name', el('input', { type: 'text', value: sp.name || '', maxlength: String(MAX_TEXT), style: { width: '100%' },
        oninput: (e) => kachelSetzen(k, () => {
          const x = k.optionen.spotify;
          const alt = x.name;
          x.name = e.target.value.slice(0, MAX_TEXT);
          if (!k.text || k.text === alt) k.text = x.name;
        }, 'spname') })),
      feld('Spotify-URI', el('input', { type: 'text', value: sp.uri || '', spellcheck: false, autocomplete: 'off', placeholder: 'spotify:playlist:…', style: { width: '100%' },
        oninput: (e) => kachelSetzen(k, () => { k.optionen.spotify.uri = e.target.value.trim(); }, 'spuri') }))));
    if (!sp.uri) c.append(el('div', { class: 'feld-warnung', text: 'Favorit wählen oder Spotify-URI eintragen.' }));
    c.append(el('p', { class: 'einst-hinweis klein', text: 'Tippen spielt den Favoriten, läuft er schon, pausiert Tippen. Solange er spielt, ist die Kachel „aktiv“ (Symbol/Farbe aktiv).' }));
    return;
  }

  const zf = el('input', { type: 'number', min: '3', max: '60', step: '1', value: String(sp.intervall), style: { width: '100%' },
    onchange: (e) => setz((x) => { x.intervall = grenze(ganz(e.target.value, 5), 3, 60); }) });
  c.append(el('div', { class: 'einst-reihe' }, feld('Abfrage alle (3–60 s)', zf), el('div')));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Gilt während der Wiedergabe; bei Pause oder ohne aktives Gerät fragt Symcon alle 30 s ab.' }));
  c.append(el('div', { class: 'energie-optionen' }, el('label', { class: 'schalter-feld' },
    el('input', { type: 'checkbox', checked: sp.cover !== false, onchange: (e) => setz((x) => { x.cover = e.target.checked; }) }), 'Cover anzeigen')));
  const v = vorschauDaten(k);
  c.append(el('div', { class: v.beispiel && hatQuellen(k) ? 'feld-warnung' : 'einst-hinweis klein',
    text: !hatQuellen(k) ? 'Vorschau mit Beispieldaten (Titel, Interpret, graues Cover).'
      : v.beispiel ? 'Vorschau zeigt Beispieldaten' + (v.fehler ? ` (${v.fehler})` : '.')
        : 'Vorschau mit dem aktuellen Stand aus Spotify' + (sp.cover !== false && spotifyIndex(k) < 0 ? ' – Cover erst nach „Speichern & senden“.' : '.') }));
  const favs = Array.isArray(sp.favoriten) ? sp.favoriten : [];
  c.append(el('div', { class: 'rollen-titel', text: `Favoriten fürs Vollbild (${favs.length}/${MAX_SPOTIFY_FAV})` }));
  favs.forEach((f, i) => {
    c.append(el('div', { class: 'einst-reihe sp-fav' },
      el('input', { type: 'text', value: f.name, maxlength: String(MAX_TEXT), placeholder: 'Name',
        oninput: (e) => kachelSetzen(k, () => { k.optionen.spotify.favoriten[i].name = e.target.value.slice(0, MAX_TEXT); }, 'spfn' + i) }),
      el('input', { type: 'text', value: f.uri, placeholder: 'spotify:playlist:…', spellcheck: false, autocomplete: 'off',
        oninput: (e) => kachelSetzen(k, () => { k.optionen.spotify.favoriten[i].uri = e.target.value.trim(); }, 'spfu' + i) }),
      el('button', { class: 'knopf knopf-klein', text: '✕', title: 'Favorit entfernen',
        onclick: () => setz((x) => { x.favoriten.splice(i, 1); }) })));
  });
  c.append(el('div', { class: 'knopf-reihe' },
    el('button', { class: 'knopf knopf-klein', text: 'Favorit hinzufügen', disabled: favs.length >= MAX_SPOTIFY_FAV,
      onclick: () => setz((x) => { if (x.favoriten.length < MAX_SPOTIFY_FAV) x.favoriten.push({ uri: '', name: '' }); }) }),
    el('button', { class: 'knopf knopf-klein', text: 'Aus Symcon übernehmen', disabled: !symconFav.length,
      title: symconFav.length ? 'Favoriten aus dem Profil der Variable „Favorite“ der Spotify-Instanz übernehmen (höchstens 12)'
        : 'Die gewählte Spotify-Instanz hat keine Favoriten',
      onclick: () => setz((x) => {
        x.favoriten = symconFav.slice(0, MAX_SPOTIFY_FAV).map((f) => ({ uri: String(f.uri || ''), name: String(f.name || '').slice(0, MAX_TEXT) }));
      }) })));
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Leer = die Favoriten der Spotify-Instanz in Symcon (Profil der Variable „Favorite“). Gerätewahl und Favoriten öffnen sich auf dem Display im Vollbild (Antippen von Cover/Text).' }));
}

/** Einstellungsfeld „Kopfzeile“ (schnittstelle-kacheln-3.md 4.1) */
function renderKopfEinstellungen(c) {
  $('#einstTitel').textContent = 'Kopfzeile';
  const kopf = zustand.kopf;
  const setz = (fn) => { aendern(() => { fn(zustand.kopf); kopfTemp = ''; }, { teile: ['vorschau', 'einst', 'kopf'] }); werteHolen(); };
  const schalter = (feldname, text, aus) => el('label', { class: 'schalter-feld' + (aus ? ' aus' : '') },
    el('input', { type: 'checkbox', checked: !!kopf[feldname], disabled: !!aus, onchange: (e) => setz((x) => { x[feldname] = e.target.checked; }) }), text);
  c.append(el('p', { class: 'einst-hinweis klein', text: 'Gilt für alle Seiten dieses Displays.' }));
  c.append(el('div', { class: 'energie-optionen' }, schalter('zeigen', 'Kopfzeile zeigen')));
  if (!kopf.zeigen) {
    c.append(el('div', { class: 'feld-warnung', text: 'Ohne Kopfzeile beginnt das Raster oben (Rand 20 px). Die Einrichtung öffnet dann 3 s Halten am oberen Rand.' }));
  }
  const aus = !kopf.zeigen;
  c.append(el('div', { class: 'einst-abschnitt', text: 'Links' }));
  c.append(el('div', { class: 'energie-optionen' }, schalter('titel', 'Seitenname (mit Seitenzahl)', aus)));
  c.append(el('div', { class: 'einst-abschnitt', text: 'Rechts' }));
  c.append(feld('Temperatur (Variable, leer = aus)', variablenFeld(kopf.temperatur, (id) => setz((x) => { x.temperatur = id; }),
    (o) => o.vtyp === 1 || o.vtyp === 2, ['temperatur', 'außen', 'aussen'])));
  c.append(feld('Text/Wert rechts daneben (Variable, leer = aus)', variablenFeld(kopf.text, (id) => setz((x) => { x.text = id; }))));
  c.append(el('div', { class: 'energie-optionen' },
    schalter('wochentag', 'Wochentag (Mo, Di …)', aus),
    schalter('datum', 'Datum (TT.MM.)', aus),
    schalter('uhr', 'Uhrzeit (HH:MM)', aus),
    schalter('sekunden', 'mit Sekunden (HH:MM:SS)', aus || !kopf.uhr),
    schalter('wlan', 'WLAN-Symbol', aus)));
  c.append(el('div', { class: 'knopf-reihe' },
    el('button', { class: 'knopf', text: 'Fertig', onclick: () => { ui.kopfEinst = false; zeichne(['vorschau', 'einst']); } })));
}

function renderEinstellungen() {
  const c = $('#einstInhalt');
  const k = gewaehlt();
  const panel = $('#einstellungen');
  panel.classList.toggle('offen', !!k || ui.einstOffen);
  // Fokus und Rollposition möglichst erhalten
  const rolle = c.scrollTop;
  c.textContent = '';
  ablagen.clear();
  if (!k) {
    if (ui.kopfEinst) { renderKopfEinstellungen(c); c.scrollTop = rolle; return; }
    $('#einstTitel').textContent = 'Einstellungen';
    renderSeitenEinstellungen(c);
    return;
  }
  ui.einstOffen = false;
  const nr = zustand.kacheln.indexOf(k);
  $('#einstTitel').textContent = `Kachel ${nr + 1}`;
  const problem = kachelProblem(k, zustand.kacheln, zustand.seiten);

  if (problem) {
    const text = {
      seite: `Diese Kachel gehört zu Seite ${k.seite + 1}, die es nicht gibt.`,
      aussen: 'Diese Kachel liegt (teilweise) außerhalb des Rasters und wird auf dem Display nicht oder falsch angezeigt.',
      ueberlappt: 'Diese Kachel überlappt eine andere Kachel.',
    }[problem];
    c.append(el('div', { class: 'warnkasten' }, el('div', { text: text + ' Speichern ist so nicht möglich.' }),
      el('button', { class: 'knopf knopf-klein', text: 'In freies Feld verschieben', onclick: () => inFreiesFeld(k) })));
  }

  // Warnungen aus dem letzten Speichern zu dieser Kachel
  const eigene = warnungen.filter((w) => w.startsWith(`Kachel ${nr + 1}:`) || w.startsWith(`Kachel ${nr + 1} `) || w.startsWith(`Kachel ${nr + 1},`));
  if (eigene.length) c.append(el('div', { class: 'warnkasten gelb' }, eigene.map((w) => el('div', { text: w }))));

  // Typ
  c.append(feld('Typ', el('div', { class: 'typ-wahl' }, TYPEN.map(([id, name]) => el('button', {
    class: k.typ === id ? 'aktiv' : '', text: name,
    onclick: () => aendern(() => {
      const alt = k.typ;
      k.typ = id;
      typOptionen(k);
      typVariableUebertragen(k, alt);
    }),
  })))));
  const spezial = SPEZIAL.has(k.typ);
  const eigen = EIGEN.has(k.typ);
  const ohneVariable = spezial || eigen || k.typ === 'spotify_fav';

  // Beschriftung (Spotify-Kachel zeigt keine Überschrift)
  if (k.typ !== 'spotify') {
    const zaehler = el('div', { class: 'zaehler', text: `${k.text.length}/${MAX_TEXT}` });
    const zs = k.typ === 'seite' ? zustand.seiten[((k.optionen.seite || {}).ziel) || 0] : null;
    c.append(feld(spezial ? 'Überschrift' : 'Beschriftung', el('input', {
      type: 'text', value: k.text, maxlength: String(MAX_TEXT),
      placeholder: zs ? `leer = „${zs.name}“` : '',
      oninput: (e) => { zaehler.textContent = `${e.target.value.length}/${MAX_TEXT}`; kachelSetzen(k, () => { k.text = e.target.value.slice(0, MAX_TEXT); }, 'text'); },
    }), zaehler));
  }

  // Zeile 2
  if (!spezial && !eigen) {
    const z2 = k.optionen.zeile2 || '';
    const zaehler2 = el('div', { class: 'zaehler', text: `${z2.length}/${MAX_TEXT}` });
    c.append(feld('Zeile 2 (klein unter der Beschriftung)', el('input', {
      type: 'text', value: z2, maxlength: String(MAX_TEXT), placeholder: 'optional, z. B. Erdgeschoss',
      oninput: (e) => {
        zaehler2.textContent = `${e.target.value.length}/${MAX_TEXT}`;
        kachelSetzen(k, () => { k.optionen.zeile2 = e.target.value.slice(0, MAX_TEXT); }, 'zeile2');
      },
    }), zaehler2));
  }

  // Variable (bei energie/balken/kalender/spotify nicht nötig: Quellen in den Abschnitten unten)
  if (!ohneVariable) {
    const label = k.typ === 'taster' ? 'Variable (optional, für Symbol aktiv)'
      : k.typ === 'frei' ? 'Variable (optional, für Wert, Zustände, Trend)' : 'Variable';
    const variableSetzen = (id, o) => {
      aendern(() => {
        k.variable = id;
        if (o && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
        if (o && !k.symbol && o.symbol) k.symbol = String(o.symbol);
        if (o && k.typ === 'dimmer' && o.min != null && o.max != null) { k.min = zahl(o.min, k.min); k.max = zahl(o.max, k.max); }
      });
      werteHolen();
    };
    c.append(feld(label, ablageZiel(objektwahl(k.variable, 'variable', variableSetzen), (o) => {
      if (o.objekt !== 'variable') return meldung('Hier passen nur Variablen.', true);
      variableSetzen(o.id, o);
    })));
  }

  // Skript (Taster, frei)
  if (k.typ === 'taster' || k.typ === 'frei') {
    c.append(feld(k.typ === 'frei' ? 'Skript (optional, startet beim Tippen)' : 'Skript', objektwahl(k.skript, 'skript', (id, o) => aendern(() => {
      k.skript = id;
      if (o && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
    }))));
  }

  // Symbole und Farben
  if (spezial || k.typ === 'heizung') {
    c.append(el('div', { class: 'einst-reihe' },
      farbFeld('Hintergrund', k.farbe, FARBE_KACHEL, (v) => kachelSetzen(k, () => { k.farbe = v; }, 'farbe')),
      el('div')));
  } else if (eigen) {
    // Rollo / Gehe zu Seite: ein Symbol (leer = Standard), Hintergrund
    c.append(el('div', { class: 'einst-reihe' },
      symbolFeld(`Symbol (leer = ${k.typ === 'rollo' ? 'bars-staggered' : 'arrow-right'})`, k.symbol, (n) => aendern(() => { k.symbol = n; })),
      farbFeld('Hintergrund', k.farbe, FARBE_KACHEL, (v) => kachelSetzen(k, () => { k.farbe = v; }, 'farbe'))));
  } else {
    c.append(el('div', { class: 'einst-reihe' },
      symbolFeld('Symbol', k.symbol, (n) => aendern(() => { k.symbol = n; })),
      symbolFeld('Symbol aktiv', k.symbol_aktiv, (n) => aendern(() => { k.symbol_aktiv = n; }))));
    c.append(el('div', { class: 'einst-reihe' },
      farbFeld('Farbe', k.farbe, FARBE_KACHEL, (v) => kachelSetzen(k, () => { k.farbe = v; }, 'farbe')),
      farbFeld('Farbe aktiv', k.farbe_aktiv, FARBE_AKTIV, (v) => kachelSetzen(k, () => { k.farbe_aktiv = v; }, 'farbe_aktiv'))));
    if (k.typ !== 'schalter' && k.typ !== 'dimmer' && k.typ !== 'spotify_fav') {
      c.append(el('div', { class: 'zaehler', style: { textAlign: 'left' }, text: '„aktiv“ (Farbe) gilt nur bei Schalter und Dimmer.' }));
    }
  }

  // Min/Max
  if (k.typ === 'dimmer') {
    const mm = (name, f) => el('div', {}, el('label', { class: 'feld-label', text: name }), el('input', {
      type: 'number', value: String(k[f]), step: 'any', style: { width: '100%' },
      onchange: (e) => {
        const v = zahl(e.target.value, NaN);
        if (!Number.isFinite(v)) { e.target.value = String(k[f]); return; }
        kachelSetzen(k, () => { k[f] = v; }, null, ['einst']);
      },
    }));
    c.append(el('div', { class: 'einst-reihe' }, mm('Min', 'min'), mm('Max', 'max')));
    if (k.max <= k.min) c.append(el('div', { class: 'feld-fehler', text: 'Max muss größer als Min sein (Display nimmt sonst Min + 100).' }));
  }

  if (!ohneVariable) { zustaendeAbschnitt(c, k); trendAbschnitt(c, k); }
  if (k.typ === 'energie') energieAbschnitt(c, k);
  if (DIAGRAMM.has(k.typ)) diagrammAbschnitt(c, k);
  if (k.typ === 'kalender') kalenderAbschnitt(c, k);
  if (k.typ === 'wetter') wetterAbschnitt(c, k);
  if (k.typ === 'kamera') kameraAbschnitt(c, k);
  if (k.typ === 'spotify' || k.typ === 'spotify_fav') spotifyAbschnitt(c, k);
  if (k.typ === 'werte') werteAbschnitt(c, k);
  if (k.typ === 'rollo') rolloAbschnitt(c, k);
  if (k.typ === 'heizung') heizungAbschnitt(c, k);
  if (k.typ === 'seite') seiteAbschnitt(c, k);

  // Position und Größe
  c.append(el('div', { class: 'einst-abschnitt', text: 'Position und Größe' }));
  const mind = zuKlein(k);
  if (mind) {
    c.append(el('div', { class: 'warnkasten gelb', text: `${TYPEN.find(([t]) => t === k.typ)[1]} braucht mindestens ${mind.b} × ${mind.h} Felder – kleiner wird die Darstellung abgeschnitten (Speichern bleibt möglich).` }));
  }
  const s = zustand.seiten[k.seite];
  const seiteWahl = el('select', {}, zustand.seiten.map((sd, i) => el('option', {
    value: String(i), text: `${i + 1}: ${sd.name}`, selected: i === k.seite })));
  if (!s) seiteWahl.prepend(el('option', { value: String(k.seite), text: `${k.seite + 1}: (fehlt)`, selected: true }));
  const fehler = el('div', { class: 'feld-fehler' });
  const zf = (name, wert, min, max) => el('input', { type: 'number', value: String(wert), min: String(min), max: String(max), step: '1', 'data-name': name });
  const sp = s ? s.spalten : 8, ze = s ? s.zeilen : 8;
  const eX = zf('x', k.x + 1, 1, sp), eY = zf('y', k.y + 1, 1, ze), eB = zf('b', k.b, 1, sp), eH = zf('h', k.h, 1, ze);
  const uebernehmen = () => {
    const ns = Number(seiteWahl.value);
    const sd = zustand.seiten[ns];
    const r = { x: ganz(eX.value, 1) - 1, y: ganz(eY.value, 1) - 1, b: ganz(eB.value, 1), h: ganz(eH.value, 1) };
    [eX, eY, eB, eH].forEach((x) => x.classList.remove('fehlerhaft'));
    if (!sd) { fehler.textContent = 'Seite gibt es nicht.'; return; }
    if (ns !== k.seite && r.x === k.x && r.y === k.y && !istFrei(zustand.kacheln, ns, sd.spalten, sd.zeilen, { ...r }, k._uid)) {
      // Seitenwechsel: erstes freies Feld auf der neuen Seite
      const p = erstesFreiesFeld(zustand.kacheln, ns, sd.spalten, sd.zeilen, Math.min(r.b, sd.spalten), Math.min(r.h, sd.zeilen), k._uid)
        || erstesFreiesFeld(zustand.kacheln, ns, sd.spalten, sd.zeilen, 1, 1, k._uid);
      if (!p) { fehler.textContent = `Seite ${ns + 1} ist voll.`; seiteWahl.value = String(k.seite); return; }
      const nb = p ? Math.min(r.b, sd.spalten) : 1;
      const passt = istFrei(zustand.kacheln, ns, sd.spalten, sd.zeilen, { ...p, b: nb, h: Math.min(r.h, sd.zeilen) }, k._uid);
      aendern(() => Object.assign(k, { seite: ns, ...p, b: passt ? nb : 1, h: passt ? Math.min(r.h, sd.zeilen) : 1 }));
      return;
    }
    if (!istFrei(zustand.kacheln, ns, sd.spalten, sd.zeilen, r, k._uid)) {
      fehler.textContent = innerhalb(r, sd.spalten, sd.zeilen) ? 'Dort liegt schon eine Kachel.' : `Außerhalb des Rasters (${sd.spalten} × ${sd.zeilen}).`;
      [eX, eY, eB, eH].forEach((x) => x.classList.add('fehlerhaft'));
      return;
    }
    aendern(() => Object.assign(k, { seite: ns, ...r }));
  };
  [seiteWahl, eX, eY, eB, eH].forEach((x) => x.addEventListener('change', uebernehmen));
  c.append(feld('Seite', seiteWahl));
  c.append(el('div', { class: 'zahl-gitter', style: { marginTop: '8px' } },
    el('label', { text: 'Spalte' }), el('label', { text: 'Zeile' }), el('label', { text: 'Breite' }), el('label', { text: 'Höhe' }),
    eX, eY, eB, eH));
  c.append(fehler);

  c.append(el('div', { class: 'knopf-reihe' },
    el('button', { class: 'knopf', text: 'Duplizieren', title: 'Strg+D', onclick: kachelDuplizieren }),
    el('button', { class: 'knopf knopf-gefahr', text: 'Löschen', title: 'Entf', onclick: kachelLoeschen })));
  c.scrollTop = rolle;
}

function renderSeitenEinstellungen(c) {
  c.append(el('p', { class: 'einst-hinweis', text: 'Kachel anklicken, um sie zu bearbeiten. Kacheln ziehen zum Verschieben, an den Griffen ziehen zum Ändern der Größe. Neue Kacheln aus der Bibliothek oder der Spalte „Freie Kacheln“ (links) auf eine Seite ziehen oder anklicken.' }));
  if (warnungen.length) {
    c.append(el('div', { class: 'warnkasten gelb' },
      el('div', { class: 'warn-titel', text: `Warnungen beim letzten Speichern (${warnungen.length})` }),
      warnungen.slice(0, 30).map((w) => el('div', { text: '• ' + w })),
      warnungen.length > 30 ? el('div', { text: `… und ${warnungen.length - 30} weitere` }) : null));
  }
  const i = ui.seite;
  const s = zustand.seiten[i];
  if (!s) return;
  if (ui.leer && ui.leer.seite === i) {
    c.append(el('div', { class: 'warnkasten', style: { borderColor: 'var(--akzent)', color: 'var(--text)', background: 'var(--akzent-hell)' },
      text: `Leeres Feld Spalte ${ui.leer.x + 1}, Zeile ${ui.leer.y + 1} gewählt – einen Eintrag in der Bibliothek anklicken, um ihn hier einzufügen.` }));
  }
  c.append(el('div', { class: 'einst-abschnitt', text: `Seite ${i + 1}` }));
  c.append(feld('Name', el('input', { type: 'text', value: s.name, maxlength: '47',
    oninput: (e) => aendern(() => { s.name = e.target.value; }, { gruppe: 'seitenname' + i, teile: ['vorschau', 'kopf'] }),
    onchange: () => renderSeiten() })));
  c.append(el('div', { class: 'einst-reihe' },
    feld('Spalten', rasterAuswahl(s.spalten, (n) => rasterAendern(i, n, s.zeilen))),
    feld('Zeilen', rasterAuswahl(s.zeilen, (n) => rasterAendern(i, s.spalten, n)))));
  c.append(el('div', { class: 'knopf-reihe', style: { marginTop: '8px' } },
    el('button', { class: 'knopf', text: 'Kopfzeile bearbeiten …', title: 'Oder auf die Kopfzeile einer Seite klicken', onclick: () => kopfEinstOeffnen(i) })));
  const n = kachelnAuf(i).length;
  c.append(el('p', { class: 'einst-hinweis', text: `${n} Kachel(n), ${s.spalten * s.zeilen} Felder. Insgesamt ${zustand.seiten.length} Seite(n), ${zustand.kacheln.length} von höchstens ${MAX_KACHELN} Kacheln.` }));
  c.append(el('div', { class: 'knopf-reihe' },
    el('button', { class: 'knopf', text: '← Nach links', disabled: i === 0, onclick: () => seiteVerschieben(i, -1) }),
    el('button', { class: 'knopf', text: 'Nach rechts →', disabled: i === zustand.seiten.length - 1, onclick: () => seiteVerschieben(i, 1) })));
  c.append(el('div', { class: 'knopf-reihe', style: { marginTop: '8px' } },
    el('button', { class: 'knopf knopf-gefahr', text: 'Seite löschen', disabled: zustand.seiten.length <= 1, onclick: () => seiteLoeschen(i) })));
}

// ================================================================ Symbol-Dialog
let symbolListe = null;   // [{name, cp, such}]
let symbolRueckruf = null;
let symbolAktuell = '';

function symbolIndex() {
  if (symbolListe) return symbolListe;
  const alias = new Map();
  for (const [n, cp] of Object.entries(symbole.namen || {})) {
    if (!alias.has(cp)) alias.set(cp, []);
    alias.get(cp).push(n);
  }
  symbolListe = (symbole.liste || []).filter((n) => hat(symbole.namen, n)).map((n) => {
    const cp = symbole.namen[n];
    return { name: n, cp, such: (alias.get(cp) || [n]).join(' ') };
  });
  return symbolListe;
}

function symbolDialogOeffnen(aktuell, onwahl) {
  symbolRueckruf = onwahl;
  symbolAktuell = aktuell || '';
  const d = $('#symbolDialog');
  d.hidden = false;
  const s = $('#symbolSuche');
  s.value = '';
  symbolRaster();
  s.focus();
}
function symbolDialogSchliessen() {
  $('#symbolDialog').hidden = true;
  symbolRueckruf = null;
}
function symbolWaehlen(name) {
  const f = symbolRueckruf;
  symbolDialogSchliessen();
  if (f) f(name);
}

function symbolRaster() {
  const q = $('#symbolSuche').value.trim().toLowerCase().replace(/^fa-/, '');
  const alle = symbolIndex();
  const treffer = q ? alle.filter((s) => s.such.includes(q)) : alle;
  // exakte und Anfangstreffer zuerst
  if (q) treffer.sort((a, b) => (a.name === q ? -2 : a.name.startsWith(q) ? -1 : 0) - (b.name === q ? -2 : b.name.startsWith(q) ? -1 : 0));
  const max = 600;
  const r = $('#symbolRaster');
  r.textContent = '';
  const aktCp = symbolCode(symbolAktuell);
  r.append(el('button', { class: !symbolAktuell ? 'aktiv' : '', title: 'kein Symbol', onclick: () => symbolWaehlen('') },
    el('span', { class: 'sr-glyphe', text: '∅', style: { fontFamily: 'var(--schrift)' } }), el('span', { class: 'sr-name', text: 'kein Symbol' })));
  for (const s of treffer.slice(0, max)) {
    r.append(el('button', { class: aktCp && s.cp === aktCp ? 'aktiv' : '', title: s.such, onclick: () => symbolWaehlen(s.name) },
      el('span', { class: 'sr-glyphe', text: glyphe(s.cp) }), el('span', { class: 'sr-name', text: s.name })));
  }
  $('#symbolInfo').textContent = !alle.length
    ? 'Keine Symbolliste geladen (symbole.json fehlt).'
    : treffer.length > max ? `${treffer.length} Treffer, die ersten ${max} angezeigt – Suche verfeinern.` : `${treffer.length} Symbol(e)`;
}

// ================================================================ Firmware-Dialog (schnittstelle-firmware-update.md 4.5, 5)
const FW_INTERVALL = 3000;
const FW_MODELL = { lcd4b: '4 Zoll', lcd5: '5 Zoll', lcd7: '7 Zoll', lcd8: '8 Zoll', lcd10: '10,1 Zoll' };
let fwDaten = null;       // letzte Antwort von api=firmware
let fwTimer = 0;
let fwLaedt = false;
let fwUpload = null;      // laufender XMLHttpRequest
const fwBelegt = new Set();   // Display-IDs mit gerade gesendetem Auftrag

const fwOffen = () => !$('#firmwareDialog').hidden;
const fwModellText = (m) => (m ? `${m}${FW_MODELL[m] ? ' (' + FW_MODELL[m] + ')' : ''}` : '–');
function fwGroesse(b) {
  const n = zahl(b, 0);
  return n >= 1048576 ? dez(n / 1048576, 2) + ' MB' : dez(n / 1024, 0) + ' KB';
}

function firmwareDialogOeffnen() {
  $('#firmwareDialog').hidden = false;
  if (!fwDaten) $('#fwFuss').textContent = 'Wird geladen …';
  firmwareHolen();
  clearInterval(fwTimer);
  fwTimer = setInterval(firmwareHolen, FW_INTERVALL);
  $('#fwWaehlen').focus();
}
function firmwareDialogSchliessen() {
  $('#firmwareDialog').hidden = true;
  clearInterval(fwTimer);
  fwTimer = 0;
}

async function firmwareHolen() {
  if (fwLaedt || !fwOffen()) return;
  fwLaedt = true;
  try {
    const d = await holeJson('?api=firmware');
    fwDaten = {
      ordner: String(d.ordner == null ? '' : d.ordner),
      dateien: (Array.isArray(d.dateien) ? d.dateien : []).filter(istObjekt),
      displays: (Array.isArray(d.displays) ? d.displays : []).filter(istObjekt),
    };
    firmwareRender();
    $('#fwFuss').textContent = `Stand ${new Date().toLocaleTimeString('de-DE')} · wird alle ${FW_INTERVALL / 1000} s aktualisiert`;
  } catch (e) {
    $('#fwFuss').textContent = 'Firmware-Daten konnten nicht geladen werden: ' + e.message;
  } finally {
    fwLaedt = false;
  }
}

/** Datei (Firmware im Ordner) zum Modell eines Displays */
function fwDateiZu(modell) {
  return fwDaten ? fwDaten.dateien.find((f) => String(f.modell) === String(modell)) : null;
}

function firmwareRender() {
  if (!fwDaten) return;
  const { dateien, displays, ordner } = fwDaten;
  // Dateien
  const df = $('#fwDateien');
  df.replaceChildren(dateien.length
    ? el('table', { class: 'fw-tabelle' },
      el('thead', {}, el('tr', {}, el('th', { text: 'Modell' }), el('th', { text: 'Datei' }), el('th', { text: 'Version' }),
        el('th', { text: 'Datum' }), el('th', { class: 'fw-zahl', text: 'Größe' }))),
      el('tbody', {}, dateien.map((f) => el('tr', {},
        el('td', { text: fwModellText(f.modell) }),
        el('td', { text: String(f.datei || '') }),
        el('td', {}, el('span', { class: 'fw-version', text: String(f.version || '–') })),
        el('td', { text: [f.datum, f.zeit].filter(Boolean).join(' ') || '–' }),
        el('td', { class: 'fw-zahl', text: fwGroesse(f.groesse) })))))
    : el('div', { class: 'fw-leer', text: 'Noch keine Firmware im Ordner. Eine .bin aus dem Build (z. B. build/wanddisplay.bin) hochladen.' }));
  $('#fwOrdner').textContent = ordner ? 'Ordner: ' + ordner : '';
  // Displays
  let offen = 0;
  const zeilen = displays.map((d) => {
    const datei = fwDateiZu(d.modell);
    const online = d.online !== false;
    const zust = String(d.zustand || '');
    const laeuft = zust === 'angefordert' || zust === 'start' || zust === 'laedt' || fwBelegt.has(d.id);
    const neu = !!(datei && datei.version && datei.version !== d.version);
    if (neu && online && !laeuft) offen++;
    const prozent = grenze(ganz(d.prozent, 0), 0, 100);
    const zustand = el('div', { class: 'fw-zustand' + (zust === 'fehler' ? ' fehler' : zust === 'fertig' ? ' fertig' : '') },
      el('span', { text: (online ? (String(d.text || '') || '–') : 'offline' + (d.text ? ' · ' + d.text : ''))
        + (zust === 'laedt' ? ` (${prozent} %)` : '') }),
      zust === 'laedt' || zust === 'start' || zust === 'angefordert'
        ? el('div', { class: 'fw-balken', title: prozent + ' %' }, el('div', { class: 'fw-balken-fuell', style: { width: prozent + '%' } }))
        : null);
    let titel = '';
    if (!online) titel = 'Display offline';
    else if (!datei) titel = `Keine Firmware für ${d.modell || 'dieses Modell'} im Ordner`;
    else if (laeuft) titel = 'Update läuft';
    const knopf = el('button', {
      class: 'knopf knopf-klein' + (neu ? ' knopf-primaer' : ''),
      text: neu || !datei ? 'Aktualisieren' : 'Erneut',
      title: titel || (neu ? `Auf ${datei.version} aktualisieren` : `Version ${datei.version} erneut installieren`),
      disabled: !online || !datei || laeuft,
      onclick: () => firmwareStarten({ id: d.id, erzwingen: !neu }, d),
    });
    return el('tr', { class: online ? '' : 'fw-offline' },
      el('td', { text: String(d.name || ('#' + d.id)) }),
      el('td', { text: fwModellText(d.modell) }),
      el('td', {}, el('span', { class: 'fw-version', text: String(d.version || '–') })),
      el('td', {}, el('span', { class: 'fw-version' + (neu ? ' neu' : ''), text: datei ? String(datei.version || '–') : 'keine Datei' })),
      el('td', {}, zustand),
      el('td', { class: 'fw-aktion' }, knopf));
  });
  $('#fwDisplays').replaceChildren(displays.length
    ? el('table', { class: 'fw-tabelle' },
      el('thead', {}, el('tr', {}, el('th', { text: 'Name' }), el('th', { text: 'Modell' }), el('th', { text: 'Installiert' }),
        el('th', { text: 'Verfügbar' }), el('th', { text: 'Zustand' }), el('th', {}))),
      el('tbody', {}, zeilen))
    : el('div', { class: 'fw-leer', text: 'Keine Display-Instanzen gefunden.' }));
  const alle = $('#fwAlle');
  alle.disabled = !offen;
  alle.title = offen ? `${offen} Display(s) mit anderer Version nacheinander aktualisieren` : 'Alle Displays sind aktuell (oder offline)';
}

async function firmwareStarten(auftrag, d) {
  if (d) fwBelegt.add(d.id);
  firmwareRender();
  try {
    const r = await holeJson('?api=firmware_starten', {
      method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(auftrag),
    });
    meldung(String(r.text || (r.ok ? 'Update gestartet' : 'Update nicht gestartet')), r.ok ? false : 'warnung');
  } catch (e) {
    meldung('Update konnte nicht gestartet werden: ' + e.message, true);
  } finally {
    if (d) fwBelegt.delete(d.id);
    await firmwareHolen();
    firmwareRender();
  }
}

function firmwareHochladen(datei) {
  if (!datei || fwUpload) return;
  const box = $('#fwUpload');
  const balken = $('#fwUploadBalken');
  const proz = $('#fwUploadProzent');
  const fertig = (text, fehler) => {
    fwUpload = null;
    $('#fwWaehlen').disabled = false;
    box.classList.toggle('fehler', !!fehler);
    proz.textContent = text;
    if (!fehler) balken.style.width = '100%';
  };
  if (!/\.bin$/i.test(datei.name)) {
    box.hidden = false;
    $('#fwUploadName').textContent = datei.name;
    balken.style.width = '0';
    fertig('Nur .bin-Dateien', true);
    return;
  }
  box.hidden = false;
  box.classList.remove('fehler');
  $('#fwUploadName').textContent = `${datei.name} (${fwGroesse(datei.size)})`;
  proz.textContent = '0 %';
  balken.style.width = '0';
  $('#fwWaehlen').disabled = true;
  const x = new XMLHttpRequest();
  fwUpload = x;
  x.open('POST', API + '?api=firmware_hochladen');
  x.setRequestHeader('Content-Type', 'application/octet-stream');
  x.upload.onprogress = (e) => {
    if (!e.lengthComputable) return;
    const p = Math.round((e.loaded / e.total) * 100);
    balken.style.width = p + '%';
    proz.textContent = p < 100 ? p + ' %' : 'wird geprüft …';
  };
  x.onload = () => {
    let d = null;
    try { d = JSON.parse(x.responseText); } catch (_) { /* kein JSON */ }
    if (x.status >= 200 && x.status < 300 && d && d.ok) {
      fertig(`Gespeichert: ${d.datei} · ${fwModellText(d.modell)} · Version ${d.version}`, false);
      meldung(`Firmware ${d.version} für ${d.modell} gespeichert.`);
      firmwareHolen();
    } else {
      const f = (d && (d.fehler || d.error || d.text)) || `HTTP ${x.status} ${x.statusText}`;
      fertig('Fehler: ' + f, true);
      meldung('Hochladen fehlgeschlagen: ' + f, true);
    }
  };
  x.onerror = () => { fertig('Fehler: Verbindung abgebrochen', true); meldung('Hochladen fehlgeschlagen: Verbindung abgebrochen', true); };
  x.send(datei);
}

function firmwareEreignisse() {
  $('#btnFirmware').addEventListener('click', firmwareDialogOeffnen);
  $('#firmwareZu').addEventListener('click', firmwareDialogSchliessen);
  $('#firmwareDialog').addEventListener('pointerdown', (e) => { if (e.target.id === 'firmwareDialog') firmwareDialogSchliessen(); });
  $('#fwWaehlen').addEventListener('click', () => $('#fwDatei').click());
  $('#fwDatei').addEventListener('change', (e) => {
    const f = e.target.files && e.target.files[0];
    e.target.value = '';
    firmwareHochladen(f);
  });
  $('#fwAlle').addEventListener('click', () => firmwareStarten({ alle: true }, null));
}

// ================================================================ API
async function holeJson(query, opt) {
  const r = await fetch(API + query, { cache: 'no-store', credentials: 'same-origin', ...opt });
  const text = await r.text();
  let d = null;
  try { d = text ? JSON.parse(text) : null; } catch (_) { /* kein JSON */ }
  if (!r.ok) {
    const f = (d && (d.fehler || d.error)) || `HTTP ${r.status} ${r.statusText}`;
    throw new Error(f);
  }
  if (d === null) throw new Error('Ungültige Antwort (kein JSON)');
  return d;
}

async function speichern() {
  if (!geladen || speichertGerade) return;
  const probleme = zustand.kacheln.filter((k) => kachelProblem(k, zustand.kacheln, zustand.seiten));
  if (probleme.length) {
    waehle(probleme[0]._uid);
    meldung(`${probleme.length} Kachel(n) liegen außerhalb des Rasters, überlappen oder haben keine Seite. Bitte zuerst korrigieren.`, true);
    return;
  }
  const json = layoutJson();
  speichertGerade = true;
  fehlerText = '';
  renderKopf();
  try {
    const d = await holeJson('?api=speichern', {
      method: 'POST', headers: { 'Content-Type': 'application/json' }, body: json,
    });
    if (!d.ok) throw new Error(d.fehler || 'Speichern fehlgeschlagen');
    gespeichert = json;
    gespeicherteKacheln = JSON.parse(json).kacheln;
    renderVorschauen();     // Kamerakacheln: Bild jetzt über den WebHook abrufbar
    warnungen = Array.isArray(d.warnungen) ? d.warnungen.map(String) : [];
    if (warnungen.length) {
      meldung(`Gespeichert und gesendet – ${warnungen.length} Warnung(en): ${warnungen.slice(0, 2).join(' · ')}${warnungen.length > 2 ? ' …' : ''}`, 'warnung');
    } else {
      meldung('Gespeichert und an das Display gesendet.');
    }
    renderEinstellungen();
  } catch (e) {
    fehlerText = 'Fehler: ' + e.message;
    meldung('Speichern fehlgeschlagen: ' + e.message, true);
  } finally {
    speichertGerade = false;
    renderKopf();
  }
}

let werteLaeuft = false;
async function werteHolen() {
  if (werteLaeuft || !geladen) return;
  const kopf = zustand.kopf || {};
  const ids = Array.from(new Set([
    ...zustand.kacheln.map((k) => k.variable),
    ...zustand.kacheln.flatMap((k) => ((k.optionen && k.optionen.diagramm && k.optionen.diagramm.reihen) || []).map((r) => r.variable)),
    ...zustand.kacheln.flatMap((k) => ((k.optionen && k.optionen.werte && k.optionen.werte.reihen) || []).map((r) => r.variable)),
    ...zustand.kacheln.flatMap(eigeneIds),
    kopf.temperatur, kopf.text,
  ].filter((v) => v > 0)));
  if (!ids.length) return;
  werteLaeuft = true;
  try {
    const d = await holeJson('?api=werte&ids=' + ids.join(','));
    const neu = (d && d.werte) || {};
    let geaendert = false;
    for (const [id, w] of Object.entries(neu)) {
      if (JSON.stringify(werte[id]) !== JSON.stringify(w)) { werte[id] = w; geaendert = true; }
    }
    if (geaendert && !zug) { renderVorschauen(); renderBibliothek(); }
  } catch (_) {
    /* Werte sind nur Kosmetik – Fehler still ignorieren */
  } finally {
    werteLaeuft = false;
  }
}

async function laden() {
  const [lay, bib, sym] = await Promise.allSettled([
    holeJson('?api=laden'), holeJson('?api=bibliothek'), holeJson('?datei=symbole.json'),
  ]);
  if (sym.status === 'fulfilled' && sym.value) {
    symbole = { namen: sym.value.namen || {}, klassisch: sym.value.klassisch || {}, liste: sym.value.liste || [] };
    symbolListe = null;
  }
  if (bib.status === 'fulfilled' && bib.value) {
    const bv = bib.value;
    bibliothek = {
      raeume: Array.isArray(bv.raeume) ? bv.raeume : [],
      kategorien: (Array.isArray(bv.kategorien) ? bv.kategorien : []).filter((x) => x && Number(x.id) > 0)
        .map((x) => ({ id: Number(x.id), name: String(x.name == null ? '' : x.name), pfad: String(x.pfad || x.name || ''), eltern: ganz(x.eltern, 0) }))
        .sort((a, b) => a.pfad.localeCompare(b.pfad, 'de')),
      kalender: (Array.isArray(bv.kalender) ? bv.kalender : []).filter((x) => x && Number(x.id) > 0)
        .map((x) => ({ id: Number(x.id), name: String(x.name == null ? '' : x.name) })),
      // Instanzen des Moduls „Wetter (Open-Meteo)“ (schnittstelle-kacheln-6.md 3)
      wetter: (Array.isArray(bv.wetter) ? bv.wetter : []).filter((x) => x && Number(x.id) > 0)
        .map((x) => ({ id: Number(x.id), name: String(x.name == null ? '' : x.name) })),
      // Spotify-Instanzen mit Favoriten aus dem Profil (kacheln-4 2, 9)
      spotify: (Array.isArray(bv.spotify) ? bv.spotify : []).filter((x) => x && Number(x.id) > 0)
        .map((x) => ({ id: Number(x.id), name: String(x.name == null ? '' : x.name),
          favoriten: (Array.isArray(x.favoriten) ? x.favoriten : []).filter(istObjekt)
            .map((f) => ({ uri: String(f.uri == null ? '' : f.uri), name: String(f.name == null ? '' : f.name) })).filter((f) => f.uri) })),
      objekte: (Array.isArray(bib.value.objekte) ? bib.value.objekte : [])
        .filter((o) => o && Number(o.id) > 0)
        .map((o) => ({ ...o, id: Number(o.id), name: o.name == null ? '' : String(o.name), pfad: o.pfad == null ? '' : String(o.pfad),
          raum: o.raum == null ? '' : String(o.raum), objekt: o.objekt === 'skript' ? 'skript' : 'variable' }))
        .sort((a, b) => a.name.localeCompare(b.name, 'de') || a.pfad.localeCompare(b.pfad, 'de')),
    };
    bibIndex = new Map(bibliothek.objekte.map((o) => [o.id, o]));
    katIndex = new Map(bibliothek.kategorien.map((x) => [x.id, x]));
    for (const o of bibliothek.objekte) {
      if (o.objekt === 'variable') werte[o.id] = { wert: o.wert, an: !!o.an, zahl: o.zahl };
    }
  } else if (bib.status === 'rejected') {
    meldung('Bibliothek konnte nicht geladen werden: ' + bib.reason.message, true);
  }
  if (lay.status === 'rejected') {
    fehlerText = 'Layout konnte nicht geladen werden: ' + lay.reason.message;
    renderKopf();
    $('#seiten').replaceChildren(el('div', { class: 'einst-hinweis', style: { padding: '24px' } },
      el('div', { text: fehlerText }),
      el('button', { class: 'knopf', text: 'Erneut versuchen', style: { marginTop: '12px' }, onclick: () => location.reload() })));
    return;
  }
  const d = lay.value || {};
  displaySetzen(d.display, d.ausrichtung);
  instanz = { id: 0, name: '', topic: '', ...(d.instanz || {}) };
  // kopf: ab „Kacheln 3“ Einstellungen (temperatur = Variablen-ID); älteres Modul: {"temperatur": "21,5 °C"}
  const kopfRoh = istObjekt(d.kopf) ? d.kopf : {};
  const altText = typeof kopfRoh.temperatur === 'string' && !/^\d+$/.test(kopfRoh.temperatur.trim());
  kopfTemp = altText ? kopfRoh.temperatur : '';
  zustand.kopf = kopfNormal(altText ? { ...kopfRoh, temperatur: 0 } : kopfRoh);
  zustand.seiten = (Array.isArray(d.seiten) ? d.seiten : []).slice(0, MAX_SEITEN).map(seiteNormal);
  if (!zustand.seiten.length) zustand.seiten.push({ name: 'Start', spalten: 2, zeilen: 3 });
  zustand.kacheln = (Array.isArray(d.kacheln) ? d.kacheln : []).map(kachelNormal);
  if (instanz.name) document.title = `${instanz.name} – Wanddisplay-Editor`;
  gespeichert = layoutJson();
  // Kamera: Bildabruf nur für Kacheln, die so auf dem Server stehen (umgewandelte Balken zählen nicht als Änderung)
  gespeicherteKacheln = JSON.parse(gespeichert).kacheln;
  geladen = true;
  fehlerText = '';
  renderVorlagen();
  zeichne('alles');
  const probleme = zustand.kacheln.filter((k) => kachelProblem(k, zustand.kacheln, zustand.seiten)).length;
  if (probleme) meldung(`${probleme} Kachel(n) liegen außerhalb des Rasters, überlappen oder haben keine Seite (rot markiert).`, true);
  werteHolen();
}

// ================================================================ Ereignisse und Start
function tastatur(e) {
  if (!$('#symbolDialog').hidden) {
    if (e.key === 'Escape') symbolDialogSchliessen();
    return;
  }
  if (fwOffen()) {
    if (e.key === 'Escape') firmwareDialogSchliessen();
    return;
  }
  const t = e.target;
  const imFeld = t && t.closest && (t.closest('input, select, textarea') || t.isContentEditable);
  const strg = e.ctrlKey || e.metaKey;
  const taste = e.key.toLowerCase();
  if (strg && taste === 's') { e.preventDefault(); speichern(); return; }
  if (imFeld) return;
  if (zug) { if (e.key === 'Escape') zugEnde(e, true); return; }
  if (strg && taste === 'z') { e.preventDefault(); if (e.shiftKey) wiederholen(); else rueckgaengig(); return; }
  if (strg && taste === 'y') { e.preventDefault(); wiederholen(); return; }
  if (strg && taste === 'd') { e.preventDefault(); kachelDuplizieren(); return; }
  if (strg || e.altKey) return;
  const pfeile = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] };
  if (pfeile[e.key] && gewaehlt()) { e.preventDefault(); kachelPfeil(...pfeile[e.key]); return; }
  if ((e.key === 'Delete' || e.key === 'Backspace') && gewaehlt()) { e.preventDefault(); kachelLoeschen(); return; }
  if (e.key === 'Escape') {
    menueSchliessen();
    if (ui.auswahl || ui.leer || ui.einstOffen || ui.kopfEinst) {
      ui.auswahl = null; ui.leer = null; ui.einstOffen = false; ui.kopfEinst = false;
      zeichne(['vorschau', 'einst']);
    }
    return;
  }
  if (e.key === '/') { e.preventDefault(); bibSucheStarten(''); return; }
  if (e.key.length === 1 && e.key !== ' ' && t && t.tagName !== 'BUTTON') { e.preventDefault(); bibSucheStarten(e.key); }
}

function ereignisse() {
  $('#btnRueck').addEventListener('click', rueckgaengig);
  $('#btnVor').addEventListener('click', wiederholen);
  $('#btnZoomMinus').addEventListener('click', () => zoomSchritt(-1));
  $('#btnZoomPlus').addEventListener('click', () => zoomSchritt(1));
  $('#zoomWert').addEventListener('click', () => zoomSetzen(ZOOM_STANDARD));
  $('#btnSpeichern').addEventListener('click', speichern);
  $('#btnEinstZu').addEventListener('click', () => { ui.auswahl = null; ui.einstOffen = false; ui.kopfEinst = false; zeichne(['vorschau', 'einst']); });
  $('#symbolZu').addEventListener('click', symbolDialogSchliessen);
  $('#symbolDialog').addEventListener('pointerdown', (e) => { if (e.target.id === 'symbolDialog') symbolDialogSchliessen(); });
  $('#symbolSuche').addEventListener('input', symbolRaster);
  $('#symbolSuche').addEventListener('keydown', (e) => {
    if (e.key === 'Enter') { const b = $('#symbolRaster button:nth-child(2)'); if (b) b.click(); }
  });
  seitenEreignisse();
  bibEreignisse();
  firmwareEreignisse();

  document.addEventListener('pointermove', (e) => {
    if (!zug || e.pointerId !== zug.id) return;
    if (!zug.aktiv) {
      if (zug.art === 'bibhoehe' || Math.hypot(e.clientX - zug.sx, e.clientY - zug.sy) > SCHWELLE) zugBeginnen(e);
      return;
    }
    zugBewegen(e);
  });
  document.addEventListener('pointerup', (e) => { if (zug && e.pointerId === zug.id) zugEnde(e, false); });
  document.addEventListener('pointercancel', (e) => { if (zug && e.pointerId === zug.id) zugEnde(e, true); });
  document.addEventListener('pointerdown', (e) => { if (offenesMenue && !offenesMenue.contains(e.target)) menueSchliessen(); }, true);
  document.addEventListener('keydown', tastatur);
  $('#seitenBereich').addEventListener('scroll', menueSchliessen);
  $('#seitenBereich').addEventListener('wheel', (e) => {
    if (e.ctrlKey) { e.preventDefault(); zoomSchritt(e.deltaY < 0 ? 1 : -1); }
  }, { passive: false });

  window.addEventListener('beforeunload', (e) => {
    if (ungespeichert()) { e.preventDefault(); e.returnValue = ''; }
  });
  $('#btnVorlagenKlappe').addEventListener('click', () => {
    ui.vorlagenZu = !ui.vorlagenZu;
    localStorage.setItem('p4editor.vorlagenzu', ui.vorlagenZu ? '1' : '0');
    renderVorlagen();
  });
  // Uhrzeit in den Kopfzeilen (jede Sekunde, damit auch HH:MM:SS stimmt) und Kamerabilder im Intervall
  setInterval(() => {
    const t = kopfZeitText(zustand.kopf || KOPF_STANDARD);
    $$('.dv-zeit').forEach((x) => { if (x.textContent !== t) x.textContent = t; });
    kamerasAktualisieren();
  }, 1000);
  setInterval(werteHolen, WERTE_INTERVALL);
  // Trend (5 min) und Vorschau-Pakete (60 s) veralten – beim Neuzeichnen werden sie neu geholt
  setInterval(() => { if (geladen && !zug) renderVorschauen(); }, VORSCHAU_ALTER);
}

function schriftenGeladen() {
  if (!document.fonts || !document.fonts.load) return;
  Promise.all([
    document.fonts.load('28px P4Text', 'Aä'),
    document.fonts.load('28px P4Symbol', ''),
  ]).catch(() => null).then(() => {
    messCache.clear();
    renderVorlagen();
    if (geladen && !zug) zeichne(['seiten', 'bib']);
  });
}

ereignisse();
renderKopf();
renderVorlagen();
renderBibliothek();
schriftenGeladen();
laden();

})();
