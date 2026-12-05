// =====================================================================
//  Wanddisplay als Ersatz für einen Doppelschalter (2 UP-Dosen senkrecht)
//  Waveshare ESP32-P4-WIFI6-Touch-LCD-5  +  HLK-LD2410C Radar
//
//  Teile:
//   gehaeuse    - Frontgehäuse, Display vorne bündig, Radar oben
//   adapter     - Dosenadapter (2x drucken), verstellbar ±verstell mm
//   klemmplatte - Klemmplatten für die Dosenschrauben (4x drucken)
//   lehre       - Montagelehre: richtet beide Adapter zueinander aus
//
//  Koordinaten: x = Breite, y = Höhe (unten = 0), z = von der Wand nach vorne
//  Alle Maße in mm.  Druck: PETG oder ASA, 0.2 mm Schicht, 4 Perimeter.
// =====================================================================

/* [Ansicht] */
teil = "explosion"; // [explosion, montiert, gehaeuse, adapter, klemmplatte, lehre, druckplatte]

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

/* [USB-C Servicezugang unten] */
usb_schlitz = true;
usb_abstand = 17.95; // Abstand der beiden USB-C Buchsen (Zeichnung)
usb_tiefe = 9;       // NACHMESSEN! Mitte USB-C ab Glasfront
usb_b     = 13;      // Schlitzbreite (Stecker-Umspritzung)
usb_h     = 7;       // Schlitzhöhe

/* [Radar HLK-LD2410C] */
radar_b   = 22;
radar_h   = 16;
radar_d   = 3.6;    // Modul ohne Stiftleiste
radar_spiel = 0.3;
radar_fenster = 1.2; // Kunststoff vor dem Radar (1-2 mm)

/* [Unterputzdosen] */
dosen_abstand = 71;     // Mittenabstand der Dosen (DIN 49073)
schrauben_abstand = 60; // Abstand der Geräteschrauben
verstell  = 3;          // Verstellweg ± in x und y (auch Drehung)
schraube_d = 3.4;       // Bohrung für Geräteschraube 3,2 mm

/* [Adapter + Klemmplatte] */
adapter_d = 3;      // Dicke Adapter
adapter_h = 34;     // Höhe Adapter
block_b   = 27;     // Breite der Schraubenblöcke (ab Außenkante Gehäuse)
steg      = 6;      // Querstege oben/unten
klemm_d   = 2.5;    // Dicke Klemmplatte
klemm_innen = 14;   // Klemmplatte: Länge Richtung Dosenmitte
klemm_aussen = 4;   // Klemmplatte: Länge Richtung Rand
klemm_hb  = 8;      // Klemmplatte: halbe Höhe
senkkopf  = true;   // Senkung für Senkkopfschrauben
luft      = 1;      // Luft zwischen Klemmplatte und Display-Rückseite
seiten_spiel = 0.25;

/* [Rastung] */
rast_hoehe = 1.0;   // Überstand der Rastnase am Adapter
rast_breite = 2.2;  // Höhe der Rastnase (in z)
rast_z    = 1.5;    // Mitte der Rastnase über der Wand
zunge_b   = 20;     // Breite der Federzunge im Gehäuse
zunge_l   = 12;     // Länge der Federzunge (Schlitztiefe)
schlitz   = 1.0;    // Schlitzbreite neben der Zunge

/* [Lehre] */
lehre_t   = 10;     // Tiefe der Montagelehre

/* [Lüftung] */
lueftung  = true;

$fn = 48;
eps = 0.01;

// ---------------- abgeleitete Größen ----------------
T     = adapter_d + klemm_d + luft + display_bautiefe;  // Gesamttiefe ab Wand
gx    = (B - glas_b) / 2;          // Glas links
gy    = rand_unten;                // Glas unten
tasche = glas_dicke + klebeband;   // Tiefe Glastasche
dose_y = [H/2 - dosen_abstand/2, H/2 + dosen_abstand/2];
schr_x = [B/2 - schrauben_abstand/2, B/2 + schrauben_abstand/2];
radar_y = (gy + glas_h + H) / 2;
ax0   = wand + seiten_spiel;       // Adapter Außenkante links

echo(str("Gehäusetiefe ab Wand: ", T, " mm"));
echo(str("Radar Mitte y: ", radar_y, " mm,  oberer Rand: ", H - gy - glas_h, " mm"));

// ---------------- Hilfsmodule ----------------
module rr(b, h, r) { offset(r) offset(-r) square([b, h]); }
module rr_c(b, h, r) { translate([-b/2, -h/2]) rr(b, h, r); }

