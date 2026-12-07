// =====================================================================
//  Wanddisplay als Ersatz für einen Doppelschalter (2 UP-Dosen senkrecht)
//  Waveshare ESP32-P4-WIFI6-Touch-LCD-5  +  HLK-LD2410C Radar
//
//  Teile:
//   grundplatte - wird auf beide Dosen geschraubt (Langlöcher ±verstell mm),
//                 oben 2 Haken, unten 2 Laschen mit Schraubloch
//   gehaeuse    - Frontgehäuse, Display vorne bündig, Radar oben; wird oben
//                 eingehakt und unten mit 2 kleinen Schrauben von unten
//                 an den Laschen der Grundplatte befestigt.
//                 Innen 4 Laschen, an denen die Display-Platine angeschraubt wird.
//
//  Koordinaten: x = Breite, y = Höhe (unten = 0), z = von der Wand nach vorne
//  Alle Maße in mm.  Druck: PETG oder ASA, 0.2 mm Schicht, 4 Perimeter.
// =====================================================================

/* [Ansicht] */
teil = "explosion"; // [explosion, montiert, schnitt, gehaeuse, grundplatte, druckplatte]

/* [Gehäuse] */
B         = 80;     // Außenbreite
H         = 151;    // Außenhöhe
wand      = 2.2;    // Seitenwand
eck_r     = 3;      // Eckenradius außen
haut      = 3.5;    // Stärke der Frontplatte
fase      = 0.6;    // Fase an der Vorderkante

/* [Display: Waveshare ESP32-P4-WIFI6-Touch-LCD-5] */
glas_b    = 70.7;   // Deckglas Breite (Zeichnung Waveshare)
glas_h    = 126.9;  // Deckglas Höhe
glas_r    = 1.0;    // Eckenradius der Glastasche
glas_dicke = 1.6;   // NACHMESSEN! Dicke Deckglas (Tasche = Glas + Klebeband)
klebeband = 0.3;    // VHB/Displayklebeband
glas_spiel = 0.2;   // Spalt rund ums Glas
auflage   = 1.5;    // Breite der Glasauflage (Steg hinter dem Glas)
rand_unten = 3;     // Glasunterkante bis Gehäuseunterkante
pcb_b     = 64.5;   // Platine Breite
pcb_h     = 118.5;  // Platine Länge (bündig mit der USB-Kante des Glases)
display_bautiefe = 13.5; // NACHMESSEN! Glasfront bis hinterstes Bauteil (Stiftleiste gekürzt)
pcb_tiefe = 8.5;    // NACHMESSEN! Glasfront bis Rückseite der Platine (Auflage der Laschen)

/* [Radar HLK-LD2410C] */
radar_b   = 22;
radar_h   = 16;
radar_d   = 3.6;    // Modul ohne Stiftleiste
radar_spiel = 0.3;
radar_fenster = 1.2; // Kunststoff vor dem Radar (1-2 mm)

/* [Unterputzdosen] */
dosen_abstand = 71;     // Mittenabstand der Dosen (DIN 49073)
schrauben_abstand = 60; // Lochkreis der Geräteschrauben
verstell  = 3;          // Langlöcher: Verstellweg ±
schraube_d = 3.4;       // Bohrung für Geräteschraube 3,2 mm
senk_d    = 6.6;        // Senkung (Kopf liegt bündig, dahinter sitzt das Display)
senk_t    = 1.7;

/* [Grundplatte] */
platte_d  = 3;      // Dicke
platte_spiel = 0.4; // Luft zur Gehäusewand
kabel_d   = 44;     // Kabeldurchbruch je Dose
luft      = 1;      // Platte bis Display-Rückseite

/* [Haken oben] */
haken_x   = [15, 65];  // Mitte der Haken
haken_b   = 10;     // Breite
haken_steg = 3;     // Stärke des Stegs (in y)
haken_hoehe = 9.5;  // Oberkante der Hakenspitze über der Wand
haken_spitze = 2;   // Stärke der Spitze (in z)
haken_ueber = 2.5;  // Spitze ragt so weit über den Steg (= Einhängeweg)
riegel_h  = 3.5;    // Riegel im Gehäuse (in y)
riegel_spiel = 0.3;

