/* Wanddisplay-Editor (ESP32-P4, Auflösung je nach Displaytyp und Ausrichtung, z. B. 720 × 1280, 720 × 720, 1280 × 800) – reines JavaScript, keine Bibliotheken.
   Gliederung: Konstanten · Hilfen · Geometrie (rein) · Symbole/Schrift · Zustand/Verlauf ·
   Vorschau · Seiten · Drag-and-drop · Bibliothek · Einstellungen · Symbol-Dialog · API · Start */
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
];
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

let meldungTimer = 0;
function meldung(text, fehler = false) {
  const m = $('#meldung');
  m.textContent = text;
  m.classList.toggle('fehler', fehler);
  m.hidden = false;
  clearTimeout(meldungTimer);
  meldungTimer = setTimeout(() => { m.hidden = true; }, fehler ? 6000 : 3000);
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

/** Rastermaße einer Seite in Display-Pixeln (wie ui.c: Innenabstand 20, Kopfzeile, 12 px, Lücke 16/8) */
function rasterGeometrie(sp, ze) {
  const luecke = (sp > 5 || ze > 5) ? 8 : 16;
  const x0 = 20, y0 = 20 + KOPF_H + 12;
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
let zustand = { seiten: [], kacheln: [] };      // Layout (rückgängig machbar)
let instanz = { id: 0, name: '', topic: '' };
let kopfTemp = '';
let bibliothek = { raeume: [], objekte: [] };
let bibIndex = new Map();                        // id → Bibliotheksobjekt
let werte = {};                                  // Variablen-ID → {wert, an, zahl}
let gespeichert = '';                            // JSON des zuletzt gespeicherten Layouts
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
  einstOffen: false,     // schmale Bildschirme: Einstellungen ohne Auswahl offen
};

function neueKachel() {
  return {
    _uid: neueUid(), seite: 0, x: 0, y: 0, b: 1, h: 1, typ: 'schalter',
    text: '', variable: 0, skript: 0, symbol: '', symbol_aktiv: '',
    farbe: -1, farbe_aktiv: -1, min: 0, max: 100,
  };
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
  return k;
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
    kacheln: zustand.kacheln.map(({ _uid, ...k }) => k),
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
  if (uid) ui.leer = null;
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
const uhrzeit = () => new Date().toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });

function wertFuer(k) {
  return k.variable > 0 && hat(werte, k.variable) ? werte[k.variable] : null;
}

/** Eine Kachel wie auf dem Display (Größe in Display-Pixeln) */
function kachelElement(k, breite, hoehe, f, wert) {
  const an = !!(wert && wert.an);
  const aktiv = an && (k.typ === 'schalter' || k.typ === 'dimmer');
  const bg = aktiv ? (k.farbe_aktiv >= 0 ? k.farbe_aktiv : FARBE_AKTIV) : (k.farbe >= 0 ? k.farbe : FARBE_KACHEL);
  const e = el('div', { class: 'dv-kachel', style: {
    width: breite + 'px', height: hoehe + 'px', background: hex(bg), color: textFarbe(bg),
  } });
  const sym = symbolCode(k.symbol), symAn = symbolCode(k.symbol_aktiv);
  const cp = (an && symAn) ? symAn : (sym || symAn);
  const hatWert = k.typ !== 'taster';
  if (k.text) {
    const px = textGroesse(k.text, breite - 16, hoehe - 16, f, !!cp, hatWert);
    e.append(el('div', { class: 'dv-text', text: k.text, style: { fontSize: px + 'px' } }));
  }
  if (cp) e.append(el('div', { class: 'dv-sym', text: glyphe(cp), style: { fontSize: f.sym + 'px' } }));
  if (hatWert) {
    const t = wert && wert.wert != null && wert.wert !== '' ? String(wert.wert) : '--';
    e.append(el('div', { class: 'dv-wert', text: t, style: { fontSize: f.wert + 'px' } }));
  }
  return e;
}