// Dreiecksprofil in der x/z-Ebene, entlang y extrudiert (y0..y0+len)
module prisma_y(y0, len, pts) {
    translate([0, y0 + len, 0]) rotate([90, 0, 0]) linear_extrude(len) polygon(pts);
}

// Rastnut (im Gehäuse) bzw. Rastnase (am Adapter); x0 = Fläche, dir = -1 links / +1 rechts
module rast_profil(x0, dir, h, b, zc) {
    polygon([[x0, zc - b/2], [x0 + dir * h, zc], [x0, zc + b/2]]);
}

// ---------------- Frontgehäuse ----------------
module koerper(tiefe) {
    hull() {
        linear_extrude(tiefe - fase) rr(B, H, eck_r);
        translate([fase, fase, 0]) linear_extrude(tiefe) rr(B - 2*fase, H - 2*fase, eck_r - fase);
    }
}

// Federzungen mit Rastnut in beiden Seitenwänden (für Gehäuse und Lehre)
module zungen_schnitt(laenge) {
    for (yc = dose_y) {
        // Schlitze links/rechts der Zunge
        for (ys = [yc - zunge_b/2 - schlitz, yc + zunge_b/2]) {
            translate([-1, ys, -1]) cube([wand + 1 + eps, schlitz, laenge + 1]);
            translate([B - wand - eps, ys, -1]) cube([wand + 1, schlitz, laenge + 1]);
        }
        // Rastnut innen
        prisma_y(yc - zunge_b/2, zunge_b, [
            [wand + eps, rast_z - rast_breite/2 - 0.1],
            [wand - rast_hoehe - 0.1, rast_z],
            [wand + eps, rast_z + rast_breite/2 + 0.1]]);
        prisma_y(yc - zunge_b/2, zunge_b, [
            [B - wand - eps, rast_z - rast_breite/2 - 0.1],
            [B - wand + rast_hoehe + 0.1, rast_z],
            [B - wand - eps, rast_z + rast_breite/2 + 0.1]]);
    }
}

module radar_dom() {
    wd = 1.2;
    z0 = T - radar_fenster - radar_d;
    translate([B/2, radar_y, z0])
        linear_extrude(T - haut - z0 + eps)
            rr_c(radar_b + 2*radar_spiel + 2*wd, radar_h + 2*radar_spiel + 2*wd, 1);
}