/* [Laschen unten (Gehäuse festschrauben)] */
lasche_x  = [B/2];  // eine Lasche in der Mitte
lasche_b  = 10;
lasche_l  = 4;      // Tiefe in y (davor liegt das untere Langloch der Dose)
lasche_z  = 8;      // Höhe über der Wand (darüber liegt die Display-Platine)
lasche_loch_z = 5;  // Höhe der Schraube über der Wand
lasche_loch = 2.3;  // Kernloch für Blechschraube 2,9 mm
gehaeuse_loch = 3.2;
gehaeuse_senk = 6.0;

/* [Display-Befestigung] */
dl_rand_kurz = 3.25;  // Lochmitte ab kurzer Platinenkante (Zeichnung)
dl_rand_lang = 3.75;  // Lochmitte ab langer Platinenkante (Zeichnung)
dl_schraube = 2.7;    // Loch in der Display-Platine (nur Ansicht)
dl_loch   = 7.5;      // Loch in den Laschen
dl_d      = 2.5;      // Stärke der Laschen
dl_auge   = 0.8;      // Auflagering um das Loch (Abstand zu SMD-Bauteilen)
dl_auge_d = dl_loch + 3; // Außendurchmesser des Auflagerings
dl_b      = 14;       // Laschenbreite (in y)
dl_versatz = 0.5;     // alle 4 Laschen in y nach oben verschoben
dl_innen  = 6.5;      // Lasche reicht so weit über die Lochmitte nach innen (in x)

$fn = 48;
eps = 0.01;

// ---------------- abgeleitete Größen ----------------
T     = platte_d + luft + display_bautiefe;  // Gesamttiefe ab Wand
gx    = (B - glas_b) / 2;          // Glas links
gy    = rand_unten;                // Glas unten
tasche = glas_dicke + klebeband;   // Tiefe Glastasche
dose_y = [H/2 - dosen_abstand/2, H/2 + dosen_abstand/2];
radar_y = (gy + glas_h + H) / 2;
px0   = wand + platte_spiel;       // Grundplatte links
py0   = wand + 0.1;                // Grundplatte unten (Laschen liegen an der Bodenwand an)
py1   = H - wand - riegel_h - riegel_spiel;  // Grundplatte oben = Oberkante Hakensteg
pcb_z = T - pcb_tiefe;             // Rückseite der Display-Platine
dl_x  = [B/2 - pcb_b/2 + dl_rand_lang, B/2 + pcb_b/2 - dl_rand_lang];
dl_y  = [gy + dl_rand_kurz, gy + pcb_h - dl_rand_kurz] + [1, 1] * dl_versatz;
riegel_z0 = platte_d + 0.4;
riegel_z1 = haken_hoehe - haken_spitze - 0.4;

echo(str("Gehäusetiefe ab Wand: ", T, " mm"));
echo(str("Display-Laschen z: ", pcb_z - dl_auge - dl_d, " .. ", pcb_z, " mm"));
assert(lasche_z < pcb_z - 0.5, "Lasche der Grundplatte stößt an die Display-Platine");
assert(abs(lasche_x[0] - dl_x[0]) > lasche_b/2 + dl_innen + 0.5, "Lasche der Grundplatte stößt an die Display-Laschen");
assert(py0 + lasche_l < dose_y[0] - schrauben_abstand/2 - senk_d/2, "Lasche der Grundplatte liegt über dem unteren Langloch");

// ---------------- Hilfsmodule ----------------
module rr(b, h, r) { offset(r) offset(-r) square([b, h]); }
module rr_c(b, h, r) { translate([-b/2, -h/2]) rr(b, h, r); }

// Langloch (2D) von p1 nach p2
module langloch(p1, p2, d) { hull() { translate(p1) circle(d = d); translate(p2) circle(d = d); } }