function kopfElement(i) {
  const s = zustand.seiten[i];
  const n = zustand.seiten.length;
  const titel = n > 1 ? `${s.name}  ${i + 1}/${n}` : s.name;
  const info = el('div', { class: 'dv-kopf-info' });
  const tc = symbolCode('temperature-half') || 0xf2c9;
  if (kopfTemp) info.append(el('span', { text: glyphe(tc) + ' ' + kopfTemp }));
  info.append(el('span', { class: 'dv-zeit', text: uhrzeit() }));
  info.append(el('span', { class: 'dv-sym', text: glyphe(0xf1eb) }));
  return el('div', { class: 'dv-kopf' }, el('div', { class: 'dv-kopf-titel', text: titel }), info);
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
    }
    ui.seite = j;
  });
}

function seiteLoeschen(i) {
  if (zustand.seiten.length <= 1) return meldung('Die letzte Seite kann nicht gelöscht werden.', true);
  const n = kachelnAuf(i).length;
  if (n && !confirm(`Seite ${i + 1} „${zustand.seiten[i].name}“ mit ${n} Kachel(n) löschen?`)) return;
  aendern(() => {
    zustand.kacheln = zustand.kacheln.filter((k) => k.seite !== i);
    for (const k of zustand.kacheln) if (k.seite > i) k.seite--;
    zustand.seiten.splice(i, 1);
    if (!gewaehlt()) ui.auswahl = null;
    ui.seite = Math.min(ui.seite, zustand.seiten.length - 1);
    ui.leer = null;
  });
}