module gehaeuse() {
    difference() {
        union() {
            difference() {
                koerper(T);
                translate([wand, wand, -1]) cube([B - 2*wand, H - 2*wand, T - haut + 1]);
            }
            radar_dom();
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
        // USB-C Servicezugang unten
        if (usb_schlitz) for (dx = [-usb_abstand/2, usb_abstand/2])
            translate([B/2 + dx - usb_b/2, -1, T - usb_tiefe - usb_h/2])
                cube([usb_b, gy + 2, usb_h]);
        // Lüftungsschlitze oben und unten
        if (lueftung) for (x0 = [9, B - 9 - 13], zr = [6, 9, 12]) {
            translate([x0, -1, zr]) cube([13, wand + 2, 1.6]);
            translate([x0, H - wand - 1, zr]) cube([13, wand + 2, 1.6]);
        }
        // Federzungen + Rastnuten
        zungen_schnitt(zunge_l);
        // Hebelkerbe unten mittig zum Abnehmen
        translate([B/2 - 4, -1, -1]) cube([8, wand + 2, 1.6]);
    }
}

// ---------------- Dosenadapter ----------------
module adapter() {
    lang_loch = 2 * (verstell + schraube_d/2);
    difference() {
        union() {
            // Schraubenblöcke
            translate([ax0, -adapter_h/2, 0]) cube([block_b - ax0, adapter_h, adapter_d]);
            translate([B - block_b, -adapter_h/2, 0]) cube([block_b - ax0, adapter_h, adapter_d]);
            // Querstege
            for (ys = [-adapter_h/2, adapter_h/2 - steg])
                translate([block_b - eps, ys, 0]) cube([B - 2*block_b + 2*eps, steg, adapter_d]);
            // Rastnasen an den Außenkanten
            prisma_y(-adapter_h/2 + 1, adapter_h - 2, [
                [ax0 + eps, rast_z - rast_breite/2],
                [ax0 - rast_hoehe, rast_z],
                [ax0 + eps, rast_z + rast_breite/2]]);
            prisma_y(-adapter_h/2 + 1, adapter_h - 2, [
                [B - ax0 - eps, rast_z - rast_breite/2],
                [B - ax0 + rast_hoehe, rast_z],
                [B - ax0 - eps, rast_z + rast_breite/2]]);
        }
        // große Langlöcher: ±verstell in x, y und Drehung
        for (sx = schr_x)
            translate([sx, 0, -1]) linear_extrude(adapter_d + 2)
                rr_c(lang_loch, lang_loch, schraube_d/2);
        // Markierung "oben" (kleiner Pfeil eingraviert)
        translate([B/2, adapter_h/2 - steg/2, adapter_d - 0.6])
            linear_extrude(1) polygon([[-2, -1.5], [2, -1.5], [0, 1.5]]);
    }
}

// ---------------- Klemmplatte ----------------
// Schraube im Ursprung, Platte ragt nach +x (Richtung Dosenmitte)
module klemmplatte() {
    difference() {
        translate([-klemm_aussen, -klemm_hb, 0])
            linear_extrude(klemm_d) rr(klemm_aussen + klemm_innen, 2*klemm_hb, 1.5);
        translate([0, 0, -1]) cylinder(d = schraube_d, h = klemm_d + 2);
        if (senkkopf)
            translate([0, 0, klemm_d - 1.6]) cylinder(d1 = schraube_d, d2 = 6.4, h = 1.6 + eps);
    }
}

// ---------------- Montagelehre ----------------
module lehre() {
    difference() {
        union() {
            difference() {
                linear_extrude(lehre_t) rr(B, H, eck_r);
                translate([wand, wand, -1]) cube([B - 2*wand, H - 2*wand, lehre_t + 2]);
            }
            // Querstege vorne (oben, Mitte, unten) für Steifigkeit
            for (ys = [wand - eps, H/2 - 4, H - wand - 8 + eps])
                translate([0, ys, lehre_t - 2]) cube([B, 8, 2]);
        }
        zungen_schnitt(lehre_t - 3);
        // Mittenmarken oben/unten für den Anriss an der Wand
        for (ys = [-1, H - 3]) translate([B/2 - 0.5, ys, -1]) cube([1, 4, lehre_t + 2]);
    }
}

// ---------------- Dummy-Bauteile (nur Ansicht) ----------------
module display_dummy() {
    color("#111") translate([gx, gy, T - tasche + klebeband]) cube([glas_b, glas_h, glas_dicke]);
    color("#1f4fa0") translate([B/2 - pcb_b/2, gy, T - display_bautiefe])
        cube([pcb_b, pcb_h, display_bautiefe - tasche - 2]);
}
module radar_dummy() {
    color("#2a8a3a") translate([B/2 - radar_b/2, radar_y - radar_h/2, T - radar_fenster - radar_d])
        cube([radar_b, radar_h, radar_d]);
}
module adapter_satz(z = 0) {
    for (yc = dose_y) translate([0, yc, z]) {
        color("#f0a030") adapter();
        color("#c0c0c0") for (sx = schr_x)
            translate([sx, 0, adapter_d])
                if (sx < B/2) klemmplatte(); else mirror([1, 0, 0]) klemmplatte();
    }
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
if (teil == "gehaeuse")        gehaeuse();
else if (teil == "adapter")    adapter();
else if (teil == "klemmplatte") klemmplatte();
else if (teil == "lehre")      lehre();
else if (teil == "montiert") {
    wand_dummy();
    adapter_satz();
    color("#eeeeee") gehaeuse();
    display_dummy();
    radar_dummy();
}
else if (teil == "schnitt") {
    // Querschnitt durch die untere Dose (Rastung + Tiefen prüfen)
    yc = dose_y[0];
    intersection() {
        translate([-10, yc - 0.5, -50]) cube([B + 20, 1, 100]);
        union() {
            wand_dummy();
            color("#eeeeee") gehaeuse();
            adapter_satz();
            display_dummy();
        }
    }
}
else if (teil == "druckplatte") {
    // Gehäuse mit der Front nach unten drucken
    translate([0, 0, T]) mirror([0, 0, 1]) gehaeuse();
    translate([B + 10, 0, 0]) adapter();
    translate([B + 10, 45, 0]) adapter();
    for (i = [0:3]) translate([B + 20 + i * 22, 90, 0]) klemmplatte();
}
else { // explosion
    wand_dummy();
    adapter_satz();
    translate([0, 0, 35]) {
        color("#eeeeee") gehaeuse();
        radar_dummy();
    }
    translate([0, 0, 70]) display_dummy();
}