// ---------------- Grundplatte ----------------
module grundplatte() {
    difference() {
        union() {
            translate([px0, py0, 0]) cube([B - 2*px0, py1 - py0, platte_d]);
            // Haken oben: Steg nach vorne, Spitze nach oben
            for (hx = haken_x) {
                translate([hx - haken_b/2, py1 - haken_steg, 0])
                    cube([haken_b, haken_steg, haken_hoehe]);
                translate([hx - haken_b/2, py1 - haken_steg, haken_hoehe - haken_spitze])
                    cube([haken_b, haken_steg + haken_ueber, haken_spitze]);
            }
            // Laschen unten
            for (lx = lasche_x)
                translate([lx - lasche_b/2, py0, 0]) cube([lasche_b, lasche_l, lasche_z]);
        }
        // Kabeldurchbrüche
        for (yc = dose_y) translate([B/2, yc, -1]) cylinder(d = kabel_d, h = platte_d + 2);
        // Langlöcher mit Senkung: links/rechts senkrecht, oben/unten waagerecht
        for (yc = dose_y) {
            for (p = [[B/2 - schrauben_abstand/2, yc, 0], [B/2 + schrauben_abstand/2, yc, 0],
                      [B/2, yc - schrauben_abstand/2, 1], [B/2, yc + schrauben_abstand/2, 1]]) {
                v = p[2] == 0 ? [0, verstell] : [verstell, 0];
                translate([p[0], p[1], -1]) linear_extrude(platte_d + 2) langloch(-v, v, schraube_d);
                translate([p[0], p[1], platte_d - senk_t]) hull() for (s = [-1, 1])
                    translate(s * [v[0], v[1], 0]) cylinder(d1 = schraube_d, d2 = senk_d, h = senk_t + eps);
            }
        }
        // Kernlöcher in den Laschen (Schraube kommt von unten)
        for (lx = lasche_x)
            translate([lx, py0 - 1, lasche_loch_z]) rotate([-90, 0, 0]) cylinder(d = lasche_loch, h = lasche_l + 2);
        // Markierung "oben"
        translate([B/2, py1 - 6, platte_d - 0.6]) linear_extrude(1) polygon([[-3, -2], [3, -2], [0, 2]]);
    }
}

// ---------------- Frontgehäuse ----------------
module koerper(tiefe) {
    hull() {
        linear_extrude(tiefe - fase) rr(B, H, eck_r);
        translate([fase, fase, 0]) linear_extrude(tiefe) rr(B - 2*fase, H - 2*fase, eck_r - fase);
    }
}

module radar_dom() {
    wd = 1.2;
    z0 = T - radar_fenster - radar_d;
    translate([B/2, radar_y, z0])
        linear_extrude(T - haut - z0 + eps)
            rr_c(radar_b + 2*radar_spiel + 2*wd, radar_h + 2*radar_spiel + 2*wd, 1);
}

// Laschen innen, an denen die Display-Platine angeschraubt wird
module display_laschen() {
    z1 = pcb_z - dl_auge;
    for (x = dl_x, y = dl_y) {
        links = x < B/2;
        x0 = links ? wand - eps : x - dl_innen;
        x1 = links ? x + dl_innen : B - wand + eps;
        y0 = max(wand - eps, y - dl_b/2);
        difference() {
            union() {
                translate([x0, y0, z1 - dl_d]) cube([x1 - x0, y + dl_b/2 - y0, dl_d]);
                // Auflageauge, damit die Lasche nur am Loch aufliegt
                translate([x, y, z1 - eps]) cylinder(d = dl_auge_d, h = dl_auge + eps);
            }
            translate([x, y, z1 - dl_d - 1]) cylinder(d = dl_loch, h = dl_d + dl_auge + 2);
        }
    }
}

// Riegel oben, die hinter die Haken der Grundplatte greifen
module riegel() {
    for (hx = haken_x)
        translate([hx - haken_b/2 - 2, py1 + riegel_spiel, riegel_z0])
            cube([haken_b + 4, H - wand - py1 - riegel_spiel + eps, riegel_z1 - riegel_z0]);
}