let offenesMenue = null;
function menueSchliessen() { if (offenesMenue) { offenesMenue.remove(); offenesMenue = null; } }
function seitenMenue(i, knopf) {
  menueSchliessen();
  const n = zustand.seiten.length;
  const punkt = (text, fn, aus) => el('button', { text, disabled: !!aus, onclick: () => { menueSchliessen(); fn(); } });
  const m = el('div', { class: 'menue' },
    punkt('Seiteneinstellungen', () => { ui.seite = i; ui.auswahl = null; ui.einstOffen = true; zeichne(['vorschau', 'einst']); }),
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
    const neu = { ...rest, _uid: neueUid(), seite: s, x: p.x, y: p.y, b, h };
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
  switch (art) {
    case 'licht': case 'schalter': k.typ = 'schalter'; break;
    case 'dimmer': case 'rollo': k.typ = 'dimmer'; minmax(); break;
    case 'heizung': k.typ = o.aktion ? 'dimmer' : 'anzeige'; if (o.aktion) minmax(); break;
    case 'skript': k.typ = 'taster'; break;
    default: k.typ = 'anzeige';
  }
  if (art === 'skript') { k.skript = ganz(o.id, 0); k.variable = 0; } else k.variable = ganz(o.id, 0);
  return k;
}

/** Bibliotheksobjekt hinzufügen: ziel {seite,x,y} oder gewähltes leeres Feld oder erstes freies Feld */
function bibHinzufuegen(o, ziel) {
  if (zustand.kacheln.length >= MAX_KACHELN) return meldung(`Höchstens ${MAX_KACHELN} Kacheln.`, true);
  let p = ziel;
  if (!p && ui.leer) {
    const s = zustand.seiten[ui.leer.seite];
    if (s && istFrei(zustand.kacheln, ui.leer.seite, s.spalten, s.zeilen, { ...ui.leer, b: 1, h: 1 })) p = ui.leer;
  }
  if (!p) {
    const s = zustand.seiten[ui.seite];
    if (!s) return;
    const f = erstesFreiesFeld(zustand.kacheln, ui.seite, s.spalten, s.zeilen, 1, 1);
    if (!f) return meldung(`Seite ${ui.seite + 1} „${s.name}“ ist voll. Andere Seite wählen oder Raster vergrößern.`, true);
    p = { seite: ui.seite, ...f };
  }
  aendern(() => {
    const k = vorbelegung(o);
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
    zug.kachel = vorbelegung(zug.obj);
    // Größe relativ zum Standardzoom (bei Standardzoom gleich groß wie beim 5-Zoll-Display: 520/1280)
    const groesse = Math.round(BIB_VORSCHAU * Math.max(ui.zoom / ZOOM_STANDARD * 520 / 1280, 0.3));
    const kl = bibKachelBild(zug.obj, BIB_VORSCHAU);
    kl.style.position = 'relative';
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
  const u = seiteUnter(e.clientX, e.clientY);
  if (!u) { zug.ziel = null; zielEntfernen(); return; }
  const s = zustand.seiten[u.seite];
  const g = rasterGeometrie(s.spalten, s.zeilen);
  const c = zelleBei(g, u.px, u.py);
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

  if (!z.aktiv) {            // Klick
    if (abbruch) return;
    if (z.art === 'kachel') waehle(z.kachel._uid);
    else if (z.art === 'bib') bibHinzufuegen(z.obj);
    else if (z.art === 'groesse') waehle(z.kachel._uid);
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
    bibHinzufuegen(z.obj, { seite: t.seite, x: t.x, y: t.y });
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
    const leer = e.target.closest('.dv-leer');
    if (leer && rahmen) {
      const s = Number(rahmen.dataset.seite);
      ui.leer = { seite: s, x: Number(leer.dataset.x), y: Number(leer.dataset.y) };
      ui.auswahl = null;
      ui.seite = s;
      zeichne(['vorschau', 'einst']);
      if (e.pointerType === 'mouse') setTimeout(() => $('#bibSuche').focus(), 0);
      return;
    }
    const karte = e.target.closest('.seite-karte');
    if (karte && (rahmen || e.target === karte)) {
      ui.seite = Number(karte.dataset.seite);
      ui.auswahl = null; ui.leer = null;
      zeichne(['vorschau', 'einst']);
    }
  });
}

// ================================================================ Bibliothek
function platziertZaehlen() {
  const m = new Map();
  for (const k of zustand.kacheln) {
    for (const id of [k.variable, k.skript]) if (id > 0) m.set(id, (m.get(id) || 0) + 1);
  }
  return m;
}

/** Bibliotheksobjekt als Display-Kachel (1×1-Optik) in BIB_VORSCHAU Display-Pixeln */
function bibKachelBild(o, groesse) {
  const k = vorbelegung(o);
  const w = hat(werte, o.id) ? werte[o.id] : { wert: o.wert, an: o.an };
  const e = kachelElement(k, groesse, groesse, schriftenFuer(3, 3), k.variable > 0 ? w : null);
  e.style.left = '0'; e.style.top = '0';
  return e;
}

function bibGefiltert() {
  const such = ui.bibSuche.trim().toLowerCase();
  const platziert = platziertZaehlen();
  const basis = bibliothek.objekte.filter((o) => {
    if (ui.bibRaum && o.raum !== ui.bibRaum) return false;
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
  // Räume
  const raum = $('#bibRaum');
  const raeume = Array.from(new Set([...(bibliothek.raeume || []), ...bibliothek.objekte.map((o) => o.raum).filter(Boolean)]))
    .sort((a, b) => a.localeCompare(b, 'de'));
  raum.textContent = '';
  raum.append(el('option', { value: '', text: 'Alle Räume' }));
  for (const r of raeume) raum.append(el('option', { value: r, text: r, selected: r === ui.bibRaum }));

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

/** Suchfeld mit Vorschlägen aus der Bibliothek (objektArt: 'variable' | 'skript') */
function objektwahl(aktuell, objektArt, onwahl) {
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
    treffer = bibliothek.objekte.filter((o) => o.objekt === objektArt &&
      (!q || q.split(/\s+/).every((w) => `${o.name}\n${o.pfad}\n${o.id}`.toLowerCase().includes(w)))).slice(0, 60);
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

function symbolFeld(label, wert, onwahl) {
  const cp = symbolCode(wert);
  const unbekannt = wert && !cp;
  return feld(label,
    el('button', { class: 'knopf symbol-knopf', onclick: () => symbolDialogOeffnen(wert, onwahl) },
      el('span', { class: 'symbol-glyphe', text: glyphe(cp) }),
      el('span', { class: 'og-name', text: wert ? wert : 'kein Symbol' }),
      wert ? el('span', { class: 'knopf-flach', text: '×', title: 'Entfernen',
        onclick: (e) => { e.stopPropagation(); onwahl(''); } }) : null),
    unbekannt ? el('div', { class: 'feld-fehler', text: 'Unbekanntes Symbol – wird nicht angezeigt.' }) : null);
}

function farbFeld(label, wert, standard, onwert) {
  const farbe = el('input', { type: 'color', value: hex(wert >= 0 ? wert : standard), disabled: wert < 0 });
  const std = el('input', { type: 'checkbox', checked: wert < 0 });
  farbe.addEventListener('input', () => onwert(vonHex(farbe.value)));
  std.addEventListener('change', () => {
    farbe.disabled = std.checked;
    onwert(std.checked ? -1 : vonHex(farbe.value));
  });
  return feld(label, el('div', { class: 'farb-feld' }, farbe, el('label', { class: 'schalter-feld' }, std, 'Standard')));
}

function renderEinstellungen() {
  const c = $('#einstInhalt');
  const k = gewaehlt();
  const panel = $('#einstellungen');
  panel.classList.toggle('offen', !!k || ui.einstOffen);
  // Fokus und Rollposition möglichst erhalten
  const rolle = c.scrollTop;
  c.textContent = '';
  if (!k) {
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

  // Typ
  c.append(feld('Typ', el('div', { class: 'typ-wahl' }, TYPEN.map(([id, name]) => el('button', {
    class: k.typ === id ? 'aktiv' : '', text: name,
    onclick: () => aendern(() => { k.typ = id; }),
  })))));

  // Beschriftung
  const zaehler = el('div', { class: 'zaehler', text: `${k.text.length}/${MAX_TEXT}` });
  c.append(feld('Beschriftung', el('input', {
    type: 'text', value: k.text, maxlength: String(MAX_TEXT),
    oninput: (e) => { zaehler.textContent = `${e.target.value.length}/${MAX_TEXT}`; kachelSetzen(k, () => { k.text = e.target.value.slice(0, MAX_TEXT); }, 'text'); },
  }), zaehler));

  // Variable
  c.append(feld(k.typ === 'taster' ? 'Variable (optional, für Symbol aktiv)' : 'Variable', objektwahl(k.variable, 'variable', (id, o) => {
    aendern(() => {
      k.variable = id;
      if (o && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
      if (o && !k.symbol && o.symbol) k.symbol = String(o.symbol);
      if (o && k.typ === 'dimmer' && o.min != null && o.max != null) { k.min = zahl(o.min, k.min); k.max = zahl(o.max, k.max); }
    });
    werteHolen();
  })));

  // Skript (nur Taster)
  if (k.typ === 'taster') {
    c.append(feld('Skript', objektwahl(k.skript, 'skript', (id, o) => aendern(() => {
      k.skript = id;
      if (o && !k.text) k.text = String(o.name || '').slice(0, MAX_TEXT);
    }))));
  }

  // Symbole
  c.append(el('div', { class: 'einst-reihe' },
    symbolFeld('Symbol', k.symbol, (n) => aendern(() => { k.symbol = n; })),
    symbolFeld('Symbol aktiv', k.symbol_aktiv, (n) => aendern(() => { k.symbol_aktiv = n; }))));

  // Farben
  c.append(el('div', { class: 'einst-reihe' },
    farbFeld('Farbe', k.farbe, FARBE_KACHEL, (v) => kachelSetzen(k, () => { k.farbe = v; }, 'farbe')),
    farbFeld('Farbe aktiv', k.farbe_aktiv, FARBE_AKTIV, (v) => kachelSetzen(k, () => { k.farbe_aktiv = v; }, 'farbe_aktiv'))));
  if (k.typ !== 'schalter' && k.typ !== 'dimmer') {
    c.append(el('div', { class: 'zaehler', style: { textAlign: 'left' }, text: '„aktiv“ (Farbe) gilt nur bei Schalter und Dimmer.' }));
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

  // Position und Größe
  c.append(el('div', { class: 'einst-abschnitt', text: 'Position und Größe' }));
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
  c.append(el('p', { class: 'einst-hinweis', text: 'Kachel anklicken, um sie zu bearbeiten. Kacheln ziehen zum Verschieben, an den Griffen ziehen zum Ändern der Größe. Neue Kacheln aus der Bibliothek auf eine Seite ziehen oder anklicken.' }));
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
    meldung('Gespeichert und an das Display gesendet.');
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
  const ids = Array.from(new Set(zustand.kacheln.map((k) => k.variable).filter((v) => v > 0)));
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
    bibliothek = {
      raeume: Array.isArray(bib.value.raeume) ? bib.value.raeume : [],
      objekte: (Array.isArray(bib.value.objekte) ? bib.value.objekte : [])
        .filter((o) => o && Number(o.id) > 0)
        .map((o) => ({ ...o, id: Number(o.id), name: o.name == null ? '' : String(o.name), pfad: o.pfad == null ? '' : String(o.pfad),
          raum: o.raum == null ? '' : String(o.raum), objekt: o.objekt === 'skript' ? 'skript' : 'variable' }))
        .sort((a, b) => a.name.localeCompare(b.name, 'de') || a.pfad.localeCompare(b.pfad, 'de')),
    };
    bibIndex = new Map(bibliothek.objekte.map((o) => [o.id, o]));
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
  kopfTemp = d.kopf && d.kopf.temperatur ? String(d.kopf.temperatur) : '';
  zustand.seiten = (Array.isArray(d.seiten) ? d.seiten : []).slice(0, MAX_SEITEN).map(seiteNormal);
  if (!zustand.seiten.length) zustand.seiten.push({ name: 'Start', spalten: 2, zeilen: 3 });
  zustand.kacheln = (Array.isArray(d.kacheln) ? d.kacheln : []).map(kachelNormal);
  if (instanz.name) document.title = `${instanz.name} – Wanddisplay-Editor`;
  gespeichert = layoutJson();
  geladen = true;
  fehlerText = '';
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
    if (ui.auswahl || ui.leer || ui.einstOffen) { ui.auswahl = null; ui.leer = null; ui.einstOffen = false; zeichne(['vorschau', 'einst']); }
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
  $('#btnEinstZu').addEventListener('click', () => { ui.auswahl = null; ui.einstOffen = false; zeichne(['vorschau', 'einst']); });
  $('#symbolZu').addEventListener('click', symbolDialogSchliessen);
  $('#symbolDialog').addEventListener('pointerdown', (e) => { if (e.target.id === 'symbolDialog') symbolDialogSchliessen(); });
  $('#symbolSuche').addEventListener('input', symbolRaster);
  $('#symbolSuche').addEventListener('keydown', (e) => {
    if (e.key === 'Enter') { const b = $('#symbolRaster button:nth-child(2)'); if (b) b.click(); }
  });
  seitenEreignisse();
  bibEreignisse();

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
  // Uhrzeit in den Kopfzeilen
  setInterval(() => { const t = uhrzeit(); $$('.dv-zeit').forEach((x) => { x.textContent = t; }); }, 15000);
  setInterval(werteHolen, WERTE_INTERVALL);
}

function schriftenGeladen() {
  if (!document.fonts || !document.fonts.load) return;
  Promise.all([
    document.fonts.load('28px P4Text', 'Aä'),
    document.fonts.load('28px P4Symbol', ''),
  ]).catch(() => null).then(() => {
    messCache.clear();
    if (geladen && !zug) zeichne(['seiten', 'bib']);
  });
}

ereignisse();
renderKopf();
renderBibliothek();
schriftenGeladen();
laden();

})();