module gehaeuse() {
    difference() {
        union() {
            difference() {
                koerper(T);
                translate([wand, wand, -1]) cube([B - 2*wand, H - 2*wand, T - haut + 1]);
            }
            radar_dom();
            display_laschen();
            riegel();
        }
        // Glastasche (Display vorne bündig)
        translate([gx - glas_spiel, gy - glas_spiel, T - tasche])
            linear_extrude(tasche + 1) rr(glas_b + 2*glas_spiel, glas_h + 2*glas_spiel, glas_r);
        // Durchbruch hinter dem Glas (Auflage bleibt stehen)
        translate([0, 0, T - haut - 1]) linear_extrude(haut + 1 - tasche + eps) union() {
            translate([gx + auflage, gy + auflage]) square([glas_b - 2*auflage, glas_h - 2*auflage]);
            // an der USB-Kante ist die Platine bündig mit dem Glas -> dort keine Auflage
            translate([B/2 - pcb_b/2 - 0.5, gy - 0.3]) square([pcb_b + 1, 10]);
        }
        // Radartasche (von hinten eingesetzt, vorne bleibt das Fenster)
        translate([B/2, radar_y, -1])
            linear_extrude(T - radar_fenster + 1)
                rr_c(radar_b + 2*radar_spiel, radar_h + 2*radar_spiel, 0.5);
        // Schraublöcher unten (mit Senkung außen)
        for (lx = lasche_x) translate([lx, 0, lasche_loch_z]) rotate([-90, 0, 0]) {
            translate([0, 0, -1]) cylinder(d = gehaeuse_loch, h = wand + 2);
            translate([0, 0, -eps]) cylinder(d1 = gehaeuse_senk, d2 = gehaeuse_loch, h = (gehaeuse_senk - gehaeuse_loch) / 2);
        }
    }
}

// ---------------- Dummy-Bauteile (nur Ansicht) ----------------
module display_dummy() {
    color("#111") translate([gx, gy, T - tasche + klebeband]) cube([glas_b, glas_h, glas_dicke]);
    // LCD-Modul und Platine (Platinenrückseite bei pcb_z)
    color("#333") translate([gx + 2, gy + 2, pcb_z + 1.6]) cube([glas_b - 4, glas_h - 4, T - tasche - pcb_z - 1.6]);
    color("#1f4fa0") difference() {
        translate([B/2 - pcb_b/2, gy, pcb_z]) cube([pcb_b, pcb_h, 1.6]);
        for (x = dl_x, y = dl_y) translate([x, y, pcb_z - 1]) cylinder(d = dl_schraube, h = 4);
    }
    // Bauteile auf der Rückseite (Stiftleiste, USB-C), nicht in den Ecken
    color("#1f4fa0", 0.7) translate([B/2 - pcb_b/2 + 9, gy + 12, T - display_bautiefe])
        cube([pcb_b - 18, pcb_h - 24, pcb_z - (T - display_bautiefe)]);
    // Schrauben M2,5 von hinten
    color("#888") for (x = dl_x, y = dl_y) translate([x, y, pcb_z - dl_auge - dl_d - 1.7]) {
        cylinder(d = 4.5, h = 1.7);
        cylinder(d = 2.4, h = 1.7 + dl_d + dl_auge + 1.6 + 2);
    }
}
module radar_dummy() {
    color("#2a8a3a") translate([B/2 - radar_b/2, radar_y - radar_h/2, T - radar_fenster - radar_d])
        cube([radar_b, radar_h, radar_d]);
}
module wand_dummy() {
    color("#ddd", 0.6) difference() {
        translate([-25, -20, -2]) cube([B + 50, H + 40, 2]);
        for (yc = dose_y) translate([B/2, yc, -3]) cylinder(d = 68, h = 4);
    }
    color("#999") for (yc = dose_y) translate([B/2, yc, -45])
        difference() { cylinder(d = 68, h = 43); translate([0, 0, 2]) cylinder(d = 64, h = 50); }
}

// ---------------- Ausgabe ----------------
schnitt_x = 15;  // [40 = Lasche unten, 15 = Haken oben, 11.5 = Display-Lasche]

module alles() {
    wand_dummy();
    color("#f0a030") grundplatte();
    color("#eeeeee") gehaeuse();
    display_dummy();
    radar_dummy();
}

if (teil == "gehaeuse")         gehaeuse();
else if (teil == "grundplatte") grundplatte();
else if (teil == "montiert")    alles();
else if (teil == "schnitt") {
    intersection() {
        translate([schnitt_x - 0.5, -20, -50]) cube([1, H + 40, 100]);
        alles();
    }
}
else if (teil == "druckplatte") {
    // Gehäuse mit der Front nach unten, Grundplatte flach
    translate([0, 0, T]) mirror([0, 0, 1]) gehaeuse();
    translate([B + 10, 0, 0]) grundplatte();
}
else { // explosion
    wand_dummy();
    color("#f0a030") grundplatte();
    translate([0, 0, 40]) {
        color("#eeeeee") gehaeuse();
        radar_dummy();
    }
    translate([0, 0, 75]) display_dummy();
}
