<?php

declare(strict_types=1);

/**
 * Wanddisplay (ESP32-P4, 4"/5"/7"/8"/10,1", Eigenschaften "Displaytyp" und "Ausrichtung")
 *
 * Verbindet ein Wanddisplay über den MQTT-Server von IP-Symcon.
 *
 * Topics (Basis = Eigenschaft "Topic"):
 *   <basis>/config        Symcon -> Display  Konfiguration als JSON (retained)
 *   <basis>/wert/<id>     Symcon -> Display  {"t":"21,5 °C","v":21.5,"an":true} (retained)
 *                                            zusaetzlich "f" (Farbe) / "s" (Symbol) aus Zustandsregeln
 *   <basis>/trend/<id>    Symcon -> Display  {"v":1,"h":24,"p":[48 Werte 0-1000],"min":"..","max":".."} (nicht retained)
 *   <basis>/energie/<id>  Symcon -> Display  Energie-Pakete (docs/energie-kacheln.md 2.2)
 *   <basis>/diagramm/<id> Symcon -> Display  Balken-/Liniendiagramm (docs/schnittstelle-kacheln-3.md 3.3, retained)
 *   <basis>/kalender/<id> Symcon -> Display  {"v":1,"ts":..,"t":[{"s","e","g","ti","o","f"}]} (retained)
 *   <basis>/werte/<id>    Symcon -> Display  {"w":["21,5 °C","48 %"]} (docs/schnittstelle-kacheln-5.md 4, retained)
 *   <basis>/wetter/<id>   Symcon -> Display  {"v":1,"ts":..,"jetzt":{..}|null,"tage":[..]} (docs/schnittstelle-kacheln-6.md 2, retained)
 *   <basis>/heizung/<id>  Symcon -> Display  {"soll":21.5,"st":"21,5 °C","it":"20,8 °C"} (docs/schnittstelle-kacheln-7.md 3.3, retained)
 *   <basis>/spotify/<id>  Symcon -> Display  Spotify-Zustand (docs/schnittstelle-kacheln-4.md 4, retained)
 *   <basis>/spotify/<id>/liste  Symcon -> Display  Geraete/Favoriten fuers Vollbild (nicht retained)
 *   <basis>/kopf          Symcon -> Display  {"temp":"21,5 °C","text":"..","zeit":1733500000} Kopfzeile (retained)
 *   <basis>/aktion/<id>   Display -> Symcon  "toggle" | "1" | Zahl | "hoch"/"runter" (Rollo) | "soll:21.5" (Heizung)
 *   <basis>/hallo         Display -> Symcon  Display ist (neu) verbunden -> alles senden
 *                                            Nutzlast {"modell":"lcd4b","version":"..."} (aeltere Firmware: leer/Text)
 *   <basis>/status        Display -> Symcon  "online" / "offline" (Last Will)
 *   <basis>/anwesenheit   Display -> Symcon  "1" / "0" (Radar)
 *   <basis>/update        Symcon -> Display  Firmware-Auftrag {"pfad","port","version","groesse","sha256","erzwingen"}
 *                                            (docs/schnittstelle-firmware-update.md 2.1, QoS 0, nicht retained)
 *   <basis>/update/status Display -> Symcon  {"zustand":"laedt","prozent":40,"text":".."} (2.2)
 */
class ESP32P4Display extends IPSModule
{
    private const MQTT_SERVER = '{C6D2AEB3-6E1F-4B2E-8E69-3A1A00246850}';
    private const MQTT_TX = '{043EA491-0325-4ADD-8FC2-A30C8EEB4D3F}';
    private const WEBHOOK_CONTROL = '{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}';
    /** Dieses Modul (fuer die Firmware-Warteschlange ueber alle Displays) */
    private const MODUL_ID = '{43E31D45-9BEB-4475-A6C4-9B0094E01AA6}';

    /** Standard-Port der Symcon-Verwaltungskonsole / des WebServers fuer Hooks (Eigenschaft "WebPort") */
    private const SYMCON_PORT = 3777;

    /**
     * Unterstuetzte Displaytypen (Eigenschaft "Displaytyp"): native Panel-Aufloesung (wie BSP_LCD_H_RES/V_RES),
     * Zoll als Text fuer die Anzeige, Standard-Ausrichtung (Eigenschaft "Ausrichtung" leer). Alle Panels sind
     * nativ hochkant; lcd7/lcd8/lcd10 werden standardmaessig quer betrieben (1280 x 720 bzw. 1280 x 800).
     */
    private const DISPLAY_TYPEN = [
        'lcd5'  => ['breite' => 720, 'hoehe' => 1280, 'zoll' => '5', 'ausrichtung' => 'hoch', 'name' => 'ESP32-P4-WIFI6-Touch-LCD-5'],
        'lcd4b' => ['breite' => 720, 'hoehe' => 720, 'zoll' => '4', 'ausrichtung' => 'hoch', 'name' => 'ESP32-P4-WIFI6-Touch-LCD-4B'],
        'lcd7'  => ['breite' => 720, 'hoehe' => 1280, 'zoll' => '7', 'ausrichtung' => 'quer', 'name' => 'ESP32-P4-WIFI6-Touch-LCD-7'],
        'lcd8'  => ['breite' => 800, 'hoehe' => 1280, 'zoll' => '8', 'ausrichtung' => 'quer', 'name' => 'ESP32-P4-WIFI6-Touch-LCD-8'],
        'lcd10' => ['breite' => 800, 'hoehe' => 1280, 'zoll' => '10,1', 'ausrichtung' => 'quer', 'name' => 'ESP32-P4-WIFI6-Touch-LCD-10.1'],
    ];
    /** Werte der Eigenschaft "Ausrichtung" ('' = Standard-Ausrichtung des Displaytyps) */
    private const AUSRICHTUNGEN = ['hoch', 'quer'];
    private const DISPLAY_STANDARD = 'lcd5';

    /** Instanzstatus: Display meldet ein anderes Modell als eingestellt (siehe form.json "status") */
    private const STATUS_FALSCHES_MODELL = 201;

    /** Grenzen des Editors (siehe docs/editor-schnittstelle.md) */
    private const MAX_SEITEN = 16;
    private const MAX_KACHELN = 512;
    private const RASTER_MIN = 2;
    private const RASTER_MAX = 8;
    private const MAX_TEXT = 47;
    private const MAX_SYMBOL = 63;
    private const KACHEL_TYPEN = ['schalter', 'taster', 'dimmer', 'anzeige', 'frei', 'energie', 'balken', 'linie',
        'kalender', 'kamera', 'spotify', 'spotify_fav', 'werte', 'wetter', 'rollo', 'heizung', 'seite'];

    /** Rollo/Heizung (docs/schnittstelle-kacheln-7.md 2, 3): Standardwerte */
    private const ROLLO_HOCH = '0';
    private const ROLLO_RUNTER = '100';
    private const HEIZUNG_MIN = 5.0;
    private const HEIZUNG_MAX = 30.0;
    private const HEIZUNG_SCHRITT = 0.5;

    /** Archive Control (Kerninstanz) und Modul "Kalender" (Ordner Kalender/) */
    private const ARCHIV_MODUL = '{43192F0B-135B-4CE7-A0A7-1475603F3060}';
    private const KALENDER_MODUL = '{7E3A1D52-4C8B-4F0A-9B61-2D5E8C7A3F14}';
    /** Modul "Wetter (Open-Meteo)" (Ordner Wetter/, docs/schnittstelle-kacheln-6.md) */
    private const WETTER_MODUL = '{B4C1E7A2-5D3F-4E8B-9A61-7F2C0D4E8A15}';
    private const WETTER_MAX_TAGE = 7;

    /** Optionen (docs/schnittstelle-kacheln-2.md Abschnitt 2) */
    private const MAX_ZUSTAENDE = 8;
    private const ZUSTAND_OPS = ['=', '!=', '<', '<=', '>', '>=', '*'];
    private const TREND_STUNDEN = [0, 1, 6, 24, 168];
    private const TREND_PUNKTE = 48;
    private const MAX_QUELLEN = 16;
    private const ENERGIE_ROLLEN = ['pv', 'netz', 'netz_bezug', 'netz_einsp', 'akku', 'akku_laden', 'akku_entladen',
        'akku_soc', 'haus', 'gas', 'wasser', 'quelle1', 'quelle2', 'quelle3', 'quelle4'];
    private const ENERGIE_ARTEN = ['leistung', 'zaehler', 'wert'];
    /** Rollen, aus denen sich "haus" berechnen laesst (Energiefluss) */
    private const HAUS_AUS = ['pv', 'netz', 'netz_bezug', 'netz_einsp', 'akku', 'akku_laden', 'akku_entladen'];
    /** Anzeigenamen der Energie-Rollen (Umwandlung alter Balken-Kacheln, docs/schnittstelle-kacheln-3.md 1) */
    private const ROLLEN_NAMEN = ['pv' => 'PV', 'netz' => 'Netz', 'netz_bezug' => 'Bezug', 'netz_einsp' => 'Einspeisung',
        'akku' => 'Akku', 'akku_laden' => 'Akku laden', 'akku_entladen' => 'Akku entladen', 'akku_soc' => 'Akku-Stand',
        'haus' => 'Haus', 'gas' => 'Gas', 'wasser' => 'Wasser', 'quelle1' => 'Quelle 1', 'quelle2' => 'Quelle 2',
        'quelle3' => 'Quelle 3', 'quelle4' => 'Quelle 4'];

    /** Diagramme balken/linie (docs/schnittstelle-kacheln-3.md 3) */
    private const MAX_REIHEN = 4;
    private const DIAGRAMM_ARTEN = ['zaehler', 'wert'];
    private const DIAGRAMM_FARBEN = [0xF2B33D, 0x3B82F6, 0x2DD4BF, 0xA855F7];
    /** Raster je Typ und Zeitraum: [Anzahl, Intervall in s] (3.2) */
    private const DIAGRAMM_RASTER = [
        'balken' => ['6h' => [24, 900], 'heute' => [24, 3600], '24h' => [24, 3600], '48h' => [48, 3600],
            '7d' => [7, 86400], '30d' => [30, 86400]],
        'linie'  => ['6h' => [72, 300], 'heute' => [96, 900], '24h' => [96, 900], '48h' => [96, 1800],
            '7d' => [84, 7200], '30d' => [90, 28800]],
    ];

    /** Kamera (docs/schnittstelle-kacheln-3.md 5) */
    private const KAMERA_MAX = 1280;
    private const KAMERA_MAX_BYTES = 8 * 1024 * 1024;

    /** Spotify (docs/schnittstelle-kacheln-4.md): Symcon-Modul "Spotify" (Praefix SPO) */
    private const SPOTIFY_MODUL = '{DCC40FC6-4447-AA1A-E3E5-B5F32DF81806}';
    private const SPOTIFY_MAX_FAV = 12;
    private const SPOTIFY_TEXT = 80;
    /** Abfrage bei Pause/ohne Geraet (s) und Mindestalter des Zwischenspeichers (s) */
    private const SPOTIFY_RUHE = 30;
    private const SPOTIFY_CACHE = 2.0;
    /** Variablen der Spotify-Instanz, deren Aenderung sofort neu abfragen laesst (3) */
    private const SPOTIFY_IDENTS = ['CurrentTrack', 'Action', 'Volume', 'Device'];
    /** actions.disallows -> Kurzname in "dis" (4) */
    private const SPOTIFY_DIS = ['skipping_prev' => 'prev', 'skipping_next' => 'next', 'seeking' => 'seek',
        'toggling_shuffle' => 'sh', 'toggling_repeat_context' => 'rp', 'toggling_repeat_track' => 'rp',
        'pausing' => 'pause', 'resuming' => 'play'];
    private const SPOTIFY_ANMELDEN = 'Spotify neu anmelden (Symcon-Modul → Registrieren)';

    /** Kopfzeile: Schalter mit Standardwert (docs/schnittstelle-kacheln-3.md 4) */
    private const KOPF_SCHALTER = ['zeigen' => true, 'titel' => true, 'uhr' => true, 'sekunden' => false,
        'datum' => false, 'wochentag' => false, 'wlan' => true];

    /** Firmware-Update (docs/schnittstelle-firmware-update.md 1): Modell -> Projektname (= Dateiname ohne .bin) */
    private const FIRMWARE_PROJEKTE = ['lcd5' => 'wanddisplay', 'lcd4b' => 'wanddisplay-4b', 'lcd7' => 'wanddisplay-7',
        'lcd8' => 'wanddisplay-8', 'lcd10' => 'wanddisplay-10'];
    private const FIRMWARE_MIN = 64 * 1024;
    private const FIRMWARE_MAX = 8 * 1024 * 1024;
    /** App-Beschreibung im .bin-Kopf (ab Byte 32) */
    private const FIRMWARE_MAGIC = 0xABCD5432;
    /** Zeitueberschreitung je Display in der Warteschlange bzw. fuer "Update laeuft" (s, 4.2) */
    private const FIRMWARE_ZEITLIMIT = 360;
    /** Sekunden, in denen das Display auf einen Auftrag mit "start" antworten muss */
    private const FIRMWARE_ANTWORT = 30;
    /** Bytes je Abruf beim Firmware-Download (etwa Kamerabild-Groesse) und Obergrenze */
    private const FIRMWARE_TEIL = 131072;
    private const FIRMWARE_TEIL_MAX = 262144;
    /** Takt der Warteschlange (ms, 4.2) */
    private const FIRMWARE_TAKT = 10000;

    public function Create()
    {
        parent::Create();

        $this->ConnectParent(self::MQTT_SERVER);

        $this->RegisterPropertyString('Topic', 'wanddisplay/display1');
        $this->RegisterPropertyString('Displaytyp', self::DISPLAY_STANDARD);
        $this->RegisterPropertyString('Ausrichtung', '');
        $this->RegisterPropertyBoolean('Latin1Datenfluss', true);
        $this->RegisterPropertyInteger('Timeout', 30);
        $this->RegisterPropertyInteger('HelligkeitAn', 100);
        $this->RegisterPropertyInteger('HelligkeitRuhe', 0);
        $this->RegisterPropertyInteger('Radarweite', 150);
        // alte Eigenschaft (nur noch fuer die Migration gelesen, nicht mehr im Formular)
        $this->RegisterPropertyInteger('KopfTemperatur', 0);
        // Kopfzeile als JSON (leer = Migration aus KopfTemperatur), siehe kopf()
        $this->RegisterPropertyString('Kopf', '');
        $this->RegisterPropertyInteger('WebPort', self::SYMCON_PORT);
        $this->RegisterPropertyString('Seiten', json_encode([
            ['Name' => 'Start', 'Spalten' => 2, 'Zeilen' => 3]
        ]));
        $this->RegisterPropertyString('Kacheln', '[]');
        $this->RegisterPropertyString('EditorPasswort', '');

        $this->RegisterAttributeString('Beobachtet', '[]');
        // zuletzt vom Display (Topic "hallo") gemeldet: {"modell":"","version":"","zeit":0}
        $this->RegisterAttributeString('DisplayGemeldet', '{}');
        // Token fuer den Kamera-Bildabruf ohne Basic-Auth (32 Hex-Zeichen, einmal erzeugt)
        $this->RegisterAttributeString('KameraToken', '');
        // Firmware-Update dieses Displays: {"zustand","prozent","text","zeit","ziel"} (Zielversion bis zum Erfolg)
        $this->RegisterAttributeString('FirmwareZustand', '{}');
        // Warteschlange "Alle Displays aktualisieren": {"offen":[ids],"aktuell":id,"ziel":"..","start":ts,"ergebnisse":[..]}
        $this->RegisterAttributeString('FirmwareSchlange', '{}');

        $this->RegisterVariableBoolean('Online', 'Online', '', 1);
        $this->RegisterVariableBoolean('Anwesenheit', 'Anwesenheit', '~Presence', 2);
        $this->RegisterVariableString('FirmwareUpdate', 'Firmware-Update', '', 3);

        // Timer (Intervall wird in ApplyChanges gesetzt); Ausfuehrung ueber RequestAction
        $this->RegisterTimer('Takt5', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerTakt5\', 0);');
        $this->RegisterTimer('EnergieTakt', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerEnergie\', 0);');
        $this->RegisterTimer('Mitternacht', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerMitternacht\', 0);');
        $this->RegisterTimer('SpotifyTakt', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'SpotifyTakt\', 0);');
        // nur aktiv, solange die Firmware-Warteschlange nicht leer ist
        $this->RegisterTimer('FirmwareTakt', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'FirmwareTakt\', 0);');
    }

    public function ApplyChanges()
    {
        parent::ApplyChanges();

        // nur Nachrichten dieses Displays empfangen ("/" kann im JSON als "\/" kodiert sein)
        $teile = array_map(fn ($t) => preg_quote($t), explode('/', $this->ReadPropertyString('Topic')));
        $this->SetReceiveDataFilter('.*"Topic":"' . implode('(\\\\\/|\/)', $teile) . '.*');

        // alle alten Registrierungen loesen (auch solche aus frueheren Versionen)
        foreach ($this->GetMessageList() as $sender => $nachrichten) {
            foreach ((array) $nachrichten as $nachricht) {
                $this->UnregisterMessage((int) $sender, (int) $nachricht);
            }
        }
        $alt = json_decode($this->ReadAttributeString('Beobachtet'), true);
        foreach (is_array($alt) ? $alt : [] as $vid) {
            $this->UnregisterMessage((int) $vid, VM_UPDATE);
        }

        // Variablen beobachten, damit Änderungen sofort ans Display gehen:
        // Kachel-Variablen, Kopfzeile, Energie-Quellen, "LetzteAktualisierung" der Kalender-/Wetter-Instanzen
        $beobachtet = [];
        $kopf = $this->kopf();
        $vids = [$kopf['temperatur'], $kopf['text']];
        foreach ($this->kacheln() as $k) {
            $vids[] = (int) ($k['Variable'] ?? 0);
            $typ = (string) ($k['Typ'] ?? '');
            $o = $this->optionen($k);
            if ($typ === 'energie') {
                foreach ($this->quellen($o) as $q) {
                    $vids[] = $q['vid'];
                }
            } elseif ($typ === 'kalender') {
                $vids[] = $this->kalenderVariable((int) ($o['kalender']['instanz'] ?? 0));
            } elseif ($typ === 'wetter') {
                // kacheln-6 3: neuer Abruf der Wetter-Instanz -> Paket senden
                $vids[] = $this->wetterVariable($this->wetterOptionen($o)['instanz']);
            } elseif ($typ === 'werte') {
                // alle belegten Reihen (kacheln-5 4); doppelte Variablen werden unten nur einmal registriert
                foreach ($this->werteBelegt($k) as $r) {
                    $vids[] = $r['vid'];
                }
            } elseif ($typ === 'heizung') {
                // kacheln-7 3.3: Soll und Ist -> Paket heizung/<id>
                $h = $this->heizungOptionen($o);
                $vids[] = $h['soll'];
                $vids[] = $h['ist'];
            } elseif ($typ === 'spotify' || $typ === 'spotify_fav') {
                // CurrentTrack/Action/Volume/Device der Spotify-Instanz -> sofort neu abfragen (kacheln-4 3)
                foreach (self::SPOTIFY_IDENTS as $ident) {
                    $vids[] = $this->spotifyVariable($this->spotifyOptionen($o)['instanz'], $ident);
                }
            }
        }
        foreach ($vids as $vid) {
            if ($vid > 0 && IPS_VariableExists($vid) && !in_array($vid, $beobachtet, true)) {
                $this->RegisterMessage($vid, VM_UPDATE);
                $beobachtet[] = $vid;
            }
        }
        $this->WriteAttributeString('Beobachtet', json_encode($beobachtet));

        // Timer und Zwischenspeicher
        $this->SetBuffer('EnergieOffen', '[]');
        foreach (array_keys($this->kacheln()) as $id) {
            $this->SetBuffer('Modus_' . $id, '');
        }
        $this->timerSetzen();

        $this->SetSummary($this->ReadPropertyString('Topic'));

        // gemeldetes Modell mit dem eingestellten Displaytyp vergleichen (setzt den Status)
        $this->modellPruefen(false);

        // WebHook fuer den Editor erst eintragen, wenn der Kernel bereit ist
        if (IPS_GetKernelRunlevel() == KR_READY) {
            $this->hookEintragen();
        } else {
            $this->RegisterMessage(0, IPS_KERNELSTARTED);
        }

        if ($this->HasActiveParent()) {
            $this->Senden();
        }
    }

    public function Destroy()
    {
        // Nur beim echten Loeschen der Instanz austragen (Destroy kommt auch beim Herunterfahren)
        try {
            if (!IPS_InstanceExists($this->InstanceID)) {
                $this->hookAustragen();
            }
        } catch (Throwable $e) {
            // WebHook-Control evtl. schon weg - nichts zu tun
        }
        parent::Destroy();
    }

    public function MessageSink($TimeStamp, $SenderID, $Message, $Data)
    {
        if ($Message == IPS_KERNELSTARTED) {
            $this->hookEintragen();
            return;
        }
        if ($Message !== VM_UPDATE) {
            return;
        }
        $SenderID = (int) $SenderID;
        $kopf = $this->kopf();
        if ($SenderID === $kopf['temperatur'] || $SenderID === $kopf['text']) {
            $this->kopfSenden();
        }
        // Variable einer genutzten Spotify-Instanz: in 500 ms neu abfragen (entprellt)
        $eltern = IPS_ObjectExists($SenderID) ? (int) IPS_GetParent($SenderID) : 0;
        $spotifyGenutzt = $eltern > 0 ? $this->spotifyNutzung($this->kacheln()) : [];
        if (isset($spotifyGenutzt[$eltern])) {
            $this->spotifyPlanen($eltern, 0.5, true);
            $this->spotifyTimerSetzen();
        }
        $energieOffen = [];
        foreach ($this->kacheln() as $id => $k) {
            if ((int) ($k['Variable'] ?? 0) === $SenderID) {
                $this->wertSenden($id, $k);
            }
            $typ = (string) ($k['Typ'] ?? '');
            if ($typ === 'energie') {
                foreach ($this->quellen($this->optionen($k)) as $q) {
                    if ($q['vid'] === $SenderID) {
                        $energieOffen[] = $id;
                        break;
                    }
                }
            } elseif ($typ === 'kalender') {
                $o = $this->optionen($k);
                if ($this->kalenderVariable((int) ($o['kalender']['instanz'] ?? 0)) === $SenderID) {
                    $this->kalenderSenden($id, $k);
                }
            } elseif ($typ === 'wetter') {
                if ($this->wetterVariable($this->wetterOptionen($this->optionen($k))['instanz']) === $SenderID) {
                    $this->wetterSenden($id, $k, false);
                }
            } elseif ($typ === 'werte') {
                // eine Variable kann in mehreren Reihen/Kacheln vorkommen: je Kachel einmal senden
                foreach ($this->werteBelegt($k) as $r) {
                    if ($r['vid'] === $SenderID) {
                        $this->werteSenden($id, $k, false);
                        break;
                    }
                }
            } elseif ($typ === 'heizung') {
                $h = $this->heizungOptionen($this->optionen($k));
                if ($h['soll'] === $SenderID || $h['ist'] === $SenderID) {
                    $this->heizungSenden($id, $k, false);
                }
            }
        }
        if (count($energieOffen) > 0) {
            // nur vormerken; der 1-s-Takt sendet (Drosselung, docs/energie-kacheln.md 2.3)
            $offen = json_decode($this->GetBuffer('EnergieOffen'), true);
            $offen = array_values(array_unique(array_merge(is_array($offen) ? $offen : [], $energieOffen)));
            $this->SetBuffer('EnergieOffen', (string) json_encode($offen));
            if ($this->GetTimerInterval('EnergieTakt') === 0) {
                $this->SetTimerInterval('EnergieTakt', 1000);
            }
        }
    }

    public function ReceiveData($JSONString)
    {
        $daten = json_decode($JSONString, true);
        $topic = (string) ($daten['Topic'] ?? '');
        $payload = $this->vomDatenfluss((string) ($daten['Payload'] ?? ''));

        $basis = $this->ReadPropertyString('Topic') . '/';
        if (strpos($topic, $basis) !== 0) {
            return '';
        }
        $rest = substr($topic, strlen($basis));
        $this->SendDebug('Empfang', $rest . ' = ' . $payload, 0);

        if ($rest === 'hallo') {
            $this->halloAuswerten($payload);
            $this->SetValue('Online', true);
            $this->Senden();
        } elseif ($rest === 'status') {
            $this->SetValue('Online', $payload === 'online');
        } elseif ($rest === 'anwesenheit') {
            $this->SetValue('Anwesenheit', $payload === '1');
        } elseif ($rest === 'update/status') {
            $this->firmwareStatusAuswerten($payload);
        } elseif (strpos($rest, 'aktion/') === 0) {
            $this->aktion((int) substr($rest, 7), $payload);
        }
        return '';
    }

    /**
     * P4D_Senden: komplette Konfiguration und alle Werte an das Display schicken.
     */
    public function Senden()
    {
        $seiten = [];
        foreach (json_decode($this->ReadPropertyString('Seiten'), true) as $s) {
            $seiten[] = [
                'name'    => (string) $s['Name'],
                'spalten' => max(2, min(8, (int) $s['Spalten'])),
                'zeilen'  => max(2, min(8, (int) $s['Zeilen'])),
            ];
        }

        $kacheln = [];
        foreach ($this->kacheln() as $id => $k) {
            $eintrag = [
                'id'       => $id,
                's'        => (int) $k['Seite'] - 1,
                'x'        => (int) $k['Spalte'] - 1,
                'y'        => (int) $k['Zeile'] - 1,
                'b'        => max(1, (int) $k['Breite']),
                'h'        => max(1, (int) $k['Hoehe']),
                'typ'      => (string) $k['Typ'],
                'text'     => (string) $k['Text'],
                'icon'     => (string) $k['Symbol'],
                'icon_an'  => (string) ($k['SymbolAktiv'] ?? ''),   // leer = wie Symbol
                'farbe'    => $this->farbe((int) $k['Farbe']),
                'farbe_an' => $this->farbe((int) $k['FarbeAktiv']),
                'min'      => (float) $k['Min'],
                'max'      => (float) $k['Max'],
            ];
            $kacheln[] = $this->konfigZusatz($eintrag, $k);
        }

        $konfig = [
            'v'           => 1,
            'display'     => $this->displayTyp(),
            'ausrichtung' => $this->ausrichtung(),   // 'hoch' | 'quer' (quadratisch immer 'hoch')
            'anzeige'     => [
                'timeout'   => $this->ReadPropertyInteger('Timeout'),
                'hell_an'   => $this->ReadPropertyInteger('HelligkeitAn'),
                'hell_ruhe' => $this->ReadPropertyInteger('HelligkeitRuhe'),
                'radar_cm'  => $this->ReadPropertyInteger('Radarweite'),
            ],
            'kopf'        => $this->kopfKonfig(),
            'seiten'      => $seiten,
            'kacheln'     => $kacheln,
        ];
        $this->veroeffentlichen('config', json_encode($konfig, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));

        $this->kopfSenden();
        foreach ($this->kacheln() as $id => $k) {
            $this->wertSenden($id, $k);
            $this->zusatzSenden($id, $k, true);
        }
    }

    /**
     * Konfigurationsformular: form.json plus vom Display gemeldetes Modell/Firmware.
     */
    public function GetConfigurationForm()
    {
        $json = (string) file_get_contents(__DIR__ . '/form.json');
        $form = json_decode($json, true);
        if (!is_array($form) || !isset($form['elements']) || !is_array($form['elements'])) {
            return $json;
        }
        $text = $this->gemeldetText();
        foreach ($form['elements'] as &$bereich) {
            if (!is_array($bereich) || !isset($bereich['items']) || !is_array($bereich['items'])) {
                continue;
            }
            foreach ($bereich['items'] as &$element) {
                if (is_array($element) && ($element['name'] ?? '') === 'DisplayGemeldet') {
                    $element['caption'] = $text;
                }
                if (is_array($element) && ($element['name'] ?? '') === 'FirmwareInfo') {
                    $element['caption'] = $this->firmwareInfoText();
                }
                if (is_array($element) && ($element['name'] ?? '') === 'FirmwareOrdner') {
                    $element['caption'] = 'Firmware-Ordner: ' . $this->firmwareOrdner()
                        . ' (je Board eine Datei, z. B. wanddisplay.bin für lcd5; Upload auch im Editor)';
                }
                if (is_array($element) && ($element['name'] ?? '') === 'Ausrichtung') {
                    $element['visible'] = !$this->istQuadratisch($this->displayTyp());
                }
            }
            unset($element);
        }
        unset($bereich);
        return json_encode($form, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    }

    /**
     * Aktionen aus dem Konfigurationsformular (form.json):
     * "DisplaytypGewaehlt" blendet die Ausrichtung bei quadratischen Displays aus.
     */
    public function RequestAction($Ident, $Value)
    {
        switch ($Ident) {
            case 'DisplaytypGewaehlt':
                $typ = is_scalar($Value) ? (string) $Value : '';
                $this->UpdateFormField('Ausrichtung', 'visible', isset(self::DISPLAY_TYPEN[$typ]) ? !$this->istQuadratisch($typ) : true);
                break;
            case 'TimerTakt5':
                $this->takt5();
                break;
            case 'TimerEnergie':
                $this->energieTakt();
                break;
            case 'TimerMitternacht':
                $this->mitternacht();
                break;
            case 'SpotifyTakt':
                $this->spotifyTakt();
                break;
            case 'FirmwareTakt':
                $this->firmwareTakt();
                break;
            default:
                throw new Exception('Unbekannte Aktion: ' . $Ident);
        }
    }

    // ------------------------------------------------------------------
    // Displaytyp und Ausrichtung

    /** Eingestellter Displaytyp (Schluessel aus DISPLAY_TYPEN); Unbekanntes -> Standard. */
    private function displayTyp(): string
    {
        $typ = $this->ReadPropertyString('Displaytyp');
        return isset(self::DISPLAY_TYPEN[$typ]) ? $typ : self::DISPLAY_STANDARD;
    }

    /** Quadratisches Panel (z. B. lcd4b): Ausrichtung ohne Wirkung. */
    private function istQuadratisch(string $typ): bool
    {
        $d = self::DISPLAY_TYPEN[$typ] ?? null;
        return $d !== null && $d['breite'] === $d['hoehe'];
    }

    /** Wirksame Ausrichtung 'hoch' | 'quer'; leer/unbekannt -> Standard des Typs, quadratisch immer 'hoch'. */
    private function ausrichtung(): string
    {
        $typ = $this->displayTyp();
        if ($this->istQuadratisch($typ)) {
            return 'hoch';
        }
        $wert = $this->ReadPropertyString('Ausrichtung');
        return in_array($wert, self::AUSRICHTUNGEN, true) ? $wert : self::DISPLAY_TYPEN[$typ]['ausrichtung'];
    }

    /** Typ, wirksame Aufloesung (nach Ausrichtung), Ausrichtung, Zoll und Name (fuer den Editor). */
    private function displayDaten(): array
    {
        $typ = $this->displayTyp();
        $d = self::DISPLAY_TYPEN[$typ];
        $kurz = min($d['breite'], $d['hoehe']);
        $lang = max($d['breite'], $d['hoehe']);
        $quer = $this->ausrichtung() === 'quer';
        return [
            'typ'         => $typ,
            'breite'      => $quer ? $lang : $kurz,
            'hoehe'       => $quer ? $kurz : $lang,
            'ausrichtung' => $quer ? 'quer' : 'hoch',
            'zoll'        => $d['zoll'],
            'name'        => $d['name'],
        ];
    }

    /** Kurzbezeichnung (native Aufloesung), z. B. "10,1 Zoll, 800 × 1280 (lcd10)"; unbekannt -> nur Kennung. */
    private function displayBezeichnung(string $typ): string
    {
        if (!isset(self::DISPLAY_TYPEN[$typ])) {
            return '„' . $typ . '“ (unbekannt)';
        }
        $d = self::DISPLAY_TYPEN[$typ];
        return $d['zoll'] . ' Zoll, ' . $d['breite'] . ' × ' . $d['hoehe'] . ' (' . $typ . ')';
    }

    /** Zuletzt gemeldete Daten: ['modell' => string, 'version' => string, 'zeit' => int] */
    private function gemeldet(): array
    {
        $d = json_decode($this->ReadAttributeString('DisplayGemeldet'), true);
        if (!is_array($d)) {
            $d = [];
        }
        return [
            'modell'  => is_scalar($d['modell'] ?? null) ? (string) $d['modell'] : '',
            'version' => is_scalar($d['version'] ?? null) ? (string) $d['version'] : '',
            'zeit'    => (int) ($d['zeit'] ?? 0),
        ];
    }

    /** Nur druckbares ASCII, gekuerzt (Modell/Version kommen vom Netz). */
    private function kurzText($wert, int $max): string
    {
        if (!is_scalar($wert)) {
            return '';
        }
        $s = (string) preg_replace('/[^\x20-\x7E]/', '', (string) $wert);
        return substr(trim($s), 0, $max);
    }

    /**
     * Topic "hallo": neue Firmware sendet {"modell":"lcd4b","version":"..."},
     * aeltere nichts oder Text -> Modell/Version unbekannt.
     */
    private function halloAuswerten(string $payload): void
    {
        $modell = '';
        $version = '';
        $daten = json_decode($payload, true);
        if (is_array($daten)) {
            $modell = $this->kurzText($daten['modell'] ?? '', 32);
            $version = $this->kurzText($daten['version'] ?? '', 48);
        }
        $this->WriteAttributeString('DisplayGemeldet', (string) json_encode([
            'modell'  => $modell,
            'version' => $version,
            'zeit'    => time(),
        ]));
        $this->SendDebug('Hallo', 'Modell: ' . ($modell !== '' ? $modell : '(nicht gemeldet)')
            . ', Version: ' . ($version !== '' ? $version : '(nicht gemeldet)'), 0);
        $this->modellPruefen(true);
        $this->UpdateFormField('DisplayGemeldet', 'caption', $this->gemeldetText());
        $this->firmwareHallo($version);
        $this->UpdateFormField('FirmwareInfo', 'caption', $this->firmwareInfoText());
    }

    /**
     * Gemeldetes Modell mit der Eigenschaft vergleichen. Abweichung: Status 201 (+ Warnung im Log),
     * es wird NICHT automatisch umgestellt. Ohne Meldung (aeltere Firmware) keine Pruefung.
     */
    private function modellPruefen(bool $protokollieren): void
    {
        $modell = $this->gemeldet()['modell'];
        $typ = $this->displayTyp();
        $status = (int) IPS_GetInstance($this->InstanceID)['InstanceStatus'];
        if ($modell === '' || $modell === $typ) {
            if ($status === self::STATUS_FALSCHES_MODELL) {
                $this->SetStatus(IS_ACTIVE);
            }
            return;
        }
        $text = 'Das Display meldet ' . $this->displayBezeichnung($modell) . ', eingestellt ist '
            . $this->displayBezeichnung($typ) . '. Bitte die Eigenschaft „Displaytyp“ prüfen.';
        $this->SendDebug('Displaytyp', $text, 0);
        if ($protokollieren) {
            $this->LogMessage($text, KL_WARNING);
        }
        if ($status !== self::STATUS_FALSCHES_MODELL) {
            $this->SetStatus(self::STATUS_FALSCHES_MODELL);
        }
    }

    /** Text fuer das Formular: was das Display zuletzt gemeldet hat. */
    private function gemeldetText(): string
    {
        $g = $this->gemeldet();
        if ($g['zeit'] <= 0) {
            return 'Vom Display gemeldet: noch nichts (das Display meldet sich beim Verbinden).';
        }
        $teile = [];
        $teile[] = $g['modell'] !== '' ? $this->displayBezeichnung($g['modell'])
            : 'Modell unbekannt (ältere Firmware meldet kein Modell)';
        if ($g['version'] !== '') {
            $teile[] = 'Firmware ' . $g['version'];
        }
        $teile[] = 'am ' . date('d.m.Y H:i', $g['zeit']);
        $text = 'Vom Display gemeldet: ' . implode(', ', $teile);
        if ($g['modell'] !== '' && $g['modell'] !== $this->displayTyp()) {
            $text .= ' – passt NICHT zum eingestellten Displaytyp!';
        }
        return $text;
    }

    // ------------------------------------------------------------------

    /** Kachelliste; der Index in der Liste ist die Kachel-ID. */
    private function kacheln(): array
    {
        $liste = json_decode($this->ReadPropertyString('Kacheln'), true);
        return is_array($liste) ? array_values($liste) : [];
    }

    private function wertSenden(int $id, array $k): void
    {
        $vid = (int) $k['Variable'];
        if ($vid <= 0 || !IPS_VariableExists($vid)) {
            return;
        }
        $wert = GetValue($vid);
        $text = $this->formatiert($vid);
        $daten = [
            't'  => $text,
            'v'  => is_numeric($wert) || is_bool($wert) ? (float) $wert : 0,
            'an' => $this->istAn($wert, (float) $k['Min']),
        ];
        // Zustandsregeln (erste passende gilt): Text ({wert}), Farbe "f", Symbol "s"
        $o = $this->optionen($k);
        $regel = $this->zustandFinden(is_array($o['zustaende'] ?? null) ? $o['zustaende'] : [], $wert);
        if ($regel !== null) {
            $rText = (string) ($regel['text'] ?? '');
            if ($rText !== '') {
                $daten['t'] = str_replace('{wert}', $text, $rText);
            }
            $rFarbe = (int) ($regel['farbe'] ?? -1);
            if ($rFarbe >= 0) {
                $daten['f'] = $rFarbe & 0xFFFFFF;
            }
            $rSymbol = (string) ($regel['symbol'] ?? '');
            if ($rSymbol !== '') {
                $daten['s'] = $rSymbol;
            }
        }
        $this->veroeffentlichen('wert/' . $id, (string) json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
    }

    /** Gilt ein Wert als "an"? Bool -> Wert, Zahl -> groesser als min, Text -> nicht leer. */
    private function istAn($wert, float $min): bool
    {
        if (is_bool($wert)) {
            return $wert;
        }
        if (is_numeric($wert)) {
            return (float) $wert > $min;
        }
        return (string) $wert !== '';
    }

    /**
     * Kopfzeilen-Einstellungen (Eigenschaft "Kopf", docs/schnittstelle-kacheln-3.md 4.1).
     * Fehlt "Kopf" (leer/ungueltig): Migration aus der alten Eigenschaft "KopfTemperatur".
     */
    private function kopf(): array
    {
        $roh = json_decode($this->ReadPropertyString('Kopf'), true);
        $erg = self::KOPF_SCHALTER;
        if (!is_array($roh)) {
            $erg['temperatur'] = max(0, $this->ReadPropertyInteger('KopfTemperatur'));
            $erg['text'] = 0;
            return $erg;
        }
        foreach (self::KOPF_SCHALTER as $feld => $standard) {
            if (array_key_exists($feld, $roh) && is_scalar($roh[$feld])) {
                $erg[$feld] = (bool) $roh[$feld];
            }
        }
        foreach (['temperatur', 'text'] as $feld) {
            $erg[$feld] = isset($roh[$feld]) && is_numeric($roh[$feld]) ? max(0, (int) $roh[$feld]) : 0;
        }
        return $erg;
    }

    /** Kopfzeile in <topic>/config: Schalter als 1/0 (4.2). */
    private function kopfKonfig(): array
    {
        $k = $this->kopf();
        return [
            'zeigen' => $k['zeigen'] ? 1 : 0,
            'titel'  => $k['titel'] ? 1 : 0,
            'temp'   => $k['temperatur'] > 0 ? 1 : 0,
            'uhr'    => $k['uhr'] ? 1 : 0,
            'sek'    => $k['sekunden'] ? 1 : 0,
            'datum'  => $k['datum'] ? 1 : 0,
            'wtag'   => $k['wochentag'] ? 1 : 0,
            'wlan'   => $k['wlan'] ? 1 : 0,
            'text'   => $k['text'] > 0 ? 1 : 0,
        ];
    }

    /** Kopfzeile: Temperatur, freier Text und Uhrzeit (Rueckfall, falls das Display keinen Zeitserver erreicht). */
    private function kopfSenden(): void
    {
        $kopf = $this->kopf();
        $vid = $kopf['temperatur'];
        $daten = [
            'temp' => ($vid > 0 && IPS_VariableExists($vid)) ? $this->formatiert($vid) : '',
        ];
        $tid = $kopf['text'];
        if ($tid > 0 && IPS_VariableExists($tid)) {
            $daten['text'] = $this->formatiert($tid);
        }
        $daten['zeit'] = time();
        $this->veroeffentlichen('kopf', (string) json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
    }

    private function aktion(int $id, string $payload): void
    {
        $liste = $this->kacheln();
        if (!isset($liste[$id])) {
            $this->SendDebug('Aktion', 'unbekannte Kachel ' . $id, 0);
            return;
        }
        $k = $liste[$id];
        $vid = (int) $k['Variable'];
        $skript = (int) $k['Skript'];

        switch ($k['Typ']) {
            case 'schalter':
                if ($vid > 0 && IPS_VariableExists($vid)) {
                    $this->schalten($vid, !GetValue($vid));
                }
                break;

            case 'taster':
                if ($skript > 0 && IPS_ScriptExists($skript)) {
                    IPS_RunScriptEx($skript, [
                        'SENDER'   => 'Wanddisplay',
                        'INSTANCE' => $this->InstanceID,
                        'KACHEL'   => $id,
                    ]);
                } elseif ($vid > 0 && IPS_VariableExists($vid)) {
                    $this->schalten($vid, true);
                }
                break;

            case 'dimmer':
                if ($vid > 0 && IPS_VariableExists($vid) && is_numeric($payload)) {
                    $this->schalten($vid, (float) $payload);
                }
                break;

            case 'frei':
                // Tippen startet nur das Skript (config-Feld "tap")
                if ($skript > 0 && IPS_ScriptExists($skript)) {
                    IPS_RunScriptEx($skript, [
                        'SENDER'   => 'Wanddisplay',
                        'INSTANCE' => $this->InstanceID,
                        'KACHEL'   => $id,
                    ]);
                }
                break;

            case 'energie':
                // Tippen wechselt den Modus leistung <-> tag (nur mit "umschalten")
                $e = $this->optionen($k)['energie'] ?? [];
                if (is_array($e) && !empty($e['umschalten'])) {
                    $neu = $this->energieModus($id, $k) === 'tag' ? 'leistung' : 'tag';
                    $this->SetBuffer('Modus_' . $id, $neu);
                    $this->energieSenden($id, $k, true);
                }
                break;

            case 'spotify':
            case 'spotify_fav':
                $this->spotifyAktion($id, $k, $payload);
                break;

            case 'rollo':
                $this->rolloAktion($id, $k, $payload);
                break;

            case 'heizung':
                $this->heizungAktion($id, $k, $payload);
                break;
        }
    }

    /** Wert über die Aktion der Variable setzen, sonst direkt. */
    private function schalten(int $vid, $wert): void
    {
        $v = IPS_GetVariable($vid);
        switch ($v['VariableType']) {
            case VARIABLETYPE_BOOLEAN:
                $wert = (bool) $wert;
                break;
            case VARIABLETYPE_INTEGER:
                $wert = (int) round((float) $wert);
                break;
            case VARIABLETYPE_FLOAT:
                $wert = (float) $wert;
                break;
            default:
                $wert = (string) $wert;
        }
        if (HasAction($vid)) {
            RequestAction($vid, $wert);
        } else {
            SetValue($vid, $wert);
        }
    }

    private function farbe(int $farbe): string
    {
        return $farbe < 0 ? '' : sprintf('#%06X', $farbe & 0xFFFFFF);
    }

    private function veroeffentlichen(string $unterthema, string $payload, bool $retain = true, int $qos = 0): void
    {
        if (!$this->HasActiveParent()) {
            return;
        }
        $topic = $this->ReadPropertyString('Topic') . '/' . $unterthema;
        $this->SendDebug('Senden', $topic . ' = ' . $payload, 0);
        $this->SendDataToParent(json_encode([
            'DataID'           => self::MQTT_TX,
            'PacketType'       => 3,
            'QualityOfService' => $qos,
            'Retain'           => $retain,
            'Topic'            => $topic,
            'Payload'          => $this->zumDatenfluss($payload),
        ], JSON_UNESCAPED_SLASHES));
    }

    /**
     * Der Symcon-Datenfluss transportiert Bytes als Latin-1-Zeichen.
     * UTF-8-Text (Umlaute, °C) muss deshalb umkodiert werden.
     */
    private function zumDatenfluss(string $s): string
    {
        return $this->ReadPropertyBoolean('Latin1Datenfluss') ? mb_convert_encoding($s, 'UTF-8', 'ISO-8859-1') : $s;
    }

    private function vomDatenfluss(string $s): string
    {
        return $this->ReadPropertyBoolean('Latin1Datenfluss') ? mb_convert_encoding($s, 'ISO-8859-1', 'UTF-8') : $s;
    }

    // ------------------------------------------------------------------
    // Kacheln 2: Optionen, Zustaende, Trend, Energie, Kalender
    // (docs/schnittstelle-kacheln-2.md, docs/energie-kacheln.md)
    // ------------------------------------------------------------------

    /** Spalte "Optionen" (JSON-Text) als Array; leer/ungueltig -> []. */
    private function optionen(array $k): array
    {
        $roh = $k['Optionen'] ?? '';
        if (is_array($roh)) {
            return $roh;
        }
        if (!is_string($roh) || $roh === '') {
            return [];
        }
        $o = json_decode($roh, true);
        return is_array($o) ? $o : [];
    }

    /**
     * Zusatzfelder einer Kachel in <topic>/config: z2, trend, tap, energie, diagramm, kalender, kamera, spotify, werte,
     * wetter, rollo, heizung, seite.
     */
    private function konfigZusatz(array $eintrag, array $k): array
    {
        $o = $this->optionen($k);
        $typ = (string) ($k['Typ'] ?? '');

        $z2 = is_string($o['zeile2'] ?? null) ? $o['zeile2'] : '';
        if ($z2 !== '') {
            $eintrag['z2'] = $z2;
        }
        $trend = $this->trendStunden($k);
        if ($trend > 0) {
            $eintrag['trend'] = $trend;
        }
        $skript = (int) ($k['Skript'] ?? 0);
        if ($typ === 'frei' && $skript > 0 && IPS_ScriptExists($skript)) {
            $eintrag['tap'] = true;
        }

        if ($typ === 'energie') {
            $e = is_array($o['energie'] ?? null) ? $o['energie'] : [];
            $quellen = $this->quellen($o);
            // nur belegte Rollen (docs/schnittstelle-kacheln-3.md 2); Haus auch, wenn berechenbar
            $rollen = [];
            foreach ($quellen as $rolle => $q) {
                if ($q['vid'] <= 0) {
                    continue;
                }
                $r = ['r' => $rolle, 'f' => $q['farbe']];
                if ($q['name'] !== '') {
                    $r['n'] = $q['name'];
                }
                $rollen[] = $r;
            }
            if ($this->hausErgaenzen($quellen)) {
                $h = $quellen['haus'] ?? null;
                $r = ['r' => 'haus', 'f' => $h !== null ? $h['farbe'] : -1];
                if ($h !== null && $h['name'] !== '') {
                    $r['n'] = $h['name'];
                }
                $rollen[] = $r;
            }
            // CO2-frei: per Haken abwaehlbar, nur wenn ein Hausverbrauch bekannt/berechenbar ist
            if ($this->co2Zeigen($e, $quellen)) {
                $rollen[] = ['r' => 'co2', 'f' => -1];
            }
            $eintrag['energie'] = [
                'modus'      => ($e['modus'] ?? '') === 'tag' ? 'tag' : 'leistung',
                'umschalten' => !empty($e['umschalten']),
                'rollen'     => $rollen,
            ];
        } elseif ($typ === 'balken' || $typ === 'linie') {
            $d = $this->diagrammOptionen($k);
            $reihen = [];
            foreach ($this->diagrammBelegt($d) as $r) {
                $reihen[] = ['n' => $r['name'], 'f' => $r['farbe']];
            }
            $eintrag['diagramm'] = [
                'art'       => $typ,
                'gestapelt' => $typ === 'balken' && $d['gestapelt'],
                'legende'   => $d['legende'],
                'reihen'    => $reihen,
            ];
        } elseif ($typ === 'kalender') {
            $kal = is_array($o['kalender'] ?? null) ? $o['kalender'] : [];
            $eintrag['kalender'] = ['max' => max(1, min(20, (int) ($kal['max'] ?? 6)))];
        } elseif ($typ === 'kamera') {
            $kam = $this->kameraOptionen($o);
            $eintrag['kamera'] = [
                'pfad'      => $this->hookPfad() . '?kamera=' . (int) $eintrag['id'] . '&k=' . $this->kameraToken(),
                'port'      => $this->webPort(),
                'intervall' => $kam['intervall'],
                'voll'      => $kam['vollbild_intervall'],
            ];
        } elseif ($typ === 'spotify') {
            // kacheln-4 7: Cover-Pfad mit Token (fehlt bei cover = false), Port des WebServers
            $sp = $this->spotifyOptionen($o);
            $eintrag['spotify'] = [];
            if ($sp['cover']) {
                $eintrag['spotify']['cover'] = $this->hookPfad() . '?cover=' . (int) $eintrag['id'] . '&k=' . $this->kameraToken();
            }
            $eintrag['spotify']['port'] = $this->webPort();
            $eintrag['spotify']['fav'] = 0;
        } elseif ($typ === 'spotify_fav') {
            $eintrag['spotify'] = ['fav' => 1];
        } elseif ($typ === 'werte') {
            // nur belegte Reihen, Index in "r" = Index im Paket werte/<id> (kacheln-5 3)
            $reihen = [];
            foreach ($this->werteBelegt($k) as $r) {
                $reihen[] = ['n' => $r['name'], 's' => $r['symbol'], 'f' => $r['farbe']];
            }
            $eintrag['werte'] = ['r' => $reihen];
        } elseif ($typ === 'wetter') {
            // kacheln-6 3: nur die Anzahl Tage (0 = nur "jetzt")
            $eintrag['wetter'] = ['tage' => $this->wetterOptionen($o)['tage']];
        } elseif ($typ === 'rollo') {
            // kacheln-7 2.2: ohne Steuerung zeigt das Display die Pfeile ausgegraut
            $eintrag['rollo'] = ['steuerbar' => $this->rolloSteuerbar($this->rolloOptionen($o))];
        } elseif ($typ === 'heizung') {
            // kacheln-7 3.2: Bereich des Drehreglers (Editor-Feld, sonst Profil/Darstellung, sonst 5/30/0,5)
            $h = $this->heizungOptionen($o);
            $bereich = $this->heizungBereich($h);
            $eintrag['heizung'] = [
                'min'       => $bereich['min'],
                'max'       => $bereich['max'],
                'schritt'   => $bereich['schritt'],
                'steuerbar' => $this->heizungSteuerbar($h),
                'ist'       => $h['ist'] > 0 && IPS_VariableExists($h['ist']),
            ];
        } elseif ($typ === 'seite') {
            // kacheln-7 4: Kacheltext leer -> Name der Zielseite
            $ziel = $this->seiteZiel($o);
            $eintrag['seite'] = ['ziel' => $ziel];
            if ((string) ($eintrag['text'] ?? '') === '') {
                $seiten = json_decode($this->ReadPropertyString('Seiten'), true);
                $eintrag['text'] = is_array($seiten) && is_array($seiten[$ziel] ?? null)
                    ? (string) ($seiten[$ziel]['Name'] ?? '') : '';
            }
        }
        return $eintrag;
    }

    /** Berechnetes Haus ergaenzen? Nur ohne Haus-Variable und wenn aus belegten Rollen berechenbar (kacheln-3 Abschn. 2). */
    /** CO2-Kreis zeigen? Haken "co2" (Standard an) und Hausverbrauch vorhanden/berechenbar. */
    private function co2Zeigen(array $e, array $quellen): bool
    {
        if (array_key_exists('co2', $e) && empty($e['co2'])) {
            return false;
        }
        foreach (['haus', 'pv', 'netz', 'netz_bezug', 'netz_einsp', 'akku', 'akku_laden', 'akku_entladen'] as $r) {
            if (($quellen[$r]['vid'] ?? 0) > 0) {
                return true;
            }
        }
        return false;
    }

    private function hausErgaenzen(array $quellen): bool
    {
        if (isset($quellen['haus']) && $quellen['haus']['vid'] > 0) {
            return false;   // schon als belegte Rolle enthalten
        }
        foreach (self::HAUS_AUS as $rolle) {
            if (isset($quellen[$rolle]) && $quellen[$rolle]['vid'] > 0) {
                return true;
            }
        }
        return false;
    }

    /** Trend, Energie, Diagramm, Kalender, Spotify, Werte, Wetter und Heizung einer Kachel senden (nach config bzw. per Timer). */
    private function zusatzSenden(int $id, array $k, bool $erzwingen): void
    {
        $this->trendSenden($id, $k, $erzwingen);
        switch ((string) ($k['Typ'] ?? '')) {
            case 'energie':
                $this->energieSenden($id, $k, $erzwingen);
                break;
            case 'balken':
            case 'linie':
                $this->diagrammSenden($id, $k, $erzwingen);
                break;
            case 'kalender':
                $this->kalenderSenden($id, $k);
                break;
            case 'spotify':
            case 'spotify_fav':
                $this->spotifyKachelSenden($id, $k, $erzwingen);
                break;
            case 'werte':
                $this->werteSenden($id, $k, $erzwingen);
                break;
            case 'wetter':
                $this->wetterSenden($id, $k, $erzwingen);
                break;
            case 'heizung':
                $this->heizungSenden($id, $k, $erzwingen);
                break;
        }
    }

    // ---- Timer -------------------------------------------------------

    /** Millisekunden bis zur naechsten 5-Minuten-Grenze + 5 s (trifft damit auch die volle Stunde). */
    private function bisTakt5(): int
    {
        return (300 - time() % 300 + 5) * 1000;
    }

    /** Millisekunden bis Mitternacht + 5 s. */
    private function bisMitternacht(): int
    {
        $ms = ((int) strtotime('tomorrow 00:00') - time() + 5) * 1000;
        return max(1000, $ms);
    }

    private function timerSetzen(): void
    {
        $takt5 = false;
        $mitternacht = false;
        foreach ($this->kacheln() as $k) {
            $typ = (string) ($k['Typ'] ?? '');
            $o = $this->optionen($k);
            $trend = is_array($o['trend'] ?? null) ? (int) ($o['trend']['stunden'] ?? 0) : 0;
            if (($trend > 0 && (int) ($k['Variable'] ?? 0) > 0) || $typ === 'energie' || $typ === 'balken'
                || $typ === 'linie') {
                $takt5 = true;
            }
            if ($typ === 'kalender') {
                $mitternacht = true;
            }
        }
        $this->SetTimerInterval('Takt5', $takt5 ? $this->bisTakt5() : 0);
        $this->SetTimerInterval('Mitternacht', $mitternacht ? $this->bisMitternacht() : 0);
        $this->SetTimerInterval('EnergieTakt', 0);

        // Spotify: jede genutzte Instanz in 2 s erstmals abfragen, danach plant spotifyTakt() selbst
        $faellig = [];
        foreach (array_keys($this->spotifyNutzung($this->kacheln())) as $inst) {
            $faellig[(string) $inst] = microtime(true) + 2.0;
        }
        $this->SetBuffer('SpotifyFaellig', (string) json_encode((object) $faellig));
        $this->SetBuffer('SpotifyFrisch', '{}');
        $this->spotifyTimerSetzen();
    }

    /** Alle 5 min: Trends (nur geaenderte), Diagramme, Energie im Modus "tag". */
    private function takt5(): void
    {
        $this->SetTimerInterval('Takt5', $this->bisTakt5());
        if (!$this->HasActiveParent()) {
            return;
        }
        foreach ($this->kacheln() as $id => $k) {
            $this->trendSenden($id, $k, false);
            $typ = (string) ($k['Typ'] ?? '');
            if ($typ === 'balken' || $typ === 'linie') {
                $this->diagrammSenden($id, $k, false);
            } elseif ($typ === 'energie' && $this->energieModus($id, $k) === 'tag') {
                $this->energieSenden($id, $k, false);
            }
        }
    }

    /** 1-s-Takt (nur nach VM_UPDATE einer Energie-Quelle aktiv): vorgemerkte Energie-Kacheln senden. */
    private function energieTakt(): void
    {
        $this->SetTimerInterval('EnergieTakt', 0);
        $offen = json_decode($this->GetBuffer('EnergieOffen'), true);
        $this->SetBuffer('EnergieOffen', '[]');
        if (!is_array($offen) || count($offen) === 0 || !$this->HasActiveParent()) {
            return;
        }
        $liste = $this->kacheln();
        foreach ($offen as $id) {
            $id = (int) $id;
            if (isset($liste[$id]) && (string) ($liste[$id]['Typ'] ?? '') === 'energie') {
                $this->energieSenden($id, $liste[$id], false);
            }
        }
    }

    /** Mitternacht: Kalender neu senden (Tageswechsel "Heute/Morgen"). */
    private function mitternacht(): void
    {
        $this->SetTimerInterval('Mitternacht', $this->bisMitternacht());
        foreach ($this->kacheln() as $id => $k) {
            if ((string) ($k['Typ'] ?? '') === 'kalender') {
                $this->kalenderSenden($id, $k);
            }
        }
    }

    // ---- Zustandsregeln (2.2) ------------------------------------------

    /** Erste passende Regel (hoechstens MAX_ZUSTAENDE werden geprueft) oder null. */
    private function zustandFinden(array $regeln, $wert): ?array
    {
        foreach (array_slice(array_values($regeln), 0, self::MAX_ZUSTAENDE) as $r) {
            if (is_array($r) && $this->zustandPasst($r, $wert)) {
                return $r;
            }
        }
        return null;
    }

    private function zustandPasst(array $r, $wert): bool
    {
        $op = is_string($r['op'] ?? null) ? $r['op'] : '';
        $soll = is_scalar($r['wert'] ?? null) ? trim((string) $r['wert']) : '';
        if ($op === '*') {
            return true;
        }
        if ($op === '=' || $op === '!=') {
            $gleich = $this->zustandGleich($wert, $soll);
            return $op === '=' ? $gleich : !$gleich;
        }
        if (!in_array($op, ['<', '<=', '>', '>='], true)) {
            return false;
        }
        if (is_bool($wert)) {
            $ist = $wert ? 1.0 : 0.0;
        } elseif (is_numeric($wert)) {
            $ist = (float) $wert;
        } else {
            return false;
        }
        $sollZahl = $this->zahlAusText($soll);
        if ($sollZahl === null) {
            return false;
        }
        switch ($op) {
            case '<':
                return $ist < $sollZahl;
            case '<=':
                return $ist <= $sollZahl;
            case '>':
                return $ist > $sollZahl;
            default:
                return $ist >= $sollZahl;
        }
    }

    /** Gleichheit: Bool ("true"/"false"/"1"/"0"), Zahl numerisch, Text ohne Gross-/Kleinschreibung. */
    private function zustandGleich($wert, string $soll): bool
    {
        if (is_bool($wert)) {
            $s = strtolower($soll);
            if ($s === 'true' || $s === '1') {
                return $wert === true;
            }
            if ($s === 'false' || $s === '0') {
                return $wert === false;
            }
            return false;
        }
        if (is_int($wert) || is_float($wert)) {
            $z = $this->zahlAusText($soll);
            return $z !== null && abs((float) $wert - $z) < 1e-9;
        }
        if (!is_scalar($wert)) {
            return false;
        }
        return mb_strtolower(trim((string) $wert), 'UTF-8') === mb_strtolower($soll, 'UTF-8');
    }

    /** Zahl aus Text mit Komma oder Punkt, sonst null. */
    private function zahlAusText(string $t): ?float
    {
        $t = str_replace(',', '.', trim($t));
        return is_numeric($t) ? (float) $t : null;
    }

    // ---- Archiv und Trend (2.3, 3.2, 4.3) -----------------------------

    /** ID des Archive Control (0 = keins). */
    private function archivID(): int
    {
        try {
            $ids = @IPS_GetInstanceListByModuleID(self::ARCHIV_MODUL);
        } catch (Throwable $e) {
            return 0;
        }
        return is_array($ids) && count($ids) > 0 ? (int) $ids[0] : 0;
    }

    private function istArchiviert(int $vid): bool
    {
        $archiv = $this->archivID();
        if ($archiv === 0 || $vid <= 0 || !IPS_VariableExists($vid)) {
            return false;
        }
        try {
            return (bool) @AC_GetLoggingStatus($archiv, $vid);
        } catch (Throwable $e) {
            return false;
        }
    }

    /** Wirksamer Trend-Zeitraum einer Kachel (0 = aus/nicht moeglich). */
    private function trendStunden(array $k): int
    {
        $o = $this->optionen($k);
        $s = is_array($o['trend'] ?? null) ? (int) ($o['trend']['stunden'] ?? 0) : 0;
        if ($s <= 0 || !in_array($s, self::TREND_STUNDEN, true)) {
            return 0;
        }
        $vid = (int) ($k['Variable'] ?? 0);
        if ($vid <= 0 || !IPS_VariableExists($vid)) {
            return 0;
        }
        if ((int) IPS_GetVariable($vid)['VariableType'] === VARIABLETYPE_STRING) {
            return 0;
        }
        return $this->istArchiviert($vid) ? $s : 0;
    }

    /**
     * Gemeinsame Trend-Berechnung fuer MQTT und ?api=verlauf:
     * 48 Punkte (Mittelwert je Intervall, leer = letzter bekannter Wert), normiert 0-1000.
     * Rueckgabe ['p' => int[48], 'min' => Text, 'max' => Text] oder null ($fehler gesetzt).
     */
    private function trendDaten(int $vid, int $stunden, string &$fehler): ?array
    {
        $fehler = '';
        if ($stunden <= 0 || !in_array($stunden, self::TREND_STUNDEN, true)) {
            $fehler = 'Ungültiger Zeitraum';
            return null;
        }
        if ($vid <= 0 || !IPS_VariableExists($vid)) {
            $fehler = 'Variable gibt es nicht';
            return null;
        }
        if ((int) IPS_GetVariable($vid)['VariableType'] === VARIABLETYPE_STRING) {
            $fehler = 'Variable ist keine Zahl';
            return null;
        }
        if (!$this->istArchiviert($vid)) {
            $fehler = 'Variable wird nicht archiviert';
            return null;
        }
        $archiv = $this->archivID();
        $n = self::TREND_PUNKTE;
        $ende = time();
        $start = $ende - $stunden * 3600;
        $schritt = ($ende - $start) / $n;
        $vorher = null;
        try {
            if ($stunden <= 6) {
                $roh = AC_GetLoggedValues($archiv, $vid, $start, $ende, 0);
                $feld = 'Value';
                $davor = AC_GetLoggedValues($archiv, $vid, 0, $start - 1, 1);
                if (is_array($davor) && isset($davor[0]['Value']) && is_scalar($davor[0]['Value'])) {
                    $vorher = (float) $davor[0]['Value'];
                }
            } else {
                $roh = AC_GetAggregatedValues($archiv, $vid, 0, $start, $ende, 0);
                $feld = 'Avg';
            }
        } catch (Throwable $e) {
            $fehler = 'Archivabfrage fehlgeschlagen: ' . $e->getMessage();
            return null;
        }
        $summe = array_fill(0, $n, 0.0);
        $anzahl = array_fill(0, $n, 0);
        foreach (is_array($roh) ? $roh : [] as $s) {
            if (!is_array($s) || !isset($s['TimeStamp'], $s[$feld]) || !is_scalar($s[$feld])) {
                continue;
            }
            $i = (int) floor(((int) $s['TimeStamp'] - $start) / $schritt);
            $i = max(0, min($n - 1, $i));
            $summe[$i] += (float) $s[$feld];
            $anzahl[$i]++;
        }
        $letzter = $vorher;
        if ($letzter === null) {
            for ($i = 0; $i < $n; $i++) {
                if ($anzahl[$i] > 0) {
                    $letzter = $summe[$i] / $anzahl[$i];
                    break;
                }
            }
        }
        if ($letzter === null) {
            $fehler = 'Keine Archivdaten im Zeitraum';
            return null;
        }
        $werte = [];
        for ($i = 0; $i < $n; $i++) {
            if ($anzahl[$i] > 0) {
                $letzter = $summe[$i] / $anzahl[$i];
            }
            $werte[] = $letzter;
        }
        $min = min($werte);
        $max = max($werte);
        $p = [];
        foreach ($werte as $w) {
            $p[] = $max > $min ? (int) round(($w - $min) / ($max - $min) * 1000) : 500;
        }
        return ['p' => $p, 'min' => $this->zahlText($vid, $min), 'max' => $this->zahlText($vid, $max)];
    }

    /** <topic>/trend/<id> (nicht retained); ohne $erzwingen nur bei geaenderten Punkten. */
    private function trendSenden(int $id, array $k, bool $erzwingen): void
    {
        $stunden = $this->trendStunden($k);
        if ($stunden <= 0) {
            return;
        }
        $fehler = '';
        $t = $this->trendDaten((int) ($k['Variable'] ?? 0), $stunden, $fehler);
        if ($t === null) {
            $this->SendDebug('Trend', 'Kachel ' . $id . ': ' . $fehler, 0);
            return;
        }
        $json = (string) json_encode(['v' => 1, 'h' => $stunden, 'p' => $t['p'], 'min' => $t['min'], 'max' => $t['max']],
            JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Trend_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Trend_' . $id, $hash);
        $this->veroeffentlichen('trend/' . $id, $json, false);
    }

    /** Zahl mit Nachkommastellen und Suffix des Profils/der Darstellung, z. B. "18,2 °C". */
    private function zahlText(int $vid, float $w): string
    {
        $stellen = 0;
        $suffix = '';
        try {
            $info = $this->variablenInfo($vid);
            $stellen = $info['vtyp'] === VARIABLETYPE_FLOAT ? 1 : 0;
            if ($info['profil'] !== '' && IPS_VariableProfileExists($info['profil'])) {
                $profil = IPS_GetVariableProfile($info['profil']);
                if (isset($profil['Digits'])) {
                    $stellen = (int) $profil['Digits'];
                }
            }
            $suffix = trim((string) $info['suffix']);
        } catch (Throwable $e) {
            // ohne Profil
        }
        $t = number_format($w, max(0, min(4, $stellen)), ',', '.');
        return $suffix === '' ? $t : $t . ' ' . $suffix;
    }

    // ---- Energie und Balken (2.4, 4.4; energie-kacheln.md 2.2/2.3) ----

    /** Faktor auf Basiseinheit (W, Wh, Liter) aus der Einheit. */
    private function einheitFaktor(string $einheit): float
    {
        return in_array($einheit, ['kW', 'kWh', 'm3', 'm³'], true) ? 1000.0 : 1.0;
    }

    /**
     * Quellen aus optionen.energie.quellen, je Rolle (erste gewinnt):
     * ['vid','art','einheit','faktor','umkehren','farbe','name']
     */
    private function quellen(array $o): array
    {
        $e = $o['energie'] ?? null;
        if (!is_array($e) || !is_array($e['quellen'] ?? null)) {
            return [];
        }
        $erg = [];
        foreach ($e['quellen'] as $q) {
            if (!is_array($q)) {
                continue;
            }
            $rolle = is_string($q['rolle'] ?? null) ? $q['rolle'] : '';
            if (!in_array($rolle, self::ENERGIE_ROLLEN, true) || isset($erg[$rolle])) {
                continue;
            }
            $einheit = is_string($q['einheit'] ?? null) ? $q['einheit'] : '';
            $faktor = isset($q['faktor']) && is_numeric($q['faktor']) ? (float) $q['faktor'] : $this->einheitFaktor($einheit);
            $art = is_string($q['art'] ?? null) ? $q['art'] : '';
            if (!in_array($art, self::ENERGIE_ARTEN, true)) {
                if (in_array($einheit, ['Wh', 'kWh', 'm3', 'm³', 'l'], true)) {
                    $art = 'zaehler';
                } elseif ($einheit === '%') {
                    $art = 'wert';
                } else {
                    $art = 'leistung';
                }
            }
            $farbe = isset($q['farbe']) && is_numeric($q['farbe']) ? (int) $q['farbe'] : -1;
            $erg[$rolle] = [
                'vid'      => max(0, isset($q['variable']) && is_numeric($q['variable']) ? (int) $q['variable'] : 0),
                'art'      => $art,
                'einheit'  => $einheit,
                'faktor'   => is_finite($faktor) ? $faktor : 1.0,
                'umkehren' => !empty($q['umkehren']),
                'farbe'    => $farbe < 0 ? -1 : ($farbe & 0xFFFFFF),
                'name'     => is_string($q['name'] ?? null) ? $q['name'] : '',
            ];
        }
        return $erg;
    }

    /** Aktueller Modus einer Energie-Kachel (per Antippen umgeschaltet oder aus den Optionen). */
    private function energieModus(int $id, array $k): string
    {
        $b = $this->GetBuffer('Modus_' . $id);
        if ($b === 'leistung' || $b === 'tag') {
            return $b;
        }
        $e = $this->optionen($k)['energie'] ?? [];
        return is_array($e) && ($e['modus'] ?? '') === 'tag' ? 'tag' : 'leistung';
    }

    /** Momentanwert einer Rolle in W (bzw. %/l/h) mit Faktor und Vorzeichen; Zaehler/fehlend -> null. */
    private function jetzt(array $quellen, string $rolle): ?float
    {
        $q = $quellen[$rolle] ?? null;
        if ($q === null || $q['vid'] <= 0 || $q['art'] === 'zaehler' || !IPS_VariableExists($q['vid'])) {
            return null;
        }
        try {
            $w = @GetValue($q['vid']);
        } catch (Throwable $e) {
            return null;
        }
        if (!is_numeric($w) && !is_bool($w)) {
            return null;
        }
        $f = (float) $w * $q['faktor'];
        if ($q['umkehren']) {
            $f = -$f;
        }
        return is_finite($f) ? $f : null;
    }

    /**
     * Stundenwerte von heute (Index = Stunde 0-23) in Wh bzw. Liter, getrennt nach Vorzeichen:
     * ['pos' => float[24], 'neg' => float[24]]. Quelle: AC_GetAggregatedValues Stufe 0.
     * Zaehler (Aggregation Zaehler): Avg = Verbrauch je Stunde; Zaehler mit Standard-Aggregation:
     * Rueckfall Max je Stunde minus Stand davor. Leistung: Avg x Dauer / 3600.
     * null = Variable fehlt oder wird nicht archiviert.
     */
    private function stundenReihe(array $q): ?array
    {
        $vid = $q['vid'];
        if ($q['art'] === 'wert' || !$this->istArchiviert($vid)) {
            return null;
        }
        $archiv = $this->archivID();
        $heute0 = (int) strtotime('today 00:00');
        $jetzt = time();
        $erg = ['pos' => array_fill(0, 24, 0.0), 'neg' => array_fill(0, 24, 0.0)];
        try {
            $daten = AC_GetAggregatedValues($archiv, $vid, 0, $heute0, $jetzt, 0);
        } catch (Throwable $e) {
            $this->SendDebug('Energie', 'Archiv ' . $vid . ': ' . $e->getMessage(), 0);
            return null;
        }
        if (!is_array($daten)) {
            return null;
        }
        $daten = array_reverse($daten);   // aelteste zuerst

        if ($q['art'] === 'zaehler') {
            $istZaehler = false;
            try {
                $istZaehler = (int) @AC_GetAggregationType($archiv, $vid) === 1;
            } catch (Throwable $e) {
                $istZaehler = false;
            }
            $vorher = null;
            if (!$istZaehler) {
                $this->SendDebug('Energie', 'Variable ' . $vid . ' ist nicht als Zähler archiviert (Rückfall über Min/Max)', 0);
                try {
                    $letzte = AC_GetLoggedValues($archiv, $vid, 0, $heute0 - 1, 1);
                    if (is_array($letzte) && isset($letzte[0]['Value']) && is_numeric($letzte[0]['Value'])) {
                        $vorher = (float) $letzte[0]['Value'];
                    }
                } catch (Throwable $e) {
                    $vorher = null;
                }
            }
            foreach ($daten as $s) {
                if (!is_array($s) || !isset($s['TimeStamp']) || (int) $s['TimeStamp'] < $heute0) {
                    continue;
                }
                $std = (int) date('G', (int) $s['TimeStamp']);
                if ($istZaehler) {
                    $erg['pos'][$std] += max(0.0, (float) ($s['Avg'] ?? 0)) * $q['faktor'];
                    continue;
                }
                $max = (float) ($s['Max'] ?? 0);
                if ($vorher === null) {
                    $vorher = (float) ($s['Min'] ?? $max);
                }
                $d = $max - $vorher;
                if ($d > 0) {
                    $erg['pos'][$std] += $d * $q['faktor'];
                }
                $vorher = $max;
            }
            return $erg;
        }

        // Leistung: Energie je Stunde = Mittelwert x Dauer
        foreach ($daten as $s) {
            if (!is_array($s) || !isset($s['TimeStamp']) || (int) $s['TimeStamp'] < $heute0) {
                continue;
            }
            $ts = (int) $s['TimeStamp'];
            $dauer = (int) ($s['Duration'] ?? 3600);
            if ($dauer <= 0) {
                $dauer = 3600;
            }
            $dauer = min($dauer, max(0, $jetzt - $ts));
            $wh = (float) ($s['Avg'] ?? 0) * $dauer / 3600 * $q['faktor'];
            if ($q['umkehren']) {
                $wh = -$wh;
            }
            if (!is_finite($wh)) {
                continue;
            }
            $std = (int) date('G', $ts);
            if ($wh >= 0) {
                $erg['pos'][$std] += $wh;
            } else {
                $erg['neg'][$std] -= $wh;
            }
        }
        return $erg;
    }

    /** Stundenreihe einer Rolle (mit Zwischenspeicher je Berechnung); null = nicht vorhanden. */
    private function reihe(array $quellen, string $rolle, array &$cache): ?array
    {
        if (!isset($quellen[$rolle]) || $quellen[$rolle]['vid'] <= 0) {
            return null;
        }
        if (!array_key_exists($rolle, $cache)) {
            $cache[$rolle] = $this->stundenReihe($quellen[$rolle]);
        }
        return $cache[$rolle];
    }

    /** Tagessumme einer Rolle ('pos' oder 'neg') in Wh bzw. Liter; null = nicht vorhanden. */
    private function tagWert(array $quellen, string $rolle, string $teil, array &$cache): ?float
    {
        $r = $this->reihe($quellen, $rolle, $cache);
        return $r === null ? null : (float) array_sum($r[$teil]);
    }

    /** Paket fuer Typ "energie" (Modus leistung/tag, energie-kacheln.md 2.2); Feld "modus" zusaetzlich. */
    private function energiePaket(array $k, string $modus): array
    {
        $o = $this->optionen($k);
        $q = $this->quellen($o);
        $co2 = $this->co2Zeigen(is_array($o['energie'] ?? null) ? $o['energie'] : [], $q);
        $p = ['v' => 1, 'ts' => time(), 'modus' => $modus];
        $rund = fn (float $f): int => (int) round($f);

        if ($modus === 'tag') {
            $c = [];
            $pv = $this->tagWert($q, 'pv', 'pos', $c);
            $bezug = $this->tagWert($q, 'netz_bezug', 'pos', $c) ?? $this->tagWert($q, 'netz', 'pos', $c);
            $einsp = $this->tagWert($q, 'netz_einsp', 'pos', $c) ?? $this->tagWert($q, 'netz', 'neg', $c);
            $laden = $this->tagWert($q, 'akku_laden', 'pos', $c) ?? $this->tagWert($q, 'akku', 'neg', $c);
            $entl = $this->tagWert($q, 'akku_entladen', 'pos', $c) ?? $this->tagWert($q, 'akku', 'pos', $c);
            $haus = $this->tagWert($q, 'haus', 'pos', $c);
            if ($haus === null && ($pv !== null || $bezug !== null || $einsp !== null || $laden !== null || $entl !== null)) {
                $haus = max(0.0, ($bezug ?? 0.0) + ($pv ?? 0.0) - ($einsp ?? 0.0) + ($entl ?? 0.0) - ($laden ?? 0.0));
            }
            $gas = $this->tagWert($q, 'gas', 'pos', $c);
            $wasser = $this->tagWert($q, 'wasser', 'pos', $c);
            foreach (['pv' => $pv, 'bezug' => $bezug, 'einsp' => $einsp, 'laden' => $laden, 'entl' => $entl,
                'haus' => $haus, 'gas' => $gas, 'wasser' => $wasser] as $feld => $w) {
                if ($w !== null) {
                    $p[$feld] = $rund($w);
                }
            }
            if ($haus !== null) {
                $pvDirekt = max(0.0, ($pv ?? 0.0) - ($einsp ?? 0.0) - ($laden ?? 0.0));
                if ($co2) {
                    $p['co2'] = $haus > 0 ? max(0, min(100, $rund(($pvDirekt + ($entl ?? 0.0)) / $haus * 100))) : 0;
                }
                $p['r'] = [$rund($bezug ?? 0.0), $rund($pvDirekt), $rund($entl ?? 0.0)];
            }
            return $p;
        }

        // Modus leistung: Momentanwerte; Netz + = Bezug, Akku + = Entladen
        $pv = $this->jetzt($q, 'pv');
        $netz = $this->jetzt($q, 'netz');
        if ($netz === null) {
            $b = $this->jetzt($q, 'netz_bezug');
            $e = $this->jetzt($q, 'netz_einsp');
            if ($b !== null || $e !== null) {
                $netz = abs($b ?? 0.0) - abs($e ?? 0.0);
            }
        }
        $akku = $this->jetzt($q, 'akku');
        if ($akku === null) {
            $en = $this->jetzt($q, 'akku_entladen');
            $la = $this->jetzt($q, 'akku_laden');
            if ($en !== null || $la !== null) {
                $akku = abs($en ?? 0.0) - abs($la ?? 0.0);
            }
        }
        $soc = $this->jetzt($q, 'akku_soc');
        $haus = $this->jetzt($q, 'haus');
        if ($haus === null && ($pv !== null || $netz !== null || $akku !== null)) {
            $haus = max(0.0, ($netz ?? 0.0) + ($pv ?? 0.0) + ($akku ?? 0.0));
        }
        $gas = $this->jetzt($q, 'gas');
        $wasser = $this->jetzt($q, 'wasser');
        foreach (['pv' => $pv, 'netz' => $netz, 'akku' => $akku, 'soc' => $soc, 'haus' => $haus,
            'gas' => $gas, 'wasser' => $wasser] as $feld => $w) {
            if ($w !== null) {
                $p[$feld] = $rund($w);
            }
        }
        if ($haus !== null) {
            $pvDirekt = max(0.0, ($pv ?? 0.0) - max(0.0, -($netz ?? 0.0)) - max(0.0, -($akku ?? 0.0)));
            $akkuEntl = max(0.0, $akku ?? 0.0);
            if ($co2) {
                $p['co2'] = $haus > 0 ? max(0, min(100, $rund(($pvDirekt + $akkuEntl) / $haus * 100))) : 0;
            }
            $p['r'] = [$rund(max(0.0, $netz ?? 0.0)), $rund($pvDirekt), $rund($akkuEntl)];
        }
        return $p;
    }

    /** Aenderung gross genug? (Schwelle bzw. 2 %, groesserer Wert gilt; SoC/CO2 ab 1 %; sonst nach 30 s) */
    private function energieGeaendert(array $alt, array $neu, float $schwelle): bool
    {
        foreach (['pv', 'netz', 'akku', 'soc', 'haus', 'gas', 'wasser', 'co2'] as $f) {
            $a = $alt[$f] ?? null;
            $b = $neu[$f] ?? null;
            if ($a === null && $b === null) {
                continue;
            }
            if ($a === null || $b === null) {
                return true;
            }
            $diff = abs((float) $b - (float) $a);
            $grenze = ($f === 'soc' || $f === 'co2') ? 1.0 : max($schwelle, 0.02 * abs((float) $b));
            if ($diff > 0 && $diff >= $grenze) {
                return true;
            }
        }
        // Lebenszeichen: kleine Aenderungen spaetestens nach 30 s
        if (time() - (int) ($alt['ts'] ?? 0) >= 30) {
            unset($alt['ts'], $neu['ts']);
            return json_encode($alt) !== json_encode($neu);
        }
        return false;
    }

    /** <topic>/energie/<id> fuer Typ "energie": leistung nicht retained (gedrosselt), tag retained. */
    private function energieSenden(int $id, array $k, bool $erzwingen): void
    {
        $modus = $this->energieModus($id, $k);
        if (!$erzwingen && $modus === 'tag' && time() - (int) $this->GetBuffer('EnergieZeit_' . $id) < 60) {
            return;   // Archivabfragen hoechstens 1/min
        }
        $this->SetBuffer('EnergieZeit_' . $id, (string) time());
        $paket = $this->energiePaket($k, $modus);
        $alt = json_decode($this->GetBuffer('Energie_' . $id), true);
        if (!$erzwingen && is_array($alt) && ($alt['modus'] ?? '') === $modus) {
            if ($modus === 'tag') {
                $a = $alt;
                $b = $paket;
                unset($a['ts'], $b['ts']);
                if (json_encode($a) === json_encode($b)) {
                    return;
                }
            } else {
                $e = $this->optionen($k)['energie'] ?? [];
                $schwelle = is_array($e) && isset($e['schwelle_w']) && is_numeric($e['schwelle_w'])
                    ? max(0.0, (float) $e['schwelle_w']) : 10.0;
                if (!$this->energieGeaendert($alt, $paket, $schwelle)) {
                    return;
                }
            }
        }
        $json = (string) json_encode($paket, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
        $this->SetBuffer('Energie_' . $id, $json);
        $this->veroeffentlichen('energie/' . $id, $json, $modus === 'tag');
    }

    // ---- Diagramme balken/linie (docs/schnittstelle-kacheln-3.md 3) -----

    /** Archiv-Status einer Variable: [archiviert, Aggregation "Zaehler"] (Archiv-ID vom Aufrufer). */
    private function archivStatus(int $archiv, int $vid): array
    {
        if ($archiv <= 0 || $vid <= 0 || !IPS_VariableExists($vid)) {
            return [false, false];
        }
        try {
            $archiviert = (bool) @AC_GetLoggingStatus($archiv, $vid);
            $zaehler = $archiviert && (int) @AC_GetAggregationType($archiv, $vid) === 1;
        } catch (Throwable $e) {
            return [false, false];
        }
        return [$archiviert, $zaehler];
    }

    /** Alte Balken-Kachel (optionen.energie): Quellen -> Reihen (max. 4, nur belegte), Rolle -> Name. */
    private function diagrammAusEnergie(array $e): array
    {
        $reihen = [];
        foreach ($this->quellen(['energie' => $e]) as $rolle => $q) {
            if ($q['vid'] <= 0) {
                continue;
            }
            if (count($reihen) >= self::MAX_REIHEN) {
                break;
            }
            $reihen[] = [
                'variable' => $q['vid'],
                'name'     => $q['name'] !== '' ? $q['name'] : (self::ROLLEN_NAMEN[$rolle] ?? (string) $rolle),
                'farbe'    => $q['farbe'],
                'art'      => $q['art'] === 'zaehler' ? 'zaehler' : 'wert',
            ];
        }
        return [
            'zeitraum'  => 'heute',
            'gestapelt' => ($e['ansicht'] ?? 'strom') !== 'einfach' && count($reihen) > 1,
            'legende'   => true,
            'reihen'    => $reihen,
        ];
    }

    /** Optionen einer Kachel; alte Balken-Kacheln mit optionen.energie bekommen optionen.diagramm. */
    private function optionenMigriert(array $k): array
    {
        $o = $this->optionen($k);
        if ((string) ($k['Typ'] ?? '') === 'balken' && !is_array($o['diagramm'] ?? null) && is_array($o['energie'] ?? null)) {
            $o['diagramm'] = $this->diagrammAusEnergie($o['energie']);
            unset($o['energie']);
        }
        return $o;
    }

    /**
     * optionen.diagramm einer Kachel, normalisiert (tolerant; beim Speichern schon geprueft):
     * ['zeitraum', 'gestapelt', 'legende', 'reihen' => [['variable', 'name', 'farbe', 'art'], ...]]
     */
    private function diagrammOptionen(array $k): array
    {
        $o = $this->optionenMigriert($k);
        $d = is_array($o['diagramm'] ?? null) ? $o['diagramm'] : [];
        $typ = (string) ($k['Typ'] ?? 'balken');
        $zeitraum = is_string($d['zeitraum'] ?? null) && isset(self::DIAGRAMM_RASTER['balken'][$d['zeitraum']])
            ? $d['zeitraum'] : '24h';
        $reihen = [];
        foreach (is_array($d['reihen'] ?? null) ? array_values($d['reihen']) : [] as $r) {
            if (count($reihen) >= self::MAX_REIHEN) {
                break;
            }
            if (!is_array($r)) {
                $r = [];   // Platz behalten (Standardfarbe nach Position)
            }
            $farbe = isset($r['farbe']) && is_numeric($r['farbe']) ? (int) $r['farbe'] : -1;
            $reihen[] = [
                'variable' => isset($r['variable']) && is_numeric($r['variable']) ? max(0, (int) $r['variable']) : 0,
                'name'     => is_string($r['name'] ?? null) ? $r['name'] : '',
                'farbe'    => $farbe < 0 ? -1 : ($farbe & 0xFFFFFF),
                'art'      => in_array($r['art'] ?? null, self::DIAGRAMM_ARTEN, true) ? (string) $r['art'] : 'wert',
            ];
        }
        return [
            'zeitraum'  => $zeitraum,
            'gestapelt' => $typ === 'balken' && !empty($d['gestapelt']),
            'legende'   => !array_key_exists('legende', $d) || !empty($d['legende']),
            'reihen'    => $reihen,
        ];
    }

    /** Belegte Reihen (Variable > 0) mit aufgeloestem Namen (leer -> Variablenname) und Farbe (-1 -> Standard Nr. i). */
    private function diagrammBelegt(array $d): array
    {
        $erg = [];
        foreach ($d['reihen'] as $i => $r) {
            $vid = (int) $r['variable'];
            if ($vid <= 0) {
                continue;
            }
            $name = trim((string) $r['name']);
            if ($name === '') {
                $name = IPS_ObjectExists($vid) ? IPS_GetName($vid) : 'Reihe ' . ($i + 1);
            }
            $erg[] = [
                'vid'   => $vid,
                'name'  => mb_substr($name, 0, self::MAX_TEXT, 'UTF-8'),
                'farbe' => $r['farbe'] >= 0 ? (int) $r['farbe'] : self::DIAGRAMM_FARBEN[$i % count(self::DIAGRAMM_FARBEN)],
                'art'   => $r['art'],
            ];
        }
        return $erg;
    }

    /** Raster (3.2) zum Zeitpunkt $jetzt: ['t0', 'dt', 'n', 'tage' (Tagesraster), 'jetzt' (laufendes Intervall)]. */
    private function diagrammRaster(string $typ, string $zeitraum, int $jetzt): array
    {
        $tabelle = self::DIAGRAMM_RASTER[$typ === 'linie' ? 'linie' : 'balken'];
        [$n, $dt] = $tabelle[$zeitraum] ?? $tabelle['24h'];
        $heute0 = (int) strtotime('today', $jetzt);
        if ($zeitraum === 'heute') {
            $t0 = $heute0;
        } elseif ($dt >= 7200) {
            // 7d/30d: ganze Kalendertage bis einschliesslich heute
            $tage = (int) round($n * $dt / 86400);
            $t0 = (int) strtotime('-' . ($tage - 1) . ' days', $heute0);
        } else {
            // gleitend: das laufende Intervall ist das letzte
            $t0 = intdiv($jetzt, $dt) * $dt - ($n - 1) * $dt;
        }
        $raster = ['t0' => $t0, 'dt' => $dt, 'n' => $n, 'tage' => $dt === 86400];
        $raster['jetzt'] = max(0, min($n - 1, $this->diagrammIndex($raster, $jetzt)));
        return $raster;
    }

    /** Intervall-Index eines Zeitpunkts (Tagesraster nach Kalendertagen, damit sommerzeitfest). */
    private function diagrammIndex(array $raster, int $ts): int
    {
        if ($raster['tage']) {
            return (int) floor(((int) strtotime('today', $ts) - $raster['t0'] + 43200) / 86400);
        }
        return (int) floor(($ts - $raster['t0']) / $raster['dt']);
    }

    /** Archiv-Stufe fuer AC_GetAggregatedValues: 1 = Tag, 0 = Stunde, 5 = 5 Minuten (15/30 min daraus zusammengefasst). */
    private function diagrammStufe(int $dt): int
    {
        if ($dt >= 86400) {
            return 1;
        }
        return $dt >= 3600 ? 0 : 5;
    }

    /**
     * Werte einer Reihe je Intervall (Index 0 .. laufendes Intervall; null = keine Daten), Einheit der Variable.
     * zaehler: Verbrauch je Intervall (Aggregation Zaehler: Avg = Zuwachs; sonst Max minus Stand davor),
     * wert: zeitgewichteter Mittelwert je Intervall.
     */
    private function diagrammWerte(array $reihe, array $raster, int $archiv, int $jetzt): array
    {
        $anzahl = $raster['jetzt'] + 1;
        $w = array_fill(0, $anzahl, null);
        $vid = (int) $reihe['vid'];
        [$archiviert, $istZaehler] = $this->archivStatus($archiv, $vid);
        if (!$archiviert) {
            return $w;
        }
        $t0 = (int) $raster['t0'];
        try {
            $daten = AC_GetAggregatedValues($archiv, $vid, $this->diagrammStufe((int) $raster['dt']), $t0, $jetzt, 0);
        } catch (Throwable $e) {
            $this->SendDebug('Diagramm', 'Archiv ' . $vid . ': ' . $e->getMessage(), 0);
            return $w;
        }
        if (!is_array($daten)) {
            return $w;
        }
        // aelteste zuerst
        usort($daten, function ($a, $b): int {
            $ta = is_array($a) ? (int) ($a['TimeStamp'] ?? 0) : 0;
            $tb = is_array($b) ? (int) ($b['TimeStamp'] ?? 0) : 0;
            return $ta <=> $tb;
        });

        if ($reihe['art'] === 'zaehler') {
            $vorher = null;
            if (!$istZaehler) {
                try {
                    $letzte = AC_GetLoggedValues($archiv, $vid, 0, $t0 - 1, 1);
                    if (is_array($letzte) && isset($letzte[0]['Value']) && is_numeric($letzte[0]['Value'])) {
                        $vorher = (float) $letzte[0]['Value'];
                    }
                } catch (Throwable $e) {
                    $vorher = null;
                }
            }
            foreach ($daten as $s) {
                if (!is_array($s) || !isset($s['TimeStamp'])) {
                    continue;
                }
                if ($istZaehler) {
                    $d = (float) ($s['Avg'] ?? 0);
                } else {
                    $max = (float) ($s['Max'] ?? 0);
                    if ($vorher === null) {
                        $vorher = (float) ($s['Min'] ?? $max);
                    }
                    $d = max(0.0, $max - $vorher);   // Zaehlertausch: kein negativer Verbrauch
                    $vorher = $max;
                }
                $i = $this->diagrammIndex($raster, (int) $s['TimeStamp']);
                if ($i < 0 || $i >= $anzahl || !is_finite($d)) {
                    continue;
                }
                $w[$i] = ($w[$i] ?? 0.0) + $d;
            }
        } else {
            $summe = array_fill(0, $anzahl, 0.0);
            $dauer = array_fill(0, $anzahl, 0.0);
            foreach ($daten as $s) {
                if (!is_array($s) || !isset($s['TimeStamp'], $s['Avg']) || !is_numeric($s['Avg'])) {
                    continue;
                }
                $i = $this->diagrammIndex($raster, (int) $s['TimeStamp']);
                $avg = (float) $s['Avg'];
                if ($i < 0 || $i >= $anzahl || !is_finite($avg)) {
                    continue;
                }
                $g = (float) ($s['Duration'] ?? 0);
                if ($g <= 0) {
                    $g = 1.0;
                }
                $summe[$i] += $avg * $g;
                $dauer[$i] += $g;
            }
            for ($i = 0; $i < $anzahl; $i++) {
                if ($dauer[$i] > 0) {
                    $w[$i] = $summe[$i] / $dauer[$i];
                }
            }
        }
        foreach ($w as $i => $x) {
            if ($x !== null) {
                $w[$i] = is_finite($x) ? round($x, 3) : null;
            }
        }
        return $w;
    }

    /** Zahl fuer Legendentexte: ab 100 ohne, ab 1 mit einer, sonst zwei Nachkommastellen. */
    private function zahlKurz(float $w): string
    {
        $a = abs($w);
        $stellen = ($a >= 100 || $a == 0.0) ? 0 : ($a >= 1 ? 1 : 2);
        return number_format($w, $stellen, ',', '.');
    }

    /** Y-Achse mit schoener Teilung (1/2/5 x 10^k, 3-5 Beschriftungen); letzte Beschriftung mit Einheit. */
    private function diagrammAchse(float $min, float $max, string $einheit): array
    {
        if (!is_finite($min) || !is_finite($max) || $min > $max) {
            $min = 0.0;
            $max = 1.0;
        }
        if ($max - $min < 1e-9) {
            if (abs($max) < 1e-9) {
                $min = 0.0;
                $max = 1.0;
            } else {
                $d = abs($max) * 0.1;
                $min -= $d;
                $max += $d;
            }
        }
        $spanne = $max - $min;
        $basis = (int) floor(log10($spanne / 4));
        $schritt = 0.0;
        for ($e = $basis - 1; $e <= $basis + 2 && $schritt <= 0; $e++) {
            foreach ([1, 2, 5] as $m) {
                $s = $m * pow(10, $e);
                if (ceil($max / $s - 1e-9) - floor($min / $s + 1e-9) <= 4) {
                    $schritt = (float) $s;
                    break;
                }
            }
        }
        if ($schritt <= 0) {
            $schritt = $spanne / 4;
        }
        $a = (int) floor($min / $schritt + 1e-9);
        $b = (int) ceil($max / $schritt - 1e-9);
        if ($b - $a < 2) {
            $b = $a + 2;
        }
        $stellen = $schritt >= 1 ? 0 : (int) min(6, ceil(-log10($schritt) - 1e-9));
        $txt = [];
        for ($i = $a; $i <= $b; $i++) {
            $v = $i * $schritt;
            if (abs($v) < $schritt * 1e-6) {
                $v = 0.0;
            }
            $t = number_format($v, $stellen, ',', '.');
            if ($i === $b && $einheit !== '') {
                $t .= ' ' . $einheit;
            }
            $txt[] = $t;
        }
        return [
            'min' => $this->zahlAusgabe(round($a * $schritt, 6)),
            'max' => $this->zahlAusgabe(round($b * $schritt, 6)),
            'txt' => $txt,
        ];
    }

    /** Paket <topic>/diagramm/<id> (3.3) fuer Typ balken/linie aus normalisierten Diagramm-Optionen. */
    private function diagrammPaket(string $typ, array $d): array
    {
        $jetzt = time();
        $raster = $this->diagrammRaster($typ, (string) $d['zeitraum'], $jetzt);
        $archiv = $this->archivID();
        $r = [];
        $lg = [];
        $einheiten = [];
        $alle = [];
        foreach ($this->diagrammBelegt($d) as $reihe) {
            $w = $this->diagrammWerte($reihe, $raster, $archiv, $jetzt);
            $e = '';
            $vorhanden = IPS_VariableExists($reihe['vid']);
            if ($vorhanden) {
                try {
                    $e = trim((string) $this->variablenInfo($reihe['vid'])['suffix']);
                } catch (Throwable $ex) {
                    $e = '';
                }
            }
            $r[] = ['w' => $w, 'e' => $e];
            $einheiten[$e] = true;
            $alle[] = $w;
            // Legende: Zaehler -> Summe im Zeitraum, Wert -> aktueller Wert
            $text = $reihe['name'];
            if ($reihe['art'] === 'zaehler') {
                $werte = array_filter($w, fn ($x): bool => $x !== null);
                if (count($werte) > 0) {
                    $text .= ' ' . $this->zahlKurz((float) array_sum($werte)) . ($e !== '' ? ' ' . $e : '');
                }
            } elseif ($vorhanden) {
                $text .= ' ' . $this->formatiert($reihe['vid']);
            }
            $lg[] = $text;
        }

        // Achse: gestapelt -> Summen je Intervall (positiv/negativ getrennt), sonst alle Einzelwerte
        $min = null;
        $max = null;
        if ($typ === 'balken' && $d['gestapelt']) {
            for ($i = 0; $i <= $raster['jetzt']; $i++) {
                $pos = 0.0;
                $neg = 0.0;
                foreach ($alle as $w) {
                    $x = $w[$i] ?? null;
                    if ($x === null) {
                        continue;
                    }
                    if ($x >= 0) {
                        $pos += $x;
                    } else {
                        $neg += $x;
                    }
                }
                $min = $min === null ? $neg : min($min, $neg);
                $max = $max === null ? $pos : max($max, $pos);
            }
        } else {
            foreach ($alle as $w) {
                foreach ($w as $x) {
                    if ($x === null) {
                        continue;
                    }
                    $min = $min === null ? $x : min($min, $x);
                    $max = $max === null ? $x : max($max, $x);
                }
            }
        }
        if ($min === null || $max === null) {
            $min = 0.0;
            $max = 0.0;
        }
        if ($typ === 'balken') {
            // Balken stehen auf der Null-Linie
            $min = min(0.0, (float) $min);
            $max = max(0.0, (float) $max);
        }
        $einheit = count($einheiten) === 1 ? (string) array_key_first($einheiten) : '';

        return [
            'v'     => 1,
            't0'    => $raster['t0'],
            'dt'    => $raster['dt'],
            'n'     => $raster['n'],
            'jetzt' => $raster['jetzt'],
            'r'     => $r,
            'lg'    => $lg,
            'y'     => $this->diagrammAchse((float) $min, (float) $max, $einheit),
        ];
    }

    /** <topic>/diagramm/<id> (retained, nur bei Aenderung; per Takt5 alle 5 min neu berechnet). */
    private function diagrammSenden(int $id, array $k, bool $erzwingen): void
    {
        try {
            $paket = $this->diagrammPaket((string) ($k['Typ'] ?? ''), $this->diagrammOptionen($k));
        } catch (Throwable $e) {
            $this->SendDebug('Diagramm', 'Kachel ' . $id . ': ' . $e->getMessage(), 0);
            return;
        }
        $json = (string) json_encode($paket, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Diagramm_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Diagramm_' . $id, $hash);
        $this->veroeffentlichen('diagramm/' . $id, $json, true);
    }

    // ---- Kamera (docs/schnittstelle-kacheln-3.md 5) --------------------

    /** Port des Symcon-WebServers fuer config.kamera und die Editor-Adresse (Eigenschaft "WebPort"). */
    private function webPort(): int
    {
        $p = $this->ReadPropertyInteger('WebPort');
        return ($p > 0 && $p <= 65535) ? $p : self::SYMCON_PORT;
    }

    /** Kamera-Token (Instanz-Attribut, 32 Hex-Zeichen; beim ersten Bedarf einmal erzeugt). */
    private function kameraToken(): string
    {
        $t = $this->ReadAttributeString('KameraToken');
        if (preg_match('/^[0-9a-f]{32}$/', $t) !== 1) {
            $t = bin2hex(random_bytes(16));
            $this->WriteAttributeString('KameraToken', $t);
        }
        return $t;
    }

    /** optionen.kamera normalisiert (5.1). */
    private function kameraOptionen(array $o): array
    {
        $kam = is_array($o['kamera'] ?? null) ? $o['kamera'] : [];
        $intervall = isset($kam['intervall']) && is_numeric($kam['intervall']) ? (int) $kam['intervall'] : 10;
        $voll = isset($kam['vollbild_intervall']) && is_numeric($kam['vollbild_intervall']) ? (int) $kam['vollbild_intervall'] : 2;
        return [
            'url'                => is_string($kam['url'] ?? null) ? trim($kam['url']) : '',
            'benutzer'           => is_string($kam['benutzer'] ?? null) ? $kam['benutzer'] : '',
            'passwort'           => is_string($kam['passwort'] ?? null) ? $kam['passwort'] : '',
            'intervall'          => max(2, min(300, $intervall)),
            'vollbild_intervall' => max(1, min(30, $voll)),
        ];
    }

    /** Auf ein Vielfaches von 16 runden, 16 .. KAMERA_MAX. */
    private function rund16(float $x): int
    {
        return max(16, min(self::KAMERA_MAX, (int) round($x / 16) * 16));
    }

    /** Breite/Hoehe aus der Anfrage (b, h); fehlt/0/ungueltig -> 0. */
    private function kameraMass($w): int
    {
        if (!is_string($w) || $w === '' || strlen($w) > 5 || !ctype_digit($w) || (int) $w === 0) {
            return 0;
        }
        return $this->rund16((float) $w);
    }

    /** ?kamera=<KachelIndex>&b=<Breite>&h=<Hoehe>: Standbild als Baseline-JPEG (5.2); Fehler -> 502. */
    private function kameraAusliefern(): void
    {
        $id = is_string($_GET['kamera'] ?? null) ? $_GET['kamera'] : '';
        $liste = $this->kacheln();
        if ($id === '' || strlen($id) > 5 || !ctype_digit($id) || !isset($liste[(int) $id])
            || (string) ($liste[(int) $id]['Typ'] ?? '') !== 'kamera') {
            $this->hookFehler(404, 'Not Found', 'Kamera-Kachel nicht gefunden.');
            return;
        }
        $id = (int) $id;
        $kam = $this->kameraOptionen($this->optionen($liste[$id]));
        if ($kam['url'] === '') {
            $this->hookFehler(502, 'Bad Gateway', 'Keine Kamera-Adresse eingestellt.');
            return;
        }
        $fehler = '';
        $roh = $this->kameraBild($id, $kam, $fehler);
        $jpeg = $roh === null ? null
            : $this->kameraSkalieren($roh, $this->kameraMass($_GET['b'] ?? null), $this->kameraMass($_GET['h'] ?? null), $fehler);
        if ($jpeg === null) {
            $this->SendDebug('Kamera', 'Kachel ' . $id . ': ' . $fehler, 0);
            $this->hookFehler(502, 'Bad Gateway', $fehler);
            return;
        }
        header('Content-Type: image/jpeg');
        header('Cache-Control: no-store');
        echo $jpeg;
    }

    /** Rohbild der Kamera; dasselbe Bild hoechstens 1x pro Sekunde je Kachel holen (Zwischenspeicher im Buffer). */
    private function kameraBild(int $id, array $kam, string &$fehler): ?string
    {
        $fehler = '';
        $schluessel = md5($kam['url'] . "\n" . $kam['benutzer'] . "\n" . $kam['passwort']);
        $zeit = (float) $this->GetBuffer('KameraZeit_' . $id);
        if (microtime(true) - $zeit < 1.0 && $this->GetBuffer('KameraQuelle_' . $id) === $schluessel) {
            $roh = base64_decode($this->GetBuffer('KameraBild_' . $id), true);
            if (is_string($roh) && $roh !== '') {
                return $roh;
            }
        }
        $roh = $this->kameraAbrufen($kam, $fehler);
        if ($roh === null) {
            return null;
        }
        if (strlen($roh) <= 2 * 1024 * 1024) {
            $this->SetBuffer('KameraBild_' . $id, base64_encode($roh));
            $this->SetBuffer('KameraQuelle_' . $id, $schluessel);
            $this->SetBuffer('KameraZeit_' . $id, (string) microtime(true));
        }
        return $roh;
    }

    /** Snapshot per curl holen (Timeout 5 s, Basic/Digest ueber CURLAUTH_ANY). */
    private function kameraAbrufen(array $kam, string &$fehler): ?string
    {
        $fehler = '';
        $url = (string) $kam['url'];
        if (preg_match('#^https?://#i', $url) !== 1) {
            $fehler = 'Die Kamera-Adresse muss mit http:// oder https:// beginnen.';
            return null;
        }
        if (!function_exists('curl_init')) {
            $fehler = 'Die PHP-Erweiterung curl fehlt.';
            return null;
        }
        $ch = curl_init($url);
        if ($ch === false) {
            $fehler = 'Abruf konnte nicht gestartet werden.';
            return null;
        }
        $optionen = [
            CURLOPT_RETURNTRANSFER  => true,
            CURLOPT_FOLLOWLOCATION  => true,
            CURLOPT_MAXREDIRS       => 3,
            CURLOPT_CONNECTTIMEOUT  => 5,
            CURLOPT_TIMEOUT         => 5,
            CURLOPT_MAXFILESIZE     => self::KAMERA_MAX_BYTES,
            CURLOPT_PROTOCOLS       => CURLPROTO_HTTP | CURLPROTO_HTTPS,
            CURLOPT_REDIR_PROTOCOLS => CURLPROTO_HTTP | CURLPROTO_HTTPS,
            // Kameras im Heimnetz haben meist selbstsignierte Zertifikate
            CURLOPT_SSL_VERIFYPEER  => false,
            CURLOPT_SSL_VERIFYHOST  => 0,
            CURLOPT_HTTPHEADER      => ['Accept: image/jpeg, image/*'],
        ];
        if ($kam['benutzer'] !== '' || $kam['passwort'] !== '') {
            $optionen[CURLOPT_HTTPAUTH] = CURLAUTH_ANY;
            $optionen[CURLOPT_USERPWD] = $kam['benutzer'] . ':' . $kam['passwort'];
        }
        curl_setopt_array($ch, $optionen);
        $roh = curl_exec($ch);
        $code = (int) curl_getinfo($ch, CURLINFO_HTTP_CODE);
        $curlFehler = curl_error($ch);
        curl_close($ch);
        if (!is_string($roh)) {
            $fehler = 'Kamera nicht erreichbar' . ($curlFehler !== '' ? ': ' . $curlFehler : '.');
            return null;
        }
        if ($code !== 200) {
            $fehler = 'Die Kamera antwortet mit HTTP ' . $code . '.';
            return null;
        }
        if ($roh === '') {
            $fehler = 'Die Kamera liefert kein Bild.';
            return null;
        }
        if (strlen($roh) > self::KAMERA_MAX_BYTES) {
            $fehler = 'Das Kamerabild ist zu groß.';
            return null;
        }
        return $roh;
    }

    /**
     * Mit GD auf b x h skalieren ("cover": mittig zuschneiden), Baseline-JPEG Qualitaet 80.
     * Ohne b/h: Seitenverhaeltnis des Bildes, hoechstens KAMERA_MAX. Ohne GD: Original durchreichen.
     */
    private function kameraSkalieren(string $roh, int $b, int $h, string &$fehler): ?string
    {
        $fehler = '';
        if (!function_exists('imagecreatefromstring')) {
            return $roh;
        }
        $quelle = @imagecreatefromstring($roh);
        if ($quelle === false) {
            $fehler = 'Das Kamerabild ist kein lesbares Bild.';
            return null;
        }
        $sb = imagesx($quelle);
        $sh = imagesy($quelle);
        if ($sb < 1 || $sh < 1) {
            $fehler = 'Das Kamerabild ist leer.';
            return null;
        }
        if ($b <= 0 && $h <= 0) {
            $f = min(1.0, self::KAMERA_MAX / max($sb, $sh));
            $b = $this->rund16($sb * $f);
            $h = $this->rund16($sh * $f);
        } elseif ($b <= 0) {
            $b = $this->rund16($h * $sb / $sh);
        } elseif ($h <= 0) {
            $h = $this->rund16($b * $sh / $sb);
        }
        $faktor = max($b / $sb, $h / $sh);
        $ausB = max(1, min($sb, (int) round($b / $faktor)));
        $ausH = max(1, min($sh, (int) round($h / $faktor)));
        $x = intdiv($sb - $ausB, 2);
        $y = intdiv($sh - $ausH, 2);
        $ziel = imagecreatetruecolor($b, $h);
        if ($ziel === false) {
            $fehler = 'Zielbild konnte nicht angelegt werden.';
            return null;
        }
        imagecopyresampled($ziel, $quelle, 0, 0, $x, $y, $b, $h, $ausB, $ausH);
        imageinterlace($ziel, false);   // Baseline (der Hardware-Decoder kann kein Progressive)
        ob_start();
        $ok = imagejpeg($ziel, null, 80);
        $jpeg = (string) ob_get_clean();
        unset($quelle, $ziel);
        if (!$ok || $jpeg === '') {
            $fehler = 'JPEG konnte nicht erzeugt werden.';
            return null;
        }
        return $jpeg;
    }

    // ---- Spotify (docs/schnittstelle-kacheln-4.md) ---------------------

    /** Instanzen des Symcon-Moduls "Spotify" (leer, wenn nicht installiert). */
    private function spotifyInstanzen(): array
    {
        try {
            $ids = @IPS_GetInstanceListByModuleID(self::SPOTIFY_MODUL);
        } catch (Throwable $e) {
            $ids = [];
        }
        $aus = [];
        foreach (is_array($ids) ? $ids : [] as $id) {
            $id = (int) $id;
            if ($id > 0 && IPS_InstanceExists($id)) {
                $aus[] = $id;
            }
        }
        return $aus;
    }

    /** Ist $inst eine vorhandene Instanz des Spotify-Moduls? */
    private function spotifyInstanzOk(int $inst): bool
    {
        if ($inst <= 0 || !IPS_InstanceExists($inst)) {
            return false;
        }
        try {
            $i = IPS_GetInstance($inst);
        } catch (Throwable $e) {
            return false;
        }
        return strcasecmp((string) ($i['ModuleInfo']['ModuleID'] ?? ''), self::SPOTIFY_MODUL) === 0;
    }

    /** Fehlertext, wenn die Instanz nicht nutzbar ist. */
    private function spotifyInstanzFehler(int $inst): string
    {
        if ($inst <= 0) {
            return 'Keine Spotify-Instanz gewählt';
        }
        if (!$this->spotifyInstanzOk($inst)) {
            return 'Spotify-Instanz #' . $inst . ' fehlt';
        }
        if (!function_exists('SPO_MakeAPIRequest')) {
            return 'Symcon-Modul Spotify fehlt';
        }
        return '';
    }

    /** Variable der Spotify-Instanz per Ident (0 = keine). */
    private function spotifyVariable(int $inst, string $ident): int
    {
        if (!$this->spotifyInstanzOk($inst)) {
            return 0;
        }
        try {
            $vid = @IPS_GetObjectIDByIdent($ident, $inst);
        } catch (Throwable $e) {
            return 0;
        }
        return (is_int($vid) && $vid > 0 && IPS_VariableExists($vid)) ? $vid : 0;
    }

    /** optionen.spotify normalisiert (2); enthaelt die Felder beider Typen. */
    private function spotifyOptionen(array $o): array
    {
        $sp = is_array($o['spotify'] ?? null) ? $o['spotify'] : [];
        $intervall = isset($sp['intervall']) && is_numeric($sp['intervall']) ? (int) $sp['intervall'] : 5;
        $fav = [];
        foreach (is_array($sp['favoriten'] ?? null) ? $sp['favoriten'] : [] as $f) {
            if (count($fav) >= self::SPOTIFY_MAX_FAV) {
                break;
            }
            if (is_array($f) && is_string($f['uri'] ?? null) && trim($f['uri']) !== '') {
                $fav[] = ['uri' => trim($f['uri']), 'name' => is_string($f['name'] ?? null) ? $f['name'] : ''];
            }
        }
        return [
            'instanz'   => isset($sp['instanz']) && is_numeric($sp['instanz']) ? max(0, (int) $sp['instanz']) : 0,
            'intervall' => max(3, min(60, $intervall)),
            'cover'     => !array_key_exists('cover', $sp) || !empty($sp['cover']),
            'favoriten' => $fav,
            'uri'       => is_string($sp['uri'] ?? null) ? trim($sp['uri']) : '',
            'name'      => is_string($sp['name'] ?? null) ? $sp['name'] : '',
        ];
    }

    /** Genutzte Spotify-Instanzen: Instanz => kleinstes Intervall der spotify-Kacheln (0 = nur Favoriten-Kacheln). */
    private function spotifyNutzung(array $kacheln): array
    {
        $n = [];
        foreach ($kacheln as $k) {
            $typ = (string) ($k['Typ'] ?? '');
            if ($typ !== 'spotify' && $typ !== 'spotify_fav') {
                continue;
            }
            $sp = $this->spotifyOptionen($this->optionen($k));
            $inst = $sp['instanz'];
            if ($inst <= 0) {
                continue;
            }
            $iv = $typ === 'spotify' ? $sp['intervall'] : 0;
            if (!isset($n[$inst]) || ($iv > 0 && ($n[$inst] === 0 || $iv < $n[$inst]))) {
                $n[$inst] = $iv;
            }
        }
        return $n;
    }

    /** Text fuers Display: ohne Emoji/Steuerzeichen, hoechstens $max Zeichen (4: je <= 80). */
    private function spotifyText($w, int $max = self::SPOTIFY_TEXT): string
    {
        if (!is_scalar($w)) {
            return '';
        }
        $s = (string) $w;
        if (!mb_check_encoding($s, 'UTF-8')) {
            return '';
        }
        $s = (string) preg_replace('/[\x{1F000}-\x{1FAFF}\x{2600}-\x{27BF}\x{2B00}-\x{2BFF}\x{FE00}-\x{FE0F}\x{200D}\x{E0000}-\x{E007F}]/u', '', $s);
        $s = (string) preg_replace('/[\x00-\x1F\x7F]+/', ' ', $s);
        $s = trim((string) preg_replace('/ {2,}/', ' ', $s));
        return mb_substr($s, 0, $max, 'UTF-8');
    }

    /** Fehlermeldung des Spotify-Moduls/der Web-API in einen kurzen Text fuers Display umsetzen (3). */
    private function spotifyFehlerText(string $m): string
    {
        $m = trim($m);
        if (preg_match('/\b401\b|invalid_grant|invalid_client|access.?token|refresh.?token|token expired|unauthori[sz]ed/i', $m) === 1) {
            return self::SPOTIFY_ANMELDEN;
        }
        if (preg_match('/premium/i', $m) === 1) {
            return 'Spotify Premium nötig';
        }
        if (preg_match('/NO_ACTIVE_DEVICE|no active device/i', $m) === 1) {
            return 'Kein Gerät aktiv';
        }
        if (preg_match('/\b429\b|rate.?limit/i', $m) === 1) {
            return 'Spotify: zu viele Anfragen';
        }
        return $this->spotifyText('Spotify: ' . ($m !== '' ? $m : 'Fehler'));
    }

    /**
     * Funktion des Spotify-Moduls (oder RequestAction) gekapselt aufrufen: Warnungen und Ausnahmen
     * werden zum Fehlertext. Rueckgabe: '' = ok, sonst Fehlertext.
     */
    private function spotifyAufruf(string $funktion, array $argumente, &$ergebnis = null): string
    {
        $ergebnis = null;
        if (!function_exists($funktion)) {
            return 'Symcon-Modul Spotify fehlt (' . $funktion . ')';
        }
        error_clear_last();
        try {
            $ergebnis = @call_user_func_array($funktion, $argumente);
        } catch (Throwable $e) {
            return $this->spotifyFehlerText($e->getMessage());
        }
        $letzter = error_get_last();
        if (is_array($letzter)) {
            return $this->spotifyFehlerText((string) ($letzter['message'] ?? ''));
        }
        if ($ergebnis === false) {
            return 'Spotify: Befehl fehlgeschlagen';
        }
        return '';
    }

    /** SPO_MakeAPIRequest gekapselt; Rueckgabe roher Text ('' = keine Daten, z. B. 204) oder null mit $fehler. */
    private function spotifyApi(int $inst, string $methode, string $pfad, string $body, string &$fehler): ?string
    {
        $fehler = $this->spotifyInstanzFehler($inst);
        if ($fehler !== '') {
            return null;
        }
        $r = null;
        $fehler = $this->spotifyAufruf('SPO_MakeAPIRequest', [$inst, $methode, $pfad, $body], $r);
        if ($fehler !== '') {
            $this->SendDebug('Spotify', $methode . ' ' . $pfad . ': ' . $fehler, 0);
            return null;
        }
        if ($r === null) {
            return '';
        }
        $r = is_string($r) ? $r : (string) json_encode($r);
        $d = json_decode($r, true);
        if (is_array($d) && isset($d['error'])) {
            $e = $d['error'];
            $m = is_array($e) ? trim((string) ($e['status'] ?? '') . ' ' . (string) ($e['message'] ?? '') . ' ' . (string) ($e['reason'] ?? ''))
                : (string) (is_scalar($e) ? $e : '') . ' ' . (string) ($d['error_description'] ?? '');
            $fehler = $this->spotifyFehlerText($m);
            $this->SendDebug('Spotify', $methode . ' ' . $pfad . ': ' . $m, 0);
            return null;
        }
        return $r;
    }

    /** Zwischenspeicher-Datei fuer /me/player (gemeinsam fuer alle Displays, je Spotify-Instanz). */
    private function spotifyCacheDatei(int $inst): string
    {
        return rtrim(sys_get_temp_dir(), '/\\') . DIRECTORY_SEPARATOR . 'p4display_spotify_' . $inst . '.json';
    }

    /** Zwischenspeicher lesen: ['daten' => ?array, 'fehler' => string] oder null (fehlt/aelter als SPOTIFY_CACHE). */
    private function spotifyCacheLesen(int $inst): ?array
    {
        $datei = $this->spotifyCacheDatei($inst);
        if (!is_file($datei)) {
            return null;
        }
        $c = json_decode((string) @file_get_contents($datei), true);
        if (!is_array($c) || !is_numeric($c['zeit'] ?? null)) {
            return null;
        }
        $alter = microtime(true) - (float) $c['zeit'];
        if ($alter < 0 || $alter >= self::SPOTIFY_CACHE) {
            return null;
        }
        return [
            'daten'  => is_array($c['daten'] ?? null) ? $c['daten'] : null,
            'fehler' => is_string($c['fehler'] ?? null) ? $c['fehler'] : '',
        ];
    }

    /**
     * GET /me/player einer Instanz (3): [] = kein aktives Geraet, null = Fehler ($fehler).
     * Eine Abfrage je Instanz und SPOTIFY_CACHE Sekunden, auch ueber mehrere Displays (Datei + Semaphore).
     */
    private function spotifyZustand(int $inst, bool $frisch, string &$fehler): ?array
    {
        $fehler = '';
        if (!$frisch) {
            $c = $this->spotifyCacheLesen($inst);
            if ($c !== null) {
                $fehler = $c['fehler'];
                return $c['daten'];
            }
        }
        $sperre = 'P4DSpotify_' . $inst;
        $gesperrt = IPS_SemaphoreEnter($sperre, 6000);
        try {
            if (!$frisch && $gesperrt) {
                // inzwischen von einem anderen Display/Thread geholt?
                $c = $this->spotifyCacheLesen($inst);
                if ($c !== null) {
                    $fehler = $c['fehler'];
                    return $c['daten'];
                }
            }
            $daten = null;
            $roh = $this->spotifyApi($inst, 'GET', '/me/player?additional_types=episode', '', $fehler);
            if ($roh !== null) {
                if (trim($roh) === '') {
                    $daten = [];   // 204 No Content: kein aktives Geraet
                } else {
                    $d = json_decode($roh, true);
                    if (is_array($d)) {
                        $daten = $d;
                    } else {
                        $fehler = 'Spotify: ungültige Antwort';
                    }
                }
            }
            @file_put_contents($this->spotifyCacheDatei($inst), (string) json_encode(
                ['zeit' => microtime(true), 'daten' => $daten, 'fehler' => $fehler],
                JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE
            ), LOCK_EX);
            return $daten;
        } finally {
            if ($gesperrt) {
                IPS_SemaphoreLeave($sperre);
            }
        }
    }

    /** Leeres Paket (s = aus). */
    private function spotifyLeer(): array
    {
        return ['v' => 1, 's' => 'aus', 't' => '', 'a' => '', 'al' => '', 'len' => 0, 'pos' => 0, 'ts' => time(),
            'vol' => 0, 'vol_ok' => 0, 'sh' => 0, 'rp' => 0, 'dev' => '', 'c' => '', 'dis' => [], 'err' => ''];
    }

    /** Zuletzt gelesene Zusatzdaten einer Instanz: Titel-URI, Kontext-URI, spielt, Coverbilder. */
    private function spotifyInfo(int $inst): array
    {
        $i = json_decode($this->GetBuffer('SpotifyInfo_' . $inst), true);
        $i = is_array($i) ? $i : [];
        return [
            'item'    => is_string($i['item'] ?? null) ? $i['item'] : '',
            'kontext' => is_string($i['kontext'] ?? null) ? $i['kontext'] : '',
            'spielt'  => !empty($i['spielt']),
            'bilder'  => is_array($i['bilder'] ?? null) ? $i['bilder'] : [],
        ];
    }

    /** Coverbilder (nur https) absteigend nach Breite: [['url','b','h'], ...]. */
    private function spotifyBilder($roh): array
    {
        $liste = [];
        foreach (is_array($roh) ? $roh : [] as $b) {
            if (!is_array($b) || !is_string($b['url'] ?? null) || preg_match('#^https://#i', $b['url']) !== 1) {
                continue;
            }
            $liste[] = ['url' => $b['url'], 'b' => (int) ($b['width'] ?? 0), 'h' => (int) ($b['height'] ?? 0)];
        }
        usort($liste, function (array $x, array $y): int {
            return $y['b'] <=> $x['b'];
        });
        return $liste;
    }

    /** Kleinstes Bild mit Breite >= $mass, sonst das groesste (6); '' = keins. */
    private function spotifyBildWahl(array $bilder, int $mass): string
    {
        $wahl = '';
        foreach ($bilder as $b) {   // absteigend sortiert
            $url = is_array($b) && is_string($b['url'] ?? null) ? $b['url'] : '';
            if ($url === '') {
                continue;
            }
            if ($wahl === '' || ($mass > 0 && (int) ($b['b'] ?? 0) >= $mass)) {
                $wahl = $url;
            }
        }
        return $wahl;
    }

    /** "Gefaellt mir" fuer eine Titel-URI: nur bei Titelwechsel abfragen (4); null = unbekannt. */
    private function spotifyLike(int $inst, string $uri): ?int
    {
        $c = json_decode($this->GetBuffer('SpotifyLike_' . $inst), true);
        if (is_array($c) && ($c['uri'] ?? '') === $uri) {
            return isset($c['like']) && is_int($c['like']) ? $c['like'] : null;
        }
        $fehler = '';
        $like = null;
        $roh = $this->spotifyApi($inst, 'GET', '/me/library/contains?uris=' . rawurlencode($uri), '', $fehler);
        $d = $roh !== null ? json_decode($roh, true) : null;
        if (is_array($d) && array_key_exists(0, $d) && is_bool($d[0])) {
            $like = $d[0] ? 1 : 0;
        }
        $this->SetBuffer('SpotifyLike_' . $inst, (string) json_encode(['uri' => $uri, 'like' => $like], JSON_UNESCAPED_SLASHES));
        return $like;
    }

    /** Paket <topic>/spotify/<id> (4) aus der Antwort von /me/player; legt SpotifyInfo_<inst> ab. */
    private function spotifyPaketAus(int $inst, array $d): array
    {
        $p = $this->spotifyLeer();
        $info = ['item' => '', 'kontext' => '', 'spielt' => false, 'bilder' => []];
        $dev = is_array($d['device'] ?? null) ? $d['device'] : null;
        if ($dev !== null) {
            $spielt = !empty($d['is_playing']);
            $p['s'] = $spielt ? 'play' : 'pause';
            $item = is_array($d['item'] ?? null) ? $d['item'] : null;
            $bilder = [];
            if ($item !== null) {
                $p['t'] = $this->spotifyText($item['name'] ?? '');
                if (($item['type'] ?? '') === 'episode') {
                    $show = is_array($item['show'] ?? null) ? $item['show'] : [];
                    $p['a'] = $this->spotifyText($show['publisher'] ?? '');
                    $p['al'] = $this->spotifyText($show['name'] ?? '');
                    $bilder = is_array($item['images'] ?? null) && count($item['images']) > 0 ? $item['images'] : ($show['images'] ?? []);
                } else {
                    $namen = [];
                    foreach (is_array($item['artists'] ?? null) ? $item['artists'] : [] as $ar) {
                        if (is_array($ar) && is_scalar($ar['name'] ?? null) && (string) $ar['name'] !== '') {
                            $namen[] = (string) $ar['name'];
                        }
                    }
                    $p['a'] = $this->spotifyText(implode(', ', $namen));
                    $album = is_array($item['album'] ?? null) ? $item['album'] : [];
                    $p['al'] = $this->spotifyText($album['name'] ?? '');
                    $bilder = $album['images'] ?? [];
                }
                $p['len'] = max(0, (int) round((float) ($item['duration_ms'] ?? 0) / 1000));
                $info['item'] = is_string($item['uri'] ?? null) ? $item['uri'] : '';
            }
            $info['bilder'] = $this->spotifyBilder($bilder);
            if (count($info['bilder']) > 0) {
                $p['c'] = substr(md5($info['bilder'][0]['url']), 0, 8);
            }
            $pos = max(0, (int) floor((float) ($d['progress_ms'] ?? 0) / 1000));
            $p['pos'] = $p['len'] > 0 ? min($pos, $p['len']) : $pos;
            $p['ts'] = time();
            $vol = $dev['volume_percent'] ?? null;
            $p['vol'] = is_numeric($vol) ? max(0, min(100, (int) $vol)) : 0;
            $p['vol_ok'] = is_numeric($vol) && ($dev['supports_volume'] ?? true) !== false ? 1 : 0;
            $p['sh'] = !empty($d['shuffle_state']) ? 1 : 0;
            $rp = ['off' => 0, 'context' => 1, 'track' => 2];
            $p['rp'] = $rp[is_string($d['repeat_state'] ?? null) ? $d['repeat_state'] : 'off'] ?? 0;
            $p['dev'] = $this->spotifyText($dev['name'] ?? '');
            $dis = [];
            $roh = $d['actions']['disallows'] ?? [];
            foreach (is_array($roh) ? $roh : [] as $schluessel => $wert) {
                $kurz = self::SPOTIFY_DIS[(string) $schluessel] ?? '';
                if ($kurz !== '' && $wert && !in_array($kurz, $dis, true)) {
                    $dis[] = $kurz;
                }
            }
            $p['dis'] = $dis;
            $kontext = $d['context']['uri'] ?? '';
            $info['kontext'] = is_string($kontext) ? $kontext : '';
            $info['spielt'] = $spielt;
            $like = $info['item'] !== '' ? $this->spotifyLike($inst, $info['item']) : null;
            if ($like !== null) {
                // "like" hinter "rp" einordnen (Reihenfolge wie im Vertrag)
                $neu = [];
                foreach ($p as $f => $w) {
                    $neu[$f] = $w;
                    if ($f === 'rp') {
                        $neu['like'] = $like;
                    }
                }
                $p = $neu;
            }
        }
        $this->SetBuffer('SpotifyInfo_' . $inst, (string) json_encode($info, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
        return $p;
    }

    /** Aktuelles Paket einer Instanz; bei Fehlern das letzte gute Paket mit "err" (oder s = aus). */
    private function spotifyPaketHolen(int $inst, bool $frisch): array
    {
        $fehler = $this->spotifyInstanzFehler($inst);
        $d = null;
        if ($fehler === '') {
            $d = $this->spotifyZustand($inst, $frisch, $fehler);
            if ($d === null && $fehler === '') {
                $fehler = 'Spotify: keine Antwort';
            }
        }
        if ($fehler !== '' || $d === null) {
            $alt = json_decode($this->GetBuffer('SpotifyLetzt_' . $inst), true);
            $p = is_array($alt) ? $alt : $this->spotifyLeer();
            $p['err'] = $fehler;
            return $p;
        }
        $p = $this->spotifyPaketAus($inst, $d);
        $this->SetBuffer('SpotifyLetzt_' . $inst, (string) json_encode($p, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
        return $p;
    }

    /** Paket fuer eine Kachel: ohne Cover (optionen.spotify.cover = false) kein Hash. */
    private function spotifyPaketFuer(array $k, array $p): array
    {
        if (!$this->spotifyOptionen($this->optionen($k))['cover']) {
            $p['c'] = '';
        }
        return $p;
    }

    /** Aendert sich mehr als die (vom Display selbst gezaehlte) Position? */
    private function spotifyGeaendert(array $alt, array $neu): bool
    {
        foreach ($neu as $f => $w) {
            if ($f === 'pos' || $f === 'ts') {
                continue;
            }
            if (!array_key_exists($f, $alt) || $alt[$f] !== $w) {
                return true;
            }
        }
        if (count(array_diff_key($alt, $neu)) > 0) {
            return true;
        }
        $posAlt = (int) ($alt['pos'] ?? 0);
        $posNeu = (int) ($neu['pos'] ?? 0);
        if (($neu['s'] ?? '') === 'play') {
            // Startzeit des Titels (ts - pos) um mehr als 2 s verschoben -> gesprungen
            return abs(((int) ($neu['ts'] ?? 0) - $posNeu) - ((int) ($alt['ts'] ?? 0) - $posAlt)) > 2;
        }
        return $posAlt !== $posNeu;
    }

    /** <topic>/spotify/<id> (retained, nur bei Aenderung). */
    private function spotifyPaketSenden(int $id, array $p, bool $erzwingen): void
    {
        $alt = json_decode($this->GetBuffer('SpotifyPaket_' . $id), true);
        if (!$erzwingen && is_array($alt) && !$this->spotifyGeaendert($alt, $p)) {
            return;
        }
        $json = (string) json_encode($p, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
        $this->SetBuffer('SpotifyPaket_' . $id, $json);
        $this->veroeffentlichen('spotify/' . $id, $json, true);
    }

    /** spotify_fav: <topic>/wert/<id> mit an = true, wenn diese URI gerade spielt (7). */
    private function spotifyFavWertSenden(int $id, array $k, bool $erzwingen): void
    {
        $sp = $this->spotifyOptionen($this->optionen($k));
        $info = $this->spotifyInfo($sp['instanz']);
        $an = $sp['uri'] !== '' && $info['spielt'] && ($info['kontext'] === $sp['uri'] || $info['item'] === $sp['uri']);
        $json = (string) json_encode(['t' => '', 'v' => $an ? 1 : 0, 'an' => $an]);
        if (!$erzwingen && $this->GetBuffer('SpotifyFavWert_' . $id) === $json) {
            return;
        }
        $this->SetBuffer('SpotifyFavWert_' . $id, $json);
        $this->veroeffentlichen('wert/' . $id, $json);
    }

    /** Eine Kachel senden (nach config): Zustand aus dem Zwischenspeicher bzw. neu abgefragt. */
    private function spotifyKachelSenden(int $id, array $k, bool $erzwingen): void
    {
        if (!$this->HasActiveParent()) {
            return;
        }
        $inst = $this->spotifyOptionen($this->optionen($k))['instanz'];
        $p = $this->spotifyPaketHolen($inst, false);   // aktualisiert auch SpotifyInfo_<inst>
        if ((string) ($k['Typ'] ?? '') === 'spotify') {
            $this->spotifyPaketSenden($id, $this->spotifyPaketFuer($k, $p), $erzwingen);
        } else {
            $this->spotifyFavWertSenden($id, $k, $erzwingen);
        }
    }

    /** Paket an alle Kacheln einer Instanz (spotify: Paket, spotify_fav: Zustand). */
    private function spotifyVerteilen(int $inst, array $p, bool $erzwingen, array $kacheln): void
    {
        foreach ($kacheln as $id => $k) {
            $typ = (string) ($k['Typ'] ?? '');
            if (($typ !== 'spotify' && $typ !== 'spotify_fav')
                || $this->spotifyOptionen($this->optionen($k))['instanz'] !== $inst) {
                continue;
            }
            if ($typ === 'spotify') {
                $this->spotifyPaketSenden((int) $id, $this->spotifyPaketFuer($k, $p), $erzwingen);
            } else {
                $this->spotifyFavWertSenden((int) $id, $k, $erzwingen);
            }
        }
    }

    // ---- Spotify: Zeitplan (Timer "SpotifyTakt") ----------------------

    /** Faelligkeiten: Instanz => Unixzeit (float) der naechsten Abfrage. */
    private function spotifyFaellig(): array
    {
        $f = json_decode($this->GetBuffer('SpotifyFaellig'), true);
        $aus = [];
        foreach (is_array($f) ? $f : [] as $inst => $t) {
            if (is_numeric($t)) {
                $aus[(int) $inst] = (float) $t;
            }
        }
        return $aus;
    }

    private function spotifyFaelligSchreiben(array $f): void
    {
        $o = [];
        foreach ($f as $inst => $t) {
            $o[(string) $inst] = $t;
        }
        $this->SetBuffer('SpotifyFaellig', (string) json_encode((object) $o));
    }

    /** Naechste Abfrage in $sekunden; $nurFrueher: eine frueher geplante bleibt (Entprellen). */
    private function spotifyPlanen(int $inst, float $sekunden, bool $nurFrueher): void
    {
        $f = $this->spotifyFaellig();
        $t = microtime(true) + $sekunden;
        if ($nurFrueher && isset($f[$inst]) && $f[$inst] <= $t) {
            return;
        }
        $f[$inst] = $t;
        $this->spotifyFaelligSchreiben($f);
    }

    /** Timer auf die naechste Faelligkeit stellen (aus, wenn keine Instanz genutzt wird). */
    private function spotifyTimerSetzen(): void
    {
        $f = $this->spotifyFaellig();
        if (count($f) === 0) {
            $this->SetTimerInterval('SpotifyTakt', 0);
            return;
        }
        $ms = (int) ceil((min($f) - microtime(true)) * 1000);
        $this->SetTimerInterval('SpotifyTakt', max(200, $ms));
    }

    /** Timer: faellige Instanzen abfragen, Pakete verteilen, naechste Abfrage planen (3). */
    private function spotifyTakt(): void
    {
        $kacheln = $this->kacheln();
        $nutzung = $this->spotifyNutzung($kacheln);
        $faellig = $this->spotifyFaellig();
        $frisch = json_decode($this->GetBuffer('SpotifyFrisch'), true);
        $frisch = is_array($frisch) ? $frisch : [];
        $aktiv = $this->HasActiveParent();
        $jetzt = microtime(true);
        $neu = [];
        foreach ($nutzung as $inst => $intervall) {
            $t = $faellig[$inst] ?? $jetzt;
            if ($t > $jetzt + 0.1) {
                $neu[$inst] = $t;
                continue;
            }
            if (!$aktiv || $this->spotifyInstanzFehler($inst) !== '') {
                $neu[$inst] = $jetzt + self::SPOTIFY_RUHE;
                continue;
            }
            $istFrisch = !empty($frisch[$inst]);
            unset($frisch[$inst]);
            $p = $this->spotifyPaketHolen($inst, $istFrisch);
            $this->spotifyVerteilen($inst, $p, false, $kacheln);
            $neu[$inst] = microtime(true) + (($p['s'] === 'play' && $intervall > 0) ? $intervall : self::SPOTIFY_RUHE);
        }
        $o = [];
        foreach ($frisch as $inst => $w) {
            $o[(string) $inst] = $w;
        }
        $this->SetBuffer('SpotifyFrisch', (string) json_encode((object) $o));
        $this->spotifyFaelligSchreiben($neu);
        $this->spotifyTimerSetzen();
    }

    // ---- Spotify: Befehle und Listen (5) ------------------------------

    /** aktion/<id> einer spotify- bzw. spotify_fav-Kachel. */
    private function spotifyAktion(int $id, array $k, string $payload): void
    {
        $typ = (string) ($k['Typ'] ?? '');
        $sp = $this->spotifyOptionen($this->optionen($k));
        $inst = $sp['instanz'];
        $payload = trim($payload);
        $teile = explode(':', $payload, 2);
        $befehl = strtolower($teile[0]);
        $arg = trim($teile[1] ?? '');
        $zahl = ($arg !== '' && strlen($arg) <= 7 && ctype_digit($arg)) ? (int) $arg : -1;
        $this->SendDebug('Spotify', 'Kachel ' . $id . ': ' . $payload, 0);

        if ($typ === 'spotify' && $befehl === 'liste') {
            $this->spotifyListeSenden($id, $sp);
            return;
        }

        $fehler = $this->spotifyInstanzFehler($inst);
        $alt = json_decode($this->GetBuffer('SpotifyLetzt_' . $inst), true);
        $p = is_array($alt) ? $alt : $this->spotifyLeer();
        $jetzt = time();
        $posJetzt = (int) ($p['pos'] ?? 0) + (($p['s'] ?? '') === 'play' ? max(0, $jetzt - (int) ($p['ts'] ?? $jetzt)) : 0);
        if ((int) ($p['len'] ?? 0) > 0) {
            $posJetzt = min($posJetzt, (int) $p['len']);
        }

        if ($fehler === '' && $typ === 'spotify_fav') {
            if ($sp['uri'] === '') {
                $fehler = 'Kein Favorit eingestellt';
            } else {
                // laeuft dieselbe URI schon -> Pause, sonst abspielen
                $info = $this->spotifyInfo($inst);
                $laeuft = $info['spielt'] && ($info['kontext'] === $sp['uri'] || $info['item'] === $sp['uri']);
                $fehler = $laeuft ? $this->spotifyAufruf('SPO_Pause', [$inst])
                    : $this->spotifyAufruf('SPO_PlayURI', [$inst, $sp['uri']]);
            }
        } elseif ($fehler === '') {
            switch ($befehl) {
                case 'play':
                    $fehler = $this->spotifyAufruf('SPO_Play', [$inst]);
                    $p = array_merge($p, ['s' => 'play', 'pos' => $posJetzt, 'ts' => $jetzt]);
                    break;
                case 'pause':
                    $fehler = $this->spotifyAufruf('SPO_Pause', [$inst]);
                    $p = array_merge($p, ['s' => 'pause', 'pos' => $posJetzt, 'ts' => $jetzt]);
                    break;
                case 'next':
                    $fehler = $this->spotifyAufruf('SPO_NextTrack', [$inst]);
                    $p = array_merge($p, ['pos' => 0, 'ts' => $jetzt]);
                    break;
                case 'prev':
                    $fehler = $this->spotifyAufruf('SPO_PreviousTrack', [$inst]);
                    $p = array_merge($p, ['pos' => 0, 'ts' => $jetzt]);
                    break;
                case 'vol':
                    $vid = $this->spotifyVariable($inst, 'Volume');
                    if ($zahl < 0 || $zahl > 100) {
                        $fehler = 'Ungültige Lautstärke';
                    } elseif ($vid === 0) {
                        $fehler = 'Spotify: Variable „Volume“ fehlt';
                    } else {
                        $fehler = $this->spotifyAufruf('RequestAction', [$vid, $zahl]);
                        $p['vol'] = $zahl;
                    }
                    break;
                case 'sh':
                    if ($zahl !== 0 && $zahl !== 1) {
                        $fehler = 'Ungültiger Wert für Zufall';
                    } else {
                        $fehler = $this->spotifyAufruf('SPO_SetShuffle', [$inst, $zahl === 1]);
                        $p['sh'] = $zahl;
                    }
                    break;
                case 'rp':
                    if ($zahl < 0 || $zahl > 2) {
                        $fehler = 'Ungültiger Wert für Wiederholen';
                    } else {
                        $fehler = $this->spotifyAufruf('SPO_SetRepeat', [$inst, $zahl]);
                        $p['rp'] = $zahl;
                    }
                    break;
                case 'like':
                    $uri = $this->spotifyInfo($inst)['item'];
                    if ($zahl !== 0 && $zahl !== 1) {
                        $fehler = 'Ungültiger Wert für „Gefällt mir“';
                    } elseif ($uri === '') {
                        $fehler = 'Kein Titel';
                    } else {
                        $this->spotifyApi($inst, $zahl === 1 ? 'PUT' : 'DELETE', '/me/library?uris=' . rawurlencode($uri), '', $fehler);
                        if ($fehler === '') {
                            $p['like'] = $zahl;
                            $this->SetBuffer('SpotifyLike_' . $inst, (string) json_encode(['uri' => $uri, 'like' => $zahl], JSON_UNESCAPED_SLASHES));
                        }
                    }
                    break;
                case 'seek':
                    if ($zahl < 0) {
                        $fehler = 'Ungültige Position';
                    } else {
                        $this->spotifyApi($inst, 'PUT', '/me/player/seek?position_ms=' . ($zahl * 1000), '', $fehler);
                        $p = array_merge($p, ['pos' => $zahl, 'ts' => $jetzt]);
                    }
                    break;
                case 'dev':
                    $ids = json_decode($this->GetBuffer('SpotifyGeraete_' . $id), true);
                    $gid = is_array($ids) && $zahl >= 0 && is_string($ids[$zahl] ?? null) ? $ids[$zahl] : '';
                    if ($gid === '') {
                        $fehler = 'Gerät nicht gefunden – Liste neu öffnen';
                    } else {
                        $body = (string) json_encode(['device_ids' => [$gid], 'play' => true], JSON_UNESCAPED_SLASHES);
                        $this->spotifyApi($inst, 'PUT', '/me/player', $body, $fehler);
                    }
                    break;
                case 'fav':
                    $liste = $this->spotifyFavoriten($sp);
                    if ($zahl < 0 || !isset($liste[$zahl])) {
                        $fehler = 'Favorit nicht gefunden';
                    } else {
                        $fehler = $this->spotifyAufruf('SPO_PlayURI', [$inst, $liste[$zahl]['uri']]);
                        $p = array_merge($p, ['s' => 'play', 'pos' => 0, 'ts' => $jetzt]);
                    }
                    break;
                default:
                    $this->SendDebug('Spotify', 'unbekannter Befehl: ' . $payload, 0);
                    return;
            }
        }

        if ($fehler !== '') {
            $this->SendDebug('Spotify', 'Kachel ' . $id . ': ' . $fehler, 0);
        }
        if ($typ === 'spotify') {
            // optimistisch an alle Kacheln dieser Instanz (das bestaetigte Paket folgt nach 700 ms)
            $p['err'] = $fehler;
            foreach ($this->kacheln() as $kid => $kk) {
                if ((string) ($kk['Typ'] ?? '') === 'spotify' && $this->spotifyOptionen($this->optionen($kk))['instanz'] === $inst) {
                    $this->spotifyPaketSenden((int) $kid, $this->spotifyPaketFuer($kk, $p), true);
                }
            }
        }
        if ($this->spotifyInstanzOk($inst)) {
            $frisch = json_decode($this->GetBuffer('SpotifyFrisch'), true);
            $o = [];
            foreach (is_array($frisch) ? $frisch : [] as $i => $w) {
                $o[(string) $i] = $w;
            }
            $o[(string) $inst] = 1;
            $this->SetBuffer('SpotifyFrisch', (string) json_encode((object) $o));
            $this->spotifyPlanen($inst, 0.7, false);
            $this->spotifyTimerSetzen();
        }
    }

    /** Favoriten der Vollbild-Liste: optionen.spotify.favoriten, leer = Profil der Variable "Favorite". */
    private function spotifyFavoriten(array $sp): array
    {
        $liste = [];
        foreach ($sp['favoriten'] as $f) {
            $liste[] = ['uri' => $f['uri'], 'name' => $f['name'] !== '' ? $f['name'] : $f['uri']];
        }
        return count($liste) > 0 ? $liste : $this->spotifyProfilFavoriten($sp['instanz']);
    }

    /** Assoziationen des Profils der Variable "Favorite" einer Spotify-Instanz: [['uri','name'], ...] (max. 12). */
    private function spotifyProfilFavoriten(int $inst): array
    {
        $aus = [];
        $vid = $this->spotifyVariable($inst, 'Favorite');
        if ($vid === 0) {
            return [];
        }
        try {
            $v = IPS_GetVariable($vid);
            $profil = (string) ($v['VariableCustomProfile'] ?? '');
            if ($profil === '') {
                $profil = (string) ($v['VariableProfile'] ?? '');
            }
            if ($profil === '' || !IPS_VariableProfileExists($profil)) {
                return [];
            }
            $assoz = IPS_GetVariableProfile($profil)['Associations'] ?? [];
            foreach (is_array($assoz) ? $assoz : [] as $a) {
                $uri = is_array($a) && is_scalar($a['Value'] ?? null) ? trim((string) $a['Value']) : '';
                if ($uri === '') {
                    continue;
                }
                $name = $this->spotifyText($a['Name'] ?? '', self::MAX_TEXT);
                $aus[] = ['uri' => $uri, 'name' => $name !== '' ? $name : $this->spotifyText($uri, self::MAX_TEXT)];
                if (count($aus) >= self::SPOTIFY_MAX_FAV) {
                    break;
                }
            }
        } catch (Throwable $e) {
            $this->SendDebug('Spotify', 'Favoriten #' . $inst . ': ' . $e->getMessage(), 0);
        }
        return $aus;
    }

    /** <topic>/spotify/<id>/liste (4, nicht retained): Geraete und Favoriten; Geraete-IDs bleiben im Buffer. */
    private function spotifyListeSenden(int $id, array $sp): void
    {
        $inst = $sp['instanz'];
        $fehler = '';
        $geraete = [];
        $ids = [];
        $roh = $this->spotifyApi($inst, 'GET', '/me/player/devices', '', $fehler);
        $d = $roh !== null ? json_decode($roh, true) : null;
        foreach (is_array($d) && is_array($d['devices'] ?? null) ? $d['devices'] : [] as $g) {
            // eingeschraenkte Geraete haben keine id (nicht steuerbar)
            if (!is_array($g) || !is_string($g['id'] ?? null) || $g['id'] === '' || !empty($g['is_restricted'])) {
                continue;
            }
            if (count($ids) >= 20) {
                break;
            }
            $ids[] = $g['id'];
            $geraete[] = ['id' => $g['id'], 'n' => $this->spotifyText($g['name'] ?? ''), 'an' => !empty($g['is_active']) ? 1 : 0];
        }
        if ($fehler !== '') {
            $this->SendDebug('Spotify', 'Geräteliste: ' . $fehler, 0);
        }
        $this->SetBuffer('SpotifyGeraete_' . $id, (string) json_encode($ids, JSON_UNESCAPED_SLASHES));
        $fav = [];
        foreach ($this->spotifyFavoriten($sp) as $f) {
            $fav[] = ['n' => $this->spotifyText($f['name'])];
        }
        $this->veroeffentlichen('spotify/' . $id . '/liste',
            (string) json_encode(['dev' => $geraete, 'fav' => $fav], JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES), false);
    }

    // ---- Spotify: Cover ueber den WebHook (6) -------------------------

    /** ?cover=<KachelIndex>&b=<B>&h=<H>: aktuelles Cover als Baseline-JPEG; kein Cover -> 404, Fehler -> 502. */
    private function coverAusliefern(): void
    {
        $id = is_string($_GET['cover'] ?? null) ? $_GET['cover'] : '';
        $liste = $this->kacheln();
        if ($id === '' || strlen($id) > 5 || !ctype_digit($id) || !isset($liste[(int) $id])
            || (string) ($liste[(int) $id]['Typ'] ?? '') !== 'spotify') {
            $this->hookFehler(404, 'Not Found', 'Spotify-Kachel nicht gefunden.');
            return;
        }
        $id = (int) $id;
        $sp = $this->spotifyOptionen($this->optionen($liste[$id]));
        if (!$sp['cover']) {
            $this->hookFehler(404, 'Not Found', 'Cover ist ausgeschaltet.');
            return;
        }
        $b = $this->kameraMass($_GET['b'] ?? null);
        $h = $this->kameraMass($_GET['h'] ?? null);
        $url = $this->spotifyBildWahl($this->spotifyInfo($sp['instanz'])['bilder'], max($b, $h));
        if ($url === '') {
            $this->hookFehler(404, 'Not Found', 'Kein Cover.');
            return;
        }
        $fehler = '';
        $roh = $this->spotifyCoverRoh($url, $fehler);
        $jpeg = $roh === null ? null : $this->kameraSkalieren($roh, $b, $h, $fehler);
        if ($jpeg === null) {
            $this->SendDebug('Spotify', 'Cover Kachel ' . $id . ': ' . $fehler, 0);
            $this->hookFehler(502, 'Bad Gateway', $fehler);
            return;
        }
        header('Content-Type: image/jpeg');
        header('Cache-Control: no-store');
        echo $jpeg;
    }

    /** Coverbild laden (Timeout 5 s, nur https von Spotify-CDNs); nur das aktuelle Cover bleibt im Buffer. */
    private function spotifyCoverRoh(string $url, string &$fehler): ?string
    {
        $fehler = '';
        $c = json_decode($this->GetBuffer('SpotifyCover'), true);
        if (is_array($c) && ($c['url'] ?? '') === $url) {
            $roh = base64_decode((string) ($c['bild'] ?? ''), true);
            if (is_string($roh) && $roh !== '') {
                return $roh;
            }
        }
        $host = (string) parse_url($url, PHP_URL_HOST);
        if (preg_match('#^https://#i', $url) !== 1 || preg_match('/(^|\.)(scdn\.co|spotifycdn\.com)$/i', $host) !== 1) {
            $fehler = 'Unerwartete Cover-Adresse.';
            return null;
        }
        if (!function_exists('curl_init')) {
            $fehler = 'Die PHP-Erweiterung curl fehlt.';
            return null;
        }
        $ch = curl_init($url);
        if ($ch === false) {
            $fehler = 'Abruf konnte nicht gestartet werden.';
            return null;
        }
        curl_setopt_array($ch, [
            CURLOPT_RETURNTRANSFER  => true,
            CURLOPT_FOLLOWLOCATION  => true,
            CURLOPT_MAXREDIRS       => 2,
            CURLOPT_CONNECTTIMEOUT  => 5,
            CURLOPT_TIMEOUT         => 5,
            CURLOPT_MAXFILESIZE     => 2 * 1024 * 1024,
            CURLOPT_PROTOCOLS       => CURLPROTO_HTTPS,
            CURLOPT_REDIR_PROTOCOLS => CURLPROTO_HTTPS,
            CURLOPT_HTTPHEADER      => ['Accept: image/jpeg, image/*'],
        ]);
        $roh = curl_exec($ch);
        $code = (int) curl_getinfo($ch, CURLINFO_HTTP_CODE);
        $curlFehler = curl_error($ch);
        curl_close($ch);
        if (!is_string($roh) || $roh === '') {
            $fehler = 'Cover nicht erreichbar' . ($curlFehler !== '' ? ': ' . $curlFehler : '.');
            return null;
        }
        if ($code !== 200) {
            $fehler = 'Cover: HTTP ' . $code . '.';
            return null;
        }
        if (strlen($roh) > 2 * 1024 * 1024) {
            $fehler = 'Das Cover ist zu groß.';
            return null;
        }
        $this->SetBuffer('SpotifyCover', (string) json_encode(['url' => $url, 'bild' => base64_encode($roh)], JSON_UNESCAPED_SLASHES));
        return $roh;
    }

    // ---- Kalender (2.5, 4.5, 6) -------------------------------------

    /** Variable "LetzteAktualisierung" einer Kalender-Instanz (0 = keine). */
    private function kalenderVariable(int $instanz): int
    {
        if ($instanz <= 0 || !IPS_InstanceExists($instanz)) {
            return 0;
        }
        try {
            $vid = @IPS_GetObjectIDByIdent('LetzteAktualisierung', $instanz);
        } catch (Throwable $e) {
            return 0;
        }
        return (is_int($vid) && $vid > 0 && IPS_VariableExists($vid)) ? $vid : 0;
    }

    /** Text fuer das Display: ohne Emoji/Steuerzeichen, hoechstens MAX_TEXT Zeichen. */
    private function kalenderText($w): string
    {
        if (!is_scalar($w)) {
            return '';
        }
        $s = (string) $w;
        if (!mb_check_encoding($s, 'UTF-8')) {
            return '';
        }
        $s = (string) preg_replace('/[\x{1F000}-\x{1FAFF}\x{2600}-\x{27BF}\x{2B00}-\x{2BFF}\x{FE00}-\x{FE0F}\x{200D}\x{E0000}-\x{E007F}]/u', '', $s);
        $s = (string) preg_replace('/[\x00-\x1F\x7F]+/', ' ', $s);
        $s = trim((string) preg_replace('/ {2,}/', ' ', $s));
        return mb_substr($s, 0, self::MAX_TEXT, 'UTF-8');
    }

    /** Paket <topic>/kalender/<id> aus KAL_Termine() (leere Liste, wenn Modul/Instanz fehlt). */
    private function kalenderPaket(array $o): array
    {
        $kal = is_array($o['kalender'] ?? null) ? $o['kalender'] : [];
        $instanz = (int) ($kal['instanz'] ?? 0);
        $tage = max(1, min(31, (int) ($kal['tage'] ?? 7)));
        $max = max(1, min(20, (int) ($kal['max'] ?? 6)));
        $jetzt = time();
        $termine = [];
        if ($instanz > 0 && IPS_InstanceExists($instanz) && function_exists('KAL_Termine')) {
            $roh = null;
            try {
                $roh = json_decode((string) KAL_Termine($instanz, $tage, $max), true);
            } catch (Throwable $e) {
                $this->SendDebug('Kalender', 'KAL_Termine(' . $instanz . '): ' . $e->getMessage(), 0);
            }
            foreach (is_array($roh) ? $roh : [] as $t) {
                if (!is_array($t) || !isset($t['s']) || !is_numeric($t['s'])) {
                    continue;
                }
                $s = (int) $t['s'];
                $e = isset($t['e']) && is_numeric($t['e']) ? (int) $t['e'] : $s;
                if ($e < $s) {
                    $e = $s;
                }
                if ($e <= $jetzt && $s < $jetzt) {
                    continue;   // vorbei
                }
                $f = isset($t['f']) && is_numeric($t['f']) ? (int) $t['f'] : -1;
                $termine[] = [
                    's'  => $s,
                    'e'  => $e,
                    'g'  => !empty($t['g']),
                    'ti' => $this->kalenderText($t['ti'] ?? ''),
                    'o'  => $this->kalenderText($t['o'] ?? ''),
                    'f'  => $f < 0 ? -1 : ($f & 0xFFFFFF),
                ];
            }
            // laufende zuerst, dann nach Beginn
            usort($termine, function (array $a, array $b) use ($jetzt): int {
                $la = $a['s'] <= $jetzt ? 0 : 1;
                $lb = $b['s'] <= $jetzt ? 0 : 1;
                if ($la !== $lb) {
                    return $la - $lb;
                }
                if ($a['s'] !== $b['s']) {
                    return $a['s'] <=> $b['s'];
                }
                return $a['e'] <=> $b['e'];
            });
            $termine = array_slice($termine, 0, $max);
        }
        return ['v' => 1, 'ts' => $jetzt, 't' => $termine];
    }

    private function kalenderSenden(int $id, array $k): void
    {
        $paket = $this->kalenderPaket($this->optionen($k));
        $this->veroeffentlichen('kalender/' . $id, (string) json_encode($paket, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
    }

    // ---- Werte-Kachel (docs/schnittstelle-kacheln-5.md) ----------------

    /**
     * optionen.werte.reihen einer Kachel, normalisiert (tolerant; beim Speichern schon geprueft):
     * hoechstens MAX_REIHEN Eintraege ['variable', 'name', 'symbol', 'farbe'].
     */
    private function werteReihen(array $k): array
    {
        $o = $this->optionen($k);
        $w = is_array($o['werte'] ?? null) ? $o['werte'] : [];
        $reihen = [];
        foreach (is_array($w['reihen'] ?? null) ? array_values($w['reihen']) : [] as $r) {
            if (count($reihen) >= self::MAX_REIHEN) {
                break;
            }
            if (!is_array($r)) {
                $r = [];
            }
            $farbe = isset($r['farbe']) && is_numeric($r['farbe']) ? (int) $r['farbe'] : -1;
            $reihen[] = [
                'variable' => isset($r['variable']) && is_numeric($r['variable']) ? max(0, (int) $r['variable']) : 0,
                'name'     => is_string($r['name'] ?? null) ? $r['name'] : '',
                'symbol'   => is_string($r['symbol'] ?? null) ? $r['symbol'] : '',
                'farbe'    => $farbe < 0 ? -1 : ($farbe & 0xFFFFFF),
            ];
        }
        return $reihen;
    }

    /**
     * Belegte Reihen (Variable > 0 und vorhanden, kacheln-5 2) in Editor-Reihenfolge:
     * ['vid', 'name' (leer -> Variablenname), 'symbol', 'farbe' (-1 = Standard)].
     */
    private function werteBelegt(array $k): array
    {
        $erg = [];
        foreach ($this->werteReihen($k) as $r) {
            $vid = (int) $r['variable'];
            if ($vid <= 0 || !IPS_VariableExists($vid)) {
                continue;
            }
            $name = trim((string) $r['name']);
            if ($name === '') {
                $name = IPS_GetName($vid);
            }
            $erg[] = [
                'vid'    => $vid,
                'name'   => mb_substr($name, 0, self::MAX_TEXT, 'UTF-8'),
                'symbol' => mb_substr(trim((string) $r['symbol']), 0, self::MAX_SYMBOL, 'UTF-8'),
                'farbe'  => (int) $r['farbe'],
            ];
        }
        return $erg;
    }

    /** <topic>/werte/<id> {"w": [formatierter Text je belegter Reihe]} (retained, nur bei Aenderung, kacheln-5 4). */
    private function werteSenden(int $id, array $k, bool $erzwingen): void
    {
        $texte = [];
        foreach ($this->werteBelegt($k) as $r) {
            $texte[] = $this->formatiert($r['vid']);
        }
        $json = (string) json_encode(['w' => $texte], JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Werte_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Werte_' . $id, $hash);
        $this->veroeffentlichen('werte/' . $id, $json, true);
    }

    // ---- Wetter-Kachel (docs/schnittstelle-kacheln-6.md) ---------------

    /** optionen.wetter normalisiert (tolerant; beim Speichern schon geprueft): ['instanz', 'tage' 0-7]. */
    private function wetterOptionen(array $o): array
    {
        $w = is_array($o['wetter'] ?? null) ? $o['wetter'] : [];
        $instanz = isset($w['instanz']) && is_numeric($w['instanz']) ? max(0, (int) $w['instanz']) : 0;
        $tage = isset($w['tage']) && is_numeric($w['tage']) ? (int) $w['tage'] : 5;
        return ['instanz' => $instanz, 'tage' => max(0, min(self::WETTER_MAX_TAGE, $tage))];
    }

    /** Ist $inst eine Instanz des Moduls "Wetter (Open-Meteo)"? */
    private function wetterInstanzOk(int $inst): bool
    {
        if ($inst <= 0 || !IPS_InstanceExists($inst)) {
            return false;
        }
        try {
            $i = IPS_GetInstance($inst);
        } catch (Throwable $e) {
            return false;
        }
        return strcasecmp((string) ($i['ModuleInfo']['ModuleID'] ?? ''), self::WETTER_MODUL) === 0;
    }

    /** Variable "LetzteAktualisierung" einer Wetter-Instanz (0 = keine). */
    private function wetterVariable(int $instanz): int
    {
        return $this->wetterInstanzOk($instanz) ? $this->kalenderVariable($instanz) : 0;
    }

    /** Zahl oder null (fehlende Werte bleiben null statt 0). */
    private function wetterZahl($w, int $stellen = 1): ?float
    {
        return is_numeric($w) ? round((float) $w, $stellen) : null;
    }

    /** Symbolname (FontAwesome) fuer das Display; leer/ungueltig -> "cloud". */
    private function wetterSymbol($s): string
    {
        $s = is_string($s) ? trim($s) : '';
        return ($s !== '' && strlen($s) <= self::MAX_SYMBOL && preg_match('/^[a-z0-9-]+$/', $s) === 1) ? $s : 'cloud';
    }

    /**
     * Paket <topic>/wetter/<id> aus WTR_Daten() (kacheln-6 2), "tage" auf optionen.wetter.tage gekuerzt.
     * Ohne Instanz/Modul/Daten: {"v":1,"ts":0,"jetzt":null,"tage":[]}.
     */
    private function wetterPaket(array $o): array
    {
        $opt = $this->wetterOptionen($o);
        $paket = ['v' => 1, 'ts' => 0, 'jetzt' => null, 'tage' => []];
        if (!$this->wetterInstanzOk($opt['instanz']) || !function_exists('WTR_Daten')) {
            return $paket;
        }
        $roh = null;
        try {
            $roh = json_decode((string) WTR_Daten($opt['instanz']), true);
        } catch (Throwable $e) {
            $this->SendDebug('Wetter', 'WTR_Daten(' . $opt['instanz'] . '): ' . $e->getMessage(), 0);
        }
        if (!is_array($roh)) {
            return $paket;
        }
        $paket['ts'] = isset($roh['ts']) && is_numeric($roh['ts']) ? (int) $roh['ts'] : 0;
        // "jetzt" darf null sein (noch kein Abruf)
        $j = $roh['jetzt'] ?? null;
        if (is_array($j)) {
            $paket['jetzt'] = [
                't'    => $this->wetterZahl($j['t'] ?? null),
                'g'    => $this->wetterZahl($j['g'] ?? null),
                'rh'   => is_numeric($j['rh'] ?? null) ? (int) round((float) $j['rh']) : null,
                'wind' => is_numeric($j['wind'] ?? null) ? (int) round((float) $j['wind']) : null,
                'n'    => $this->wetterZahl($j['n'] ?? null),
                'code' => is_numeric($j['code'] ?? null) ? (int) $j['code'] : -1,
                'sym'  => $this->wetterSymbol($j['sym'] ?? ''),
                'txt'  => $this->kalenderText($j['txt'] ?? ''),
            ];
        }
        $tage = is_array($roh['tage'] ?? null) ? array_values($roh['tage']) : [];
        foreach (array_slice($tage, 0, $opt['tage']) as $t) {
            if (!is_array($t)) {
                continue;
            }
            $paket['tage'][] = [
                'd'   => is_string($t['d'] ?? null) ? substr($t['d'], 0, 10) : '',
                'wt'  => $this->kalenderText($t['wt'] ?? ''),
                'sym' => $this->wetterSymbol($t['sym'] ?? ''),
                'txt' => $this->kalenderText($t['txt'] ?? ''),
                'max' => $this->wetterZahl($t['max'] ?? null),
                'min' => $this->wetterZahl($t['min'] ?? null),
                'rp'  => is_numeric($t['rp'] ?? null) ? (int) round((float) $t['rp']) : 0,
                'rmm' => $this->wetterZahl($t['rmm'] ?? null) ?? 0.0,
            ];
        }
        return $paket;
    }

    /** <topic>/wetter/<id> (retained, nur bei Aenderung, kacheln-6 3). */
    private function wetterSenden(int $id, array $k, bool $erzwingen): void
    {
        $paket = $this->wetterPaket($this->optionen($k));
        $json = (string) json_encode($paket, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_PRESERVE_ZERO_FRACTION);
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Wetter_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Wetter_' . $id, $hash);
        $this->veroeffentlichen('wetter/' . $id, $json, true);
    }

    // ---- Rollo, Heizung, Gehe zu Seite (docs/schnittstelle-kacheln-7.md) ----

    /** Objekt-ID aus den Optionen (tolerant): Zahl >= 0, sonst 0. */
    private function optionenID($w): int
    {
        return is_numeric($w) ? max(0, (int) $w) : 0;
    }

    /**
     * optionen.rollo normalisiert (tolerant; beim Speichern schon geprueft):
     * ['zustand', 'ziel', 'hoch', 'runter', 'skript']; hoch/runter leer -> "0" / "100".
     */
    private function rolloOptionen(array $o): array
    {
        $r = is_array($o['rollo'] ?? null) ? $o['rollo'] : [];
        $erg = [
            'zustand' => $this->optionenID($r['zustand'] ?? 0),
            'ziel'    => $this->optionenID($r['ziel'] ?? 0),
            'skript'  => $this->optionenID($r['skript'] ?? 0),
        ];
        foreach (['hoch' => self::ROLLO_HOCH, 'runter' => self::ROLLO_RUNTER] as $feld => $standard) {
            $w = $r[$feld] ?? $standard;
            if (is_bool($w)) {
                $w = $w ? 'true' : 'false';
            }
            $w = is_scalar($w) ? trim((string) $w) : '';
            $erg[$feld] = $w === '' ? $standard : $w;
        }
        return $erg;
    }

    /** Ziel-Variable eines Rollos (0 = dieselbe wie "zustand", kacheln-7 2.1). */
    private function rolloZiel(array $r): int
    {
        return $r['ziel'] > 0 ? $r['ziel'] : $r['zustand'];
    }

    /** Rollo steuerbar? Skript vorhanden oder Ziel-Variable vorhanden mit Aktion (kacheln-7 2.2). */
    private function rolloSteuerbar(array $r): bool
    {
        if ($r['skript'] > 0 && IPS_ScriptExists($r['skript'])) {
            return true;
        }
        $ziel = $this->rolloZiel($r);
        return $ziel > 0 && IPS_VariableExists($ziel) && HasAction($ziel);
    }

    /**
     * Text aus dem Editor ("hoch"/"runter") passend zum Variablentyp umwandeln (kacheln-7 2.1):
     * bool "true"/"1" -> true; int/float mit Komma oder Punkt; string unveraendert. null = keine Zahl.
     */
    private function rolloWert(int $vid, string $text)
    {
        $t = trim($text);
        $zahl = str_replace(',', '.', $t);
        switch (IPS_GetVariable($vid)['VariableType']) {
            case VARIABLETYPE_BOOLEAN:
                return in_array(strtolower($t), ['true', '1'], true);
            case VARIABLETYPE_INTEGER:
                return is_numeric($zahl) ? (int) round((float) $zahl) : null;
            case VARIABLETYPE_FLOAT:
                return is_numeric($zahl) ? (float) $zahl : null;
            default:
                return $text;
        }
    }

    /** aktion/<id> "hoch" | "runter": Skript starten bzw. RequestAction auf die Ziel-Variable (kacheln-7 2.1, 2.3). */
    private function rolloAktion(int $id, array $k, string $payload): void
    {
        $richtung = trim($payload);
        if ($richtung !== 'hoch' && $richtung !== 'runter') {
            $this->SendDebug('Rollo', 'Kachel ' . $id . ': unbekannte Aktion „' . $payload . '“', 0);
            return;
        }
        $r = $this->rolloOptionen($this->optionen($k));
        if ($r['skript'] > 0 && IPS_ScriptExists($r['skript'])) {
            IPS_RunScriptEx($r['skript'], [
                'VALUE'    => $richtung,
                'SENDER'   => 'Wanddisplay',
                'INSTANCE' => $this->InstanceID,
                'KACHEL'   => $id,
            ]);
            return;
        }
        $ziel = $this->rolloZiel($r);
        if ($ziel <= 0 || !IPS_VariableExists($ziel) || !HasAction($ziel)) {
            $this->SendDebug('Rollo', 'Kachel ' . $id . ': keine Ziel-Variable mit Aktion', 0);
            return;
        }
        $wert = $this->rolloWert($ziel, $r[$richtung]);
        if ($wert === null) {
            $this->SendDebug('Rollo', 'Kachel ' . $id . ': „' . $r[$richtung] . '“ ist keine Zahl', 0);
            return;
        }
        RequestAction($ziel, $wert);
    }

    /** optionen.heizung normalisiert (tolerant): ['soll', 'ist', 'min', 'max', 'schritt'] (0 = leer). */
    private function heizungOptionen(array $o): array
    {
        $h = is_array($o['heizung'] ?? null) ? $o['heizung'] : [];
        $zahl = function ($w): float {
            return is_numeric($w) && is_finite((float) $w) ? (float) $w : 0.0;
        };
        return [
            'soll'    => $this->optionenID($h['soll'] ?? 0),
            'ist'     => $this->optionenID($h['ist'] ?? 0),
            'min'     => $zahl($h['min'] ?? 0),
            'max'     => $zahl($h['max'] ?? 0),
            'schritt' => $zahl($h['schritt'] ?? 0),
        ];
    }

    /** Heizung steuerbar? Soll-Variable vorhanden mit Aktion. */
    private function heizungSteuerbar(array $h): bool
    {
        return $h['soll'] > 0 && IPS_VariableExists($h['soll']) && HasAction($h['soll']);
    }

    /**
     * Bereich des Drehreglers (kacheln-7 3.1): Editor-Felder min/max/schritt (leer/0 -> aus Profil bzw. Darstellung
     * der Soll-Variable: MinValue/MaxValue/StepSize), sonst 5 / 30 / 0,5. Rueckgabe ['min', 'max', 'schritt'].
     */
    private function heizungBereich(array $h): array
    {
        $pMin = null;
        $pMax = null;
        $pSchritt = null;
        $vid = (int) $h['soll'];
        if ($vid > 0 && IPS_VariableExists($vid)) {
            try {
                $v = IPS_GetVariable($vid);
                $d = $this->darstellung($vid, $v);
                $profilName = (string) ($v['VariableCustomProfile'] ?? '');
                if ($profilName === '') {
                    $profilName = (string) ($v['VariableProfile'] ?? '');
                }
                if ($profilName === '') {
                    $profilName = $d['profil'];
                }
                if ($profilName !== '' && IPS_VariableProfileExists($profilName)) {
                    $p = IPS_GetVariableProfile($profilName);
                    if (is_numeric($p['MinValue'] ?? null) && is_numeric($p['MaxValue'] ?? null)) {
                        $pMin = (float) $p['MinValue'];
                        $pMax = (float) $p['MaxValue'];
                    }
                    if (is_numeric($p['StepSize'] ?? null)) {
                        $pSchritt = (float) $p['StepSize'];
                    }
                }
                // Symcon-8-Darstellung hat Vorrang (wie variablenInfo)
                if ($d['min'] !== null && $d['max'] !== null) {
                    $pMin = $d['min'];
                    $pMax = $d['max'];
                }
                if ($d['schritt'] !== null) {
                    $pSchritt = $d['schritt'];
                }
            } catch (Throwable $e) {
                $this->SendDebug('Heizung', 'Profil von #' . $vid . ': ' . $e->getMessage(), 0);
            }
        }
        // Profile ohne Bereich (z. B. 0/0) nicht verwenden
        if ($pMin === null || $pMax === null || !is_finite($pMin) || !is_finite($pMax) || $pMax <= $pMin) {
            $pMin = null;
            $pMax = null;
        }
        $min = $h['min'] != 0.0 ? $h['min'] : ($pMin ?? self::HEIZUNG_MIN);
        $max = $h['max'] != 0.0 ? $h['max'] : ($pMax ?? self::HEIZUNG_MAX);
        if ($max <= $min) {
            $min = self::HEIZUNG_MIN;
            $max = self::HEIZUNG_MAX;
        }
        if ($h['schritt'] > 0) {
            $schritt = $h['schritt'];
        } elseif ($pSchritt !== null && is_finite($pSchritt) && $pSchritt > 0) {
            $schritt = $pSchritt;
        } else {
            $schritt = self::HEIZUNG_SCHRITT;
        }
        $schritt = min($schritt, $max - $min);
        return ['min' => $min, 'max' => $max, 'schritt' => $schritt];
    }

    /**
     * Paket <topic>/heizung/<id> (kacheln-7 3.3): {"soll": Zahl, "st": Soll formatiert, "it": Ist formatiert}.
     * "soll"/"st" fehlen ohne Soll-Variable, "it" ohne Ist-Variable.
     */
    private function heizungPaket(array $o): array
    {
        $h = $this->heizungOptionen($o);
        $paket = [];
        if ($h['soll'] > 0 && IPS_VariableExists($h['soll'])) {
            try {
                $w = @GetValue($h['soll']);
            } catch (Throwable $e) {
                $w = null;
            }
            $paket['soll'] = is_numeric($w) && is_finite((float) $w) ? round((float) $w, 3) : 0.0;
            $paket['st'] = $this->formatiert($h['soll']);
        }
        if ($h['ist'] > 0 && IPS_VariableExists($h['ist'])) {
            $paket['it'] = $this->formatiert($h['ist']);
        }
        return $paket;
    }

    /** <topic>/heizung/<id> (retained, nur bei Aenderung, kacheln-7 3.3). */
    private function heizungSenden(int $id, array $k, bool $erzwingen): void
    {
        $paket = $this->heizungPaket($this->optionen($k));
        $json = count($paket) > 0
            ? (string) json_encode($paket, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_PRESERVE_ZERO_FRACTION)
            : '{}';
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Heizung_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Heizung_' . $id, $hash);
        $this->veroeffentlichen('heizung/' . $id, $json, true);
    }

    /**
     * aktion/<id> "soll:21.5" (Punkt als Dezimaltrenner): auf [min, max] begrenzen, auf "schritt" runden,
     * RequestAction auf die Soll-Variable (kacheln-7 3.3).
     */
    private function heizungAktion(int $id, array $k, string $payload): void
    {
        $p = trim($payload);
        $zahl = strpos($p, 'soll:') === 0 ? str_replace(',', '.', trim(substr($p, 5))) : '';
        if ($zahl === '' || !is_numeric($zahl) || !is_finite((float) $zahl)) {
            $this->SendDebug('Heizung', 'Kachel ' . $id . ': unbekannte Aktion „' . $payload . '“', 0);
            return;
        }
        $h = $this->heizungOptionen($this->optionen($k));
        if (!$this->heizungSteuerbar($h)) {
            $this->SendDebug('Heizung', 'Kachel ' . $id . ': keine Soll-Variable mit Aktion', 0);
            return;
        }
        $b = $this->heizungBereich($h);
        $w = max($b['min'], min($b['max'], (float) $zahl));
        if ($b['schritt'] > 0) {
            $w = round($w / $b['schritt']) * $b['schritt'];
            $w = max($b['min'], min($b['max'], $w));
        }
        $w = round($w, 4);   // Rundungsreste (z. B. 21.500000001) entfernen
        if (IPS_GetVariable($h['soll'])['VariableType'] === VARIABLETYPE_INTEGER) {
            RequestAction($h['soll'], (int) round($w));
        } else {
            RequestAction($h['soll'], (float) $w);
        }
    }

    /** optionen.seite.ziel (0-basierter Seitenindex, kacheln-7 4.1); ungueltig -> 0. */
    private function seiteZiel(array $o): int
    {
        $s = is_array($o['seite'] ?? null) ? $o['seite'] : [];
        return $this->optionenID($s['ziel'] ?? 0);
    }

    // ------------------------------------------------------------------
    // Firmware-Update aus Symcon (docs/schnittstelle-firmware-update.md)
    // ------------------------------------------------------------------

    /**
     * P4D_FirmwareAktualisieren: passende Firmware aus dem Ordner per MQTT-Auftrag (<topic>/update) an dieses
     * Display schicken (4.1). Meldung per echo (Konsolen-Knopf); false bei Problem.
     */
    public function FirmwareAktualisieren(bool $erzwingen): bool
    {
        $text = '';
        $ok = $this->firmwareStarten($erzwingen, $text);
        echo $text;
        return $ok;
    }

    /**
     * P4D_FirmwareAlleAktualisieren: alle Displays (Instanzen dieses Moduls), die online sind und fuer die eine
     * andere Version im Ordner liegt, nacheinander aktualisieren (Warteschlange in dieser Instanz, 4.2).
     */
    public function FirmwareAlleAktualisieren(): string
    {
        $ok = false;
        return $this->firmwareAlle($ok);
    }

    /**
     * P4D_FirmwareZustand: {"modell","version","verfuegbar","zustand","prozent","text","zeit"} (4.1),
     * zusaetzlich "online" und "meldung" (letzte Meldung von FirmwareAktualisieren) fuer die Warteschlange.
     */
    public function FirmwareZustand(): string
    {
        $z = $this->firmwareZustandLesen();
        $modell = $this->firmwareModell();
        $datei = $this->firmwareDatei($modell);
        return (string) json_encode([
            'modell'     => $modell,
            'version'    => $this->gemeldet()['version'],
            'verfuegbar' => $datei === null ? '' : $datei['version'],
            'zustand'    => $z['zustand'],
            'prozent'    => $z['prozent'],
            'text'       => $z['text'],
            'zeit'       => $z['zeit'],
            'online'     => (bool) $this->GetValue('Online'),
            'meldung'    => $this->GetBuffer('FirmwareMeldung'),
        ], JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
    }

    /** Gemeinsamer Ordner aller Instanzen (1); wird bei Bedarf angelegt. */
    private function firmwareOrdner(): string
    {
        $ordner = IPS_GetKernelDir() . 'wanddisplay-firmware' . DIRECTORY_SEPARATOR;
        if (!is_dir($ordner)) {
            @mkdir($ordner, 0775, true);
        }
        return $ordner;
    }

    /** Modell fuer die Firmware: gemeldetes Modell (hallo), ersatzweise Eigenschaft "Displaytyp" (3). */
    private function firmwareModell(): string
    {
        $modell = $this->gemeldet()['modell'];
        return isset(self::FIRMWARE_PROJEKTE[$modell]) ? $modell : $this->displayTyp();
    }

    /** Textfeld aus dem .bin-Kopf (bis zum ersten \0, nur druckbares ASCII). */
    private function firmwareFeld(string $kopf, int $start, int $laenge): string
    {
        $s = substr($kopf, $start, $laenge);
        $ende = strpos($s, "\0");
        if ($ende !== false) {
            $s = substr($s, 0, $ende);
        }
        return $this->kurzText($s, $laenge);
    }

    /**
     * Kopf einer .bin pruefen (1): Byte 0 = 0xE9, Magic 0xABCD5432 ab Byte 32, Projektname aus der Tabelle,
     * Groesse 64 KB bis 8 MB. Liefert modell, projekt, datei, version, zeit, datum, idf, groesse; sonst null + $fehler.
     */
    private function firmwareKopf(string $kopf, int $groesse, string &$fehler): ?array
    {
        if (strlen($kopf) < 176 || ord($kopf[0]) !== 0xE9) {
            $fehler = 'Keine ESP32-Firmware (das erste Byte muss 0xE9 sein).';
            return null;
        }
        $magic = unpack('V', substr($kopf, 32, 4));
        if (!is_array($magic) || (int) $magic[1] !== self::FIRMWARE_MAGIC) {
            $fehler = 'Keine App-Beschreibung im Firmware-Kopf (Magic falsch).';
            return null;
        }
        $projekt = $this->firmwareFeld($kopf, 80, 32);
        $modell = array_search($projekt, self::FIRMWARE_PROJEKTE, true);
        if ($modell === false) {
            $fehler = 'Unbekannter Projektname „' . $projekt . '“ (erwartet: ' . implode(', ', self::FIRMWARE_PROJEKTE) . ').';
            return null;
        }
        if ($groesse < self::FIRMWARE_MIN || $groesse > self::FIRMWARE_MAX) {
            $fehler = 'Größe ' . $groesse . ' Byte unzulässig (erlaubt 64 KB bis 8 MB).';
            return null;
        }
        $version = $this->firmwareFeld($kopf, 48, 32);
        if ($version === '') {
            $fehler = 'Keine Version im Firmware-Kopf.';
            return null;
        }
        return [
            'modell'  => (string) $modell,
            'projekt' => $projekt,
            'datei'   => $projekt . '.bin',
            'version' => $version,
            'zeit'    => $this->firmwareFeld($kopf, 112, 16),
            'datum'   => $this->firmwareFeld($kopf, 128, 16),
            'idf'     => $this->firmwareFeld($kopf, 144, 32),
            'groesse' => $groesse,
        ];
    }

    /** Gueltige Firmware-Datei fuer ein Modell im Ordner (mit "pfad"), sonst null. */
    private function firmwareDatei(string $modell): ?array
    {
        if (!isset(self::FIRMWARE_PROJEKTE[$modell])) {
            return null;
        }
        $pfad = $this->firmwareOrdner() . self::FIRMWARE_PROJEKTE[$modell] . '.bin';
        clearstatcache(true, $pfad);
        if (!is_file($pfad)) {
            return null;
        }
        $groesse = @filesize($pfad);
        $f = $groesse === false ? false : @fopen($pfad, 'rb');
        if ($f === false) {
            return null;
        }
        $kopf = (string) fread($f, 256);
        fclose($f);
        $fehler = '';
        $info = $this->firmwareKopf($kopf, (int) $groesse, $fehler);
        if ($info === null || $info['modell'] !== $modell) {
            $this->SendDebug('Firmware', basename($pfad) . ' ungültig: '
                . ($info === null ? $fehler : 'Projektname passt nicht zum Dateinamen'), 0);
            return null;
        }
        $info['pfad'] = $pfad;
        return $info;
    }

    /** Zustand des letzten Updates dieses Displays: zustand, prozent, text, zeit, ziel. */
    private function firmwareZustandLesen(): array
    {
        $d = json_decode($this->ReadAttributeString('FirmwareZustand'), true);
        if (!is_array($d)) {
            $d = [];
        }
        $z = [
            'zustand' => is_string($d['zustand'] ?? null) ? $d['zustand'] : '',
            'prozent' => max(0, min(100, (int) ($d['prozent'] ?? 0))),
            'text'    => is_string($d['text'] ?? null) ? $d['text'] : '',
            'zeit'    => (int) ($d['zeit'] ?? 0),
            'ziel'    => is_string($d['ziel'] ?? null) ? $d['ziel'] : '',
        ];
        // Laden ohne Rueckmeldung bis zum Zeitlimit (z. B. WLAN weg): nicht ewig "laeuft" anzeigen
        if (in_array($z['zustand'], ['start', 'laedt'], true) && time() - $z['zeit'] >= self::FIRMWARE_ZEITLIMIT) {
            $z['zustand'] = 'fehler';
            $z['text'] = 'Keine Rückmeldung vom Display (bei ' . $z['prozent'] . ' %)';
            $z['ziel'] = '';
        }
        // Auftrag geschickt, aber das Display hat nicht reagiert (keine Meldung "start")
        if ($z['zustand'] === 'angefordert' && time() - $z['zeit'] >= self::FIRMWARE_ANTWORT) {
            $z['zustand'] = 'fehler';
            $z['text'] = 'Das Display hat nicht auf den Auftrag geantwortet';
            $z['ziel'] = '';
        }
        return $z;
    }

    /** Zustand merken (Attribut) und in der Variable "FirmwareUpdate" anzeigen (4.3). */
    private function firmwareZustandSetzen(string $zustand, int $prozent, string $text, string $ziel): void
    {
        $this->WriteAttributeString('FirmwareZustand', (string) json_encode([
            'zustand' => $zustand,
            'prozent' => $prozent,
            'text'    => $text,
            'zeit'    => time(),
            'ziel'    => $ziel,
        ], JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE));
        $anzeige = $text;
        if ($zustand === 'laedt' && strpos($text, '%') === false) {
            $anzeige .= ' (' . $prozent . ' %)';
        }
        $this->SetValue('FirmwareUpdate', $anzeige);
    }

    /** Laeuft gerade ein Update (start/laedt, letzte Meldung juenger als das Zeitlimit)? */
    private function firmwareLaeuft(array $z): bool
    {
        if (($z['zustand'] ?? '') === 'angefordert') {
            return time() - (int) ($z['zeit'] ?? 0) < self::FIRMWARE_ANTWORT;
        }
        return in_array($z['zustand'] ?? '', ['start', 'laedt'], true)
            && time() - (int) ($z['zeit'] ?? 0) < self::FIRMWARE_ZEITLIMIT;
    }

    /** Text vom Display: Steuerzeichen entfernen, kuerzen (UTF-8). */
    private function firmwareText($wert): string
    {
        if (!is_scalar($wert)) {
            return '';
        }
        $s = (string) preg_replace('/[\x00-\x1F\x7F]/u', '', (string) $wert);
        return mb_substr(trim($s), 0, 120);
    }

    /** Auftrag senden und Meldung merken (Buffer "FirmwareMeldung" fuer P4D_FirmwareZustand). */
    private function firmwareStarten(bool $erzwingen, string &$text): bool
    {
        $ok = $this->firmwareAuftrag($erzwingen, $text);
        $this->SetBuffer('FirmwareMeldung', $text);
        $this->SendDebug('Firmware', $text, 0);
        return $ok;
    }

    /** Pruefungen aus 4.1 und Auftrag <topic>/update (2.1, QoS 0, nicht retained). */
    private function firmwareAuftrag(bool $erzwingen, string &$text): bool
    {
        if (!(bool) $this->GetValue('Online')) {
            $text = 'Display offline';
            return false;
        }
        if (!$this->HasActiveParent()) {
            $text = 'Keine Verbindung zum MQTT-Server';
            return false;
        }
        $g = $this->gemeldet();
        if ($g['modell'] === '') {
            $text = 'Das Display hat kein Modell gemeldet (Firmware zu alt für Updates aus Symcon)';
            return false;
        }
        if (!isset(self::FIRMWARE_PROJEKTE[$g['modell']])) {
            $text = 'Unbekanntes Modell „' . $g['modell'] . '“';
            return false;
        }
        $datei = $this->firmwareDatei($g['modell']);
        if ($datei === null) {
            $text = 'Keine Firmware für ' . $g['modell'] . ' im Ordner ' . $this->firmwareOrdner();
            return false;
        }
        if (!$erzwingen && $datei['version'] === $g['version']) {
            $text = 'Version ' . $datei['version'] . ' läuft bereits';
            return false;
        }
        if ($this->firmwareLaeuft($this->firmwareZustandLesen())) {
            $text = 'Update läuft bereits';
            return false;
        }
        $sha = hash_file('sha256', $datei['pfad']);
        if (!is_string($sha) || strlen($sha) !== 64) {
            $text = 'Firmware-Datei nicht lesbar';
            return false;
        }
        $auftrag = [
            'pfad'      => $this->hookPfad() . '?firmware=1&k=' . $this->kameraToken(),
            'port'      => $this->webPort(),
            'version'   => $datei['version'],
            'groesse'   => $datei['groesse'],
            'sha256'    => strtolower($sha),
            'teil'      => self::FIRMWARE_TEIL,
            'erzwingen' => $erzwingen,
        ];
        $this->veroeffentlichen('update', (string) json_encode($auftrag, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES), false, 0);
        $this->firmwareZustandSetzen('angefordert', 0, 'Update auf Version ' . $datei['version'] . ' angefordert', $datei['version']);
        $text = 'Update auf Version ' . $datei['version'] . ' an das Display geschickt';
        return true;
    }

    /** Topic "update/status" (2.2) auswerten. */
    private function firmwareStatusAuswerten(string $payload): void
    {
        $d = json_decode($payload, true);
        if (!is_array($d)) {
            return;
        }
        $zustand = is_string($d['zustand'] ?? null) ? $d['zustand'] : '';
        $standard = ['start' => 'Update gestartet', 'laedt' => 'Firmware wird geladen', 'fertig' => 'Update erfolgreich',
            'fehler' => 'Update fehlgeschlagen'];
        if (!isset($standard[$zustand])) {
            return;
        }
        $prozent = is_numeric($d['prozent'] ?? null) ? max(0, min(100, (int) $d['prozent'])) : 0;
        if ($zustand === 'fertig') {
            $prozent = 100;
        }
        $text = $this->firmwareText($d['text'] ?? '');
        if ($text === '') {
            $text = $standard[$zustand];
        }
        // bei Fehler kein Ziel mehr (hallo meldet dann nichts als Erfolg)
        $ziel = $zustand === 'fehler' ? '' : $this->firmwareZustandLesen()['ziel'];
        $this->firmwareZustandSetzen($zustand, $prozent, $text, $ziel);
    }

    /**
     * Nach "hallo": Zielversion erreicht -> "Version x installiert" (4.3). Hat das Display "fertig" gemeldet und
     * laeuft danach doch eine andere Version, hat der Rueckfallschutz gegriffen -> Fehler.
     */
    private function firmwareHallo(string $version): void
    {
        if ($version === '') {
            return;
        }
        $z = $this->firmwareZustandLesen();
        if ($z['ziel'] !== '') {
            if ($version === $z['ziel']) {
                $this->firmwareZustandSetzen('fertig', 100, 'Version ' . $version . ' installiert', '');
            } elseif ($z['zustand'] === 'fertig') {
                $this->firmwareZustandSetzen('fehler', 0, 'Neue Firmware nicht übernommen, es läuft Version ' . $version, '');
            } elseif (in_array($z['zustand'], ['start', 'laedt'], true)) {
                // Neustart mitten im Download (Absturz/Stromausfall): alte Firmware laeuft weiter
                $this->firmwareZustandSetzen('fehler', 0, 'Display hat während des Updates neu gestartet (bei '
                    . $z['prozent'] . ' %), es läuft weiter Version ' . $version, '');
            }
            return;
        }
        if ((string) $this->GetValue('FirmwareUpdate') === '') {
            $this->SetValue('FirmwareUpdate', 'Version ' . $version . ' installiert');
        }
    }

    /** Label im Formular (4.4). */
    private function firmwareInfoText(): string
    {
        $version = $this->gemeldet()['version'];
        $modell = $this->firmwareModell();
        $datei = $this->firmwareDatei($modell);
        return 'Installiert: ' . ($version !== '' ? $version : 'unbekannt') . ' (' . $modell . ') · Im Ordner: '
            . ($datei !== null ? $datei['version'] : 'keine Datei');
    }

    /** P4D_FirmwareZustand einer Instanz dieses Moduls (eigene direkt), normalisiert; null bei Fehler. */
    private function firmwareZustandVon(int $id): ?array
    {
        try {
            $json = $id === $this->InstanceID ? $this->FirmwareZustand() : @P4D_FirmwareZustand($id);
        } catch (Throwable $e) {
            return null;
        }
        $z = is_string($json) ? json_decode($json, true) : null;
        if (!is_array($z)) {
            return null;
        }
        $text = function (string $schluessel) use ($z): string {
            return is_scalar($z[$schluessel] ?? null) ? (string) $z[$schluessel] : '';
        };
        return [
            'modell'     => $text('modell'),
            'version'    => $text('version'),
            'verfuegbar' => $text('verfuegbar'),
            'zustand'    => $text('zustand'),
            'prozent'    => (int) ($z['prozent'] ?? 0),
            'text'       => $text('text'),
            'zeit'       => (int) ($z['zeit'] ?? 0),
            'online'     => !empty($z['online']),
            'meldung'    => $text('meldung'),
        ];
    }

    /** Update fuer eine Instanz dieses Moduls starten (fremde ueber P4D_); [ok, Meldung]. */
    private function firmwareStartenFuer(int $id, bool $erzwingen): array
    {
        if ($id === $this->InstanceID) {
            $text = '';
            $ok = $this->firmwareStarten($erzwingen, $text);
            return [$ok, $text];
        }
        // P4D_FirmwareAktualisieren meldet per echo: abfangen, damit nichts in Antworten/Log landet
        ob_start();
        try {
            $ok = (bool) @P4D_FirmwareAktualisieren($id, $erzwingen);
        } catch (Throwable $e) {
            $ok = false;
            echo $e->getMessage();
        }
        $ausgabe = trim((string) ob_get_clean());
        $z = $this->firmwareZustandVon($id);
        $text = $z !== null && $z['meldung'] !== '' ? $z['meldung'] : $ausgabe;
        if ($text === '') {
            $text = $ok ? 'Update angefordert' : 'Update nicht möglich';
        }
        return [$ok, $text];
    }

    /** Warteschlange (4.2) normalisiert. */
    private function firmwareSchlange(): array
    {
        $d = json_decode($this->ReadAttributeString('FirmwareSchlange'), true);
        if (!is_array($d)) {
            $d = [];
        }
        $offen = [];
        foreach (is_array($d['offen'] ?? null) ? $d['offen'] : [] as $id) {
            $offen[] = (int) $id;
        }
        $ergebnisse = [];
        foreach (is_array($d['ergebnisse'] ?? null) ? $d['ergebnisse'] : [] as $e) {
            if (is_array($e)) {
                $ergebnisse[] = ['name' => (string) ($e['name'] ?? ''), 'ok' => !empty($e['ok']), 'text' => (string) ($e['text'] ?? '')];
            }
        }
        return [
            'offen'      => $offen,
            'aktuell'    => (int) ($d['aktuell'] ?? 0),
            'ziel'       => is_string($d['ziel'] ?? null) ? $d['ziel'] : '',
            'start'      => (int) ($d['start'] ?? 0),
            'ergebnisse' => $ergebnisse,
        ];
    }

    private function firmwareSchlangeSchreiben(array $s): void
    {
        $this->WriteAttributeString('FirmwareSchlange', (string) json_encode($s, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE));
    }

    /** Warteschlange fuellen und erstes Display starten; $ok = Schlange laeuft. */
    private function firmwareAlle(bool &$ok): string
    {
        $ok = false;
        $schlange = $this->firmwareSchlange();
        if ($schlange['aktuell'] > 0 || count($schlange['offen']) > 0) {
            return 'Die Warteschlange läuft bereits (' . (count($schlange['offen']) + ($schlange['aktuell'] > 0 ? 1 : 0))
                . ' Displays offen)';
        }
        $offen = [];
        foreach (IPS_GetInstanceListByModuleID(self::MODUL_ID) as $id) {
            $id = (int) $id;
            $z = $this->firmwareZustandVon($id);
            if ($z === null) {
                continue;
            }
            // nie zwei Displays gleichzeitig (auch kein Einzel-Update nebenher)
            if ($this->firmwareLaeuft($z)) {
                return 'Es läuft bereits ein Firmware-Update (' . IPS_GetName($id) . ')';
            }
            if ($z['online'] && $z['verfuegbar'] !== '' && $z['verfuegbar'] !== $z['version']) {
                $offen[] = $id;
            }
        }
        $anzahl = count($offen);
        $text = $anzahl . ($anzahl === 1 ? ' Display' : ' Displays') . ' in der Warteschlange';
        if ($anzahl === 0) {
            return $text;
        }
        $ok = true;
        $this->firmwareSchlangeSchreiben(['offen' => $offen, 'aktuell' => 0, 'ziel' => '', 'start' => 0, 'ergebnisse' => []]);
        $this->LogMessage('Firmware-Update: ' . $text, KL_MESSAGE);
        $this->firmwareTakt();
        return $text;
    }

    /** Ergebnis eines Displays merken und ins Log schreiben. */
    private function firmwareErgebnis(array &$s, string $name, bool $ok, string $text): void
    {
        $s['ergebnisse'][] = ['name' => $name, 'ok' => $ok, 'text' => $text];
        $this->LogMessage('Firmware-Update ' . $name . ': ' . $text, $ok ? KL_MESSAGE : KL_WARNING);
    }

    /** Timer "FirmwareTakt" (10 s): aktuelles Display pruefen, ggf. naechstes starten, am Ende Zusammenfassung. */
    private function firmwareTakt(): void
    {
        $s = $this->firmwareSchlange();
        if ($s['aktuell'] > 0) {
            $id = $s['aktuell'];
            $name = IPS_ObjectExists($id) ? IPS_GetName($id) : ('#' . $id);
            $z = IPS_InstanceExists($id) ? $this->firmwareZustandVon($id) : null;
            $ergebnis = null;
            if ($z === null) {
                $ergebnis = [false, 'Instanz nicht erreichbar'];
            } elseif ($s['ziel'] !== '' && $z['version'] === $s['ziel']) {
                $ergebnis = [true, 'Version ' . $s['ziel'] . ' installiert'];
            } elseif ($z['zustand'] === 'fehler') {
                $ergebnis = [false, $z['text'] !== '' ? $z['text'] : 'Update fehlgeschlagen'];
            } elseif (time() - $s['start'] > self::FIRMWARE_ZEITLIMIT) {
                $ergebnis = [false, 'Zeitüberschreitung'];
            }
            if ($ergebnis === null) {
                $this->SetTimerInterval('FirmwareTakt', self::FIRMWARE_TAKT);
                return;
            }
            $this->firmwareErgebnis($s, $name, $ergebnis[0], $ergebnis[1]);
            $s['aktuell'] = 0;
            $s['ziel'] = '';
            $s['start'] = 0;
        }

        // naechstes Display starten (nie zwei gleichzeitig)
        while ($s['aktuell'] === 0 && count($s['offen']) > 0) {
            $id = (int) array_shift($s['offen']);
            if (!IPS_InstanceExists($id)) {
                continue;
            }
            $name = IPS_GetName($id);
            [$ok, $text] = $this->firmwareStartenFuer($id, false);
            if ($ok) {
                $z = $this->firmwareZustandVon($id);
                $s['aktuell'] = $id;
                $s['ziel'] = $z === null ? '' : $z['verfuegbar'];
                $s['start'] = time();
                $this->LogMessage('Firmware-Update ' . $name . ': ' . $text, KL_MESSAGE);
                continue;
            }
            // inzwischen schon aktuell -> zaehlt als Erfolg
            $z = $this->firmwareZustandVon($id);
            $aktuell = $z !== null && $z['verfuegbar'] !== '' && $z['verfuegbar'] === $z['version'];
            $this->firmwareErgebnis($s, $name, $aktuell, $aktuell ? 'Version ' . $z['version'] . ' läuft bereits' : $text);
        }

        if ($s['aktuell'] > 0) {
            $this->firmwareSchlangeSchreiben($s);
            $this->SetTimerInterval('FirmwareTakt', self::FIRMWARE_TAKT);
            return;
        }

        // fertig: Zusammenfassung, Schlange leeren, Timer aus
        if (count($s['ergebnisse']) > 0) {
            $erfolgreich = 0;
            $fehler = [];
            foreach ($s['ergebnisse'] as $e) {
                if ($e['ok']) {
                    $erfolgreich++;
                } else {
                    $fehler[] = $e['name'] . ': ' . $e['text'];
                }
            }
            $text = 'Firmware-Update: ' . $erfolgreich . ' erfolgreich, ' . count($fehler) . ' Fehler';
            if (count($fehler) > 0) {
                $text .= ' (' . implode('; ', $fehler) . ')';
            }
            $this->LogMessage($text, count($fehler) > 0 ? KL_WARNING : KL_MESSAGE);
        }
        $this->WriteAttributeString('FirmwareSchlange', '{}');
        $this->SetTimerInterval('FirmwareTakt', 0);
    }

    /** ?firmware=1&k=<token>: Datei zum gemeldeten Modell ausliefern (3); fehlt sie -> 404. */
    private function firmwareAusliefern(): void
    {
        $modell = $this->firmwareModell();
        if (!isset(self::FIRMWARE_PROJEKTE[$modell])) {
            $this->hookFehler(404, 'Not Found', 'Keine Firmware für dieses Display.');
            return;
        }
        $pfad = $this->firmwareOrdner() . self::FIRMWARE_PROJEKTE[$modell] . '.bin';
        clearstatcache(true, $pfad);
        $groesse = is_file($pfad) ? @filesize($pfad) : false;
        if ($groesse === false) {
            $this->SendDebug('Firmware', 'Download: ' . basename($pfad) . ' fehlt', 0);
            $this->hookFehler(404, 'Not Found', 'Keine Firmware für ' . $modell . '.');
            return;
        }
        // Stueckweise (?ab=<start>&n=<laenge>): Grosse WebHook-Antworten kamen im Test
        // (10.12.) nicht an (nur 62 Byte), Stuecke in Kamerabild-Groesse schon.
        if (isset($_GET['ab'])) {
            $ab = max(0, (int) $_GET['ab']);
            $n = max(1, min(self::FIRMWARE_TEIL_MAX, (int) ($_GET['n'] ?? self::FIRMWARE_TEIL)));
            if ($ab >= $groesse) {
                $this->hookFehler(416, 'Range Not Satisfiable', 'Start hinter dem Dateiende.');
                return;
            }
            $n = min($n, (int) $groesse - $ab);
            $f = @fopen($pfad, 'rb');
            $stueck = false;
            if ($f !== false) {
                if (fseek($f, $ab) === 0) {
                    $stueck = stream_get_contents($f, $n);
                }
                fclose($f);
            }
            if (!is_string($stueck) || strlen($stueck) !== $n) {
                $this->hookFehler(500, 'Internal Server Error', 'Firmware-Datei nicht lesbar.');
                return;
            }
            header('Content-Type: application/octet-stream');
            header('Cache-Control: no-store');
            echo $stueck;
            return;
        }
        $this->SendDebug('Firmware', 'Download ' . basename($pfad) . ' (' . $groesse . ' Byte) an '
            . (string) ($_SERVER['REMOTE_ADDR'] ?? ''), 0);
        $inhalt = @file_get_contents($pfad);
        if (!is_string($inhalt) || strlen($inhalt) !== (int) $groesse) {
            $this->hookFehler(500, 'Internal Server Error', 'Firmware-Datei nicht lesbar.');
            return;
        }
        // Wie beim Kamerabild per echo ausgeben: Der Symcon-WebHook setzt die
        // Laenge selbst. readfile() und ein eigener Content-Length-Kopf lieferten
        // im Test (10.12.) die richtige Laenge, aber keinen Inhalt.
        header('Content-Type: application/octet-stream');
        header('Cache-Control: no-store');
        echo $inhalt;
    }

    /** GET ?api=firmware (4.5): Ordner, Dateien und alle Displays dieses Moduls. */
    private function firmwareUebersicht(): array
    {
        $dateien = [];
        foreach (array_keys(self::FIRMWARE_PROJEKTE) as $modell) {
            $d = $this->firmwareDatei($modell);
            if ($d === null) {
                continue;
            }
            $dateien[] = [
                'datei'   => $d['datei'],
                'modell'  => $modell,
                'version' => $d['version'],
                'datum'   => $d['datum'],
                'zeit'    => $d['zeit'],
                'groesse' => $d['groesse'],
            ];
        }
        $displays = [];
        foreach (IPS_GetInstanceListByModuleID(self::MODUL_ID) as $id) {
            $id = (int) $id;
            $z = $this->firmwareZustandVon($id);
            if ($z === null) {
                continue;
            }
            $displays[] = [
                'id'         => $id,
                'name'       => IPS_GetName($id),
                'modell'     => $z['modell'],
                'version'    => $z['version'],
                'verfuegbar' => $z['verfuegbar'],
                'online'     => $z['online'],
                'zustand'    => $z['zustand'],
                'prozent'    => $z['prozent'],
                'text'       => $z['text'],
            ];
        }
        return ['ordner' => $this->firmwareOrdner(), 'dateien' => $dateien, 'displays' => $displays];
    }

    /** POST ?api=firmware_hochladen (4.5): Rohdaten der .bin pruefen und unter dem Projektnamen speichern. */
    private function firmwareHochladen(): void
    {
        $body = (string) file_get_contents('php://input');
        $fehler = '';
        $info = $this->firmwareKopf(substr($body, 0, 256), strlen($body), $fehler);
        if ($info === null) {
            $this->SendDebug('Firmware', 'Hochladen abgelehnt: ' . $fehler, 0);
            $this->hookFehler(400, 'Bad Request', $fehler);
            return;
        }
        $ordner = $this->firmwareOrdner();
        if (!is_dir($ordner)) {
            $this->hookFehler(500, 'Internal Server Error', 'Ordner ' . $ordner . ' konnte nicht angelegt werden.');
            return;
        }
        // erst in eine Temp-Datei schreiben, dann umbenennen (alte Datei wird ersetzt)
        $ziel = $ordner . $info['datei'];
        $temp = $ziel . '.tmp';
        if (@file_put_contents($temp, $body) !== strlen($body) || !@rename($temp, $ziel)) {
            @unlink($temp);
            $this->hookFehler(500, 'Internal Server Error', 'Datei ' . $info['datei'] . ' konnte nicht gespeichert werden.');
            return;
        }
        $this->LogMessage('Firmware hochgeladen: ' . $info['datei'] . ' (' . $info['modell'] . ', Version '
            . $info['version'] . ')', KL_MESSAGE);
        $this->UpdateFormField('FirmwareInfo', 'caption', $this->firmwareInfoText());
        $this->jsonAntwort(['ok' => true, 'datei' => $info['datei'], 'modell' => $info['modell'], 'version' => $info['version']]);
    }

    /** POST ?api=firmware_starten (4.5): {"id":12345,"erzwingen":false} bzw. {"alle":true}. */
    private function firmwareStartenApi(string $body): array
    {
        $d = json_decode($body, true);
        if (!is_array($d)) {
            return ['ok' => false, 'text' => 'Ungültige Anfrage.'];
        }
        if (!empty($d['alle'])) {
            $ok = false;
            $text = $this->firmwareAlle($ok);
            return ['ok' => $ok, 'text' => $text];
        }
        $id = is_numeric($d['id'] ?? null) ? (int) $d['id'] : 0;
        if ($id <= 0 || !IPS_InstanceExists($id)
            || strcasecmp((string) (IPS_GetInstance($id)['ModuleInfo']['ModuleID'] ?? ''), self::MODUL_ID) !== 0) {
            return ['ok' => false, 'text' => 'Display nicht gefunden.'];
        }
        [$ok, $text] = $this->firmwareStartenFuer($id, !empty($d['erzwingen']));
        return ['ok' => $ok, 'text' => $text];
    }

    // ------------------------------------------------------------------
    // Web-Editor (WebHook /hook/p4display_<InstanzID>)
    // ------------------------------------------------------------------

    /**
     * P4D_EditorAdresse: Link fuer den Button "Editor öffnen".
     * "link:" + relativer Pfad -> die Konsole oeffnet ihn auf dem eigenen Host/Port.
     */
    public function EditorAdresse(): string
    {
        return 'link:' . $this->hookPfad();
    }

    /**
     * P4D_EditorAdresseNetz: absolute Adresse des Editors im Heimnetz
     * (z. B. zum Aufschreiben/Lesezeichen), http://<IP>:3777/hook/p4display_<ID>.
     */
    public function EditorAdresseNetz(): string
    {
        return 'http://' . $this->eigeneIP() . ':' . $this->webPort() . $this->hookPfad();
    }

    /**
     * Wird vom WebHook-Control aufgerufen.
     * Routing nur ueber Query-Parameter: ?kamera=..., ?cover=..., ?firmware=1, ?datei=..., ?api=..., sonst index.html.
     */
    protected function ProcessHookData()
    {
        // 1. Nur aus dem Heimnetz
        $adresse = (string) ($_SERVER['REMOTE_ADDR'] ?? '');
        if (!$this->istHeimnetz($adresse)) {
            $this->SendDebug('Editor', 'abgewiesen (kein Heimnetz): ' . $adresse, 0);
            $this->hookFehler(403, 'Forbidden', 'Zugriff nur aus dem Heimnetz.');
            return;
        }

        // 2. Kamerabild/Spotify-Cover/Firmware mit gueltigem Token braucht keine Anmeldung
        //    (docs/schnittstelle-kacheln-3.md 5.2, schnittstelle-kacheln-4.md 6, schnittstelle-firmware-update.md 3)
        $kamera = isset($_GET['kamera']);
        $cover = !$kamera && isset($_GET['cover']);
        $firmware = !$kamera && !$cover && isset($_GET['firmware']);
        $tokenOk = false;
        if ($kamera || $cover || $firmware) {
            $token = $_GET['k'] ?? '';
            $tokenOk = is_string($token) && $token !== '' && hash_equals($this->kameraToken(), $token);
        }

        // 3. Optional Passwort (HTTP-Basic-Auth, Benutzer "admin")
        $passwort = $this->ReadPropertyString('EditorPasswort');
        if ($passwort !== '' && !$tokenOk) {
            [$benutzer, $pw] = $this->basicAuth();
            $benutzerOk = hash_equals('admin', $benutzer);
            $pwOk = hash_equals($passwort, $pw);
            if (!$benutzerOk || !$pwOk) {
                header('WWW-Authenticate: Basic realm="Wanddisplay-Editor"');
                $this->hookFehler(401, 'Unauthorized', 'Anmeldung erforderlich.');
                return;
            }
        }

        // 4. Routing
        if ($kamera) {
            $this->kameraAusliefern();
            return;
        }
        if ($cover) {
            $this->coverAusliefern();
            return;
        }
        if ($firmware) {
            $this->firmwareAusliefern();
            return;
        }
        if (isset($_GET['api'])) {
            $api = (string) $_GET['api'];
            $methode = strtoupper((string) ($_SERVER['REQUEST_METHOD'] ?? 'GET'));
            switch ($api) {
                case 'laden':
                    $this->jsonAntwort($this->editorLaden());
                    return;
                case 'speichern':
                    if ($methode !== 'POST') {
                        header('Allow: POST');
                        $this->hookFehler(405, 'Method Not Allowed', 'Speichern nur per POST.');
                        return;
                    }
                    $this->jsonAntwort($this->editorSpeichern((string) file_get_contents('php://input')));
                    return;
                case 'bibliothek':
                    $this->jsonAntwort($this->editorBibliothek());
                    return;
                case 'werte':
                    $this->jsonAntwort($this->editorWerte((string) ($_GET['ids'] ?? '')));
                    return;
                case 'verlauf':
                    $this->jsonAntwort($this->editorVerlauf((string) ($_GET['id'] ?? ''), (string) ($_GET['stunden'] ?? '')));
                    return;
                case 'vorschau':
                    if ($methode !== 'POST') {
                        header('Allow: POST');
                        $this->hookFehler(405, 'Method Not Allowed', 'Vorschau nur per POST.');
                        return;
                    }
                    $this->jsonAntwort($this->editorVorschau((string) file_get_contents('php://input')));
                    return;
                case 'firmware':
                    $this->jsonAntwort($this->firmwareUebersicht());
                    return;
                case 'firmware_hochladen':
                    if ($methode !== 'POST') {
                        header('Allow: POST');
                        $this->hookFehler(405, 'Method Not Allowed', 'Hochladen nur per POST.');
                        return;
                    }
                    $this->firmwareHochladen();
                    return;
                case 'firmware_starten':
                    if ($methode !== 'POST') {
                        header('Allow: POST');
                        $this->hookFehler(405, 'Method Not Allowed', 'Starten nur per POST.');
                        return;
                    }
                    $this->jsonAntwort($this->firmwareStartenApi((string) file_get_contents('php://input')));
                    return;
            }
            $this->hookFehler(404, 'Not Found', 'Unbekannte Funktion.');
            return;
        }

        $datei = isset($_GET['datei']) ? (string) $_GET['datei'] : 'index.html';
        $this->dateiAusliefern($datei);
    }

    private function hookPfad(): string
    {
        return '/hook/p4display_' . $this->InstanceID;
    }

    /** Hook beim WebHook-Control eintragen (bzw. auf diese Instanz umbiegen). */
    private function hookEintragen(): void
    {
        $ids = IPS_GetInstanceListByModuleID(self::WEBHOOK_CONTROL);
        if (count($ids) === 0) {
            $this->SendDebug('Editor', 'Kein WebHook-Control gefunden', 0);
            return;
        }
        $wid = (int) $ids[0];
        $hooks = json_decode((string) IPS_GetProperty($wid, 'Hooks'), true);
        if (!is_array($hooks)) {
            $hooks = [];
        }
        $pfad = $this->hookPfad();
        $gefunden = false;
        foreach ($hooks as $i => $h) {
            if (is_array($h) && (string) ($h['Hook'] ?? '') === $pfad) {
                if ((int) ($h['TargetID'] ?? 0) === $this->InstanceID) {
                    return; // schon richtig eingetragen
                }
                $hooks[$i]['TargetID'] = $this->InstanceID;
                $gefunden = true;
            }
        }
        if (!$gefunden) {
            $hooks[] = ['Hook' => $pfad, 'TargetID' => $this->InstanceID];
        }
        IPS_SetProperty($wid, 'Hooks', (string) json_encode(array_values($hooks), JSON_UNESCAPED_SLASHES));
        IPS_ApplyChanges($wid);
        $this->SendDebug('Editor', 'WebHook eingetragen: ' . $pfad, 0);
    }

    /** Hook wieder austragen (defensiv: WebHook-Control kann fehlen). */
    private function hookAustragen(): void
    {
        $pfad = $this->hookPfad();
        foreach (IPS_GetInstanceListByModuleID(self::WEBHOOK_CONTROL) as $wid) {
            $wid = (int) $wid;
            if (!IPS_InstanceExists($wid)) {
                continue;
            }
            $hooks = json_decode((string) IPS_GetProperty($wid, 'Hooks'), true);
            if (!is_array($hooks)) {
                continue;
            }
            $neu = [];
            foreach ($hooks as $h) {
                if (is_array($h) && (string) ($h['Hook'] ?? '') === $pfad) {
                    continue;
                }
                $neu[] = $h;
            }
            if (count($neu) !== count($hooks)) {
                IPS_SetProperty($wid, 'Hooks', (string) json_encode($neu, JSON_UNESCAPED_SLASHES));
                IPS_ApplyChanges($wid);
            }
        }
    }

    // ---- Antworten ---------------------------------------------------

    private function hookFehler(int $code, string $status, string $text): void
    {
        http_response_code($code);
        header('HTTP/1.1 ' . $code . ' ' . $status);
        header('Content-Type: text/plain; charset=utf-8');
        header('Cache-Control: no-cache');
        echo $text;
    }

    private function jsonAntwort(array $daten): void
    {
        header('Content-Type: application/json; charset=utf-8');
        header('Cache-Control: no-cache');
        $json = json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
        if ($json === false) {
            $json = '{"ok":false,"fehler":"Antwort konnte nicht erzeugt werden."}';
        }
        echo $json;
    }

    /** Datei aus dem Ordner editor/ ausliefern (kein Ausbruch aus dem Ordner). */
    private function dateiAusliefern(string $datei): void
    {
        $typen = [
            'html' => 'text/html; charset=utf-8',
            'css'  => 'text/css; charset=utf-8',
            'js'   => 'text/javascript; charset=utf-8',
            'json' => 'application/json; charset=utf-8',
            'ttf'  => 'font/ttf',
            'svg'  => 'image/svg+xml',
            'png'  => 'image/png',
        ];
        $basis = realpath(__DIR__ . '/editor');
        $datei = str_replace('\\', '/', $datei);
        if ($basis === false || $datei === '' || strpos($datei, "\0") !== false || strpos($datei, '..') !== false) {
            $this->hookFehler(404, 'Not Found', 'Datei nicht gefunden.');
            return;
        }
        $pfad = realpath($basis . DIRECTORY_SEPARATOR . ltrim($datei, '/'));
        if ($pfad === false || !is_file($pfad) || strpos($pfad, $basis . DIRECTORY_SEPARATOR) !== 0) {
            $this->hookFehler(404, 'Not Found', 'Datei nicht gefunden.');
            return;
        }
        $endung = strtolower(pathinfo($pfad, PATHINFO_EXTENSION));
        if (!isset($typen[$endung])) {
            $this->hookFehler(404, 'Not Found', 'Datei nicht gefunden.');
            return;
        }
        $inhalt = file_get_contents($pfad);
        if ($inhalt === false) {
            $this->hookFehler(404, 'Not Found', 'Datei nicht lesbar.');
            return;
        }
        header('Content-Type: ' . $typen[$endung]);
        if ($endung === 'ttf') {
            header('Cache-Control: public, max-age=31536000');
        } elseif ($endung === 'svg' || $endung === 'png') {
            header('Cache-Control: public, max-age=86400');
        } else {
            header('Cache-Control: no-cache');
        }
        echo $inhalt;
    }

    // ---- Zugriffsschutz ----------------------------------------------

    /** Private Netze: 10/8, 172.16/12, 192.168/16, 127/8, ::1, fc00::/7, fe80::/10 (auch ::ffff:a.b.c.d). */
    private function istHeimnetz(string $adresse): bool
    {
        $a = trim($adresse);
        if ($a === '') {
            return false;
        }
        if ($a[0] === '[') {                       // [::1]:1234 bzw. [::1]
            $ende = strpos($a, ']');
            $a = $ende === false ? substr($a, 1) : substr($a, 1, $ende - 1);
        }
        $zone = strpos($a, '%');                    // fe80::1%eth0
        if ($zone !== false) {
            $a = substr($a, 0, $zone);
        }
        if (stripos($a, '::ffff:') === 0 && filter_var(substr($a, 7), FILTER_VALIDATE_IP, FILTER_FLAG_IPV4) !== false) {
            $a = substr($a, 7);
        }
        if (filter_var($a, FILTER_VALIDATE_IP, FILTER_FLAG_IPV4) !== false) {
            return $this->istPrivatIPv4($a, true);
        }
        if (filter_var($a, FILTER_VALIDATE_IP, FILTER_FLAG_IPV6) === false) {
            return false;
        }
        $bin = @inet_pton($a);
        if (!is_string($bin) || strlen($bin) !== 16) {
            return false;
        }
        if ($bin === str_repeat("\0", 15) . "\1") {                      // ::1
            return true;
        }
        if (substr($bin, 0, 12) === str_repeat("\0", 10) . "\xff\xff") { // IPv4-mapped
            $v4 = inet_ntop(substr($bin, 12));
            return is_string($v4) && $this->istPrivatIPv4($v4, true);
        }
        $b0 = ord($bin[0]);
        $b1 = ord($bin[1]);
        if (($b0 & 0xFE) === 0xFC) {                                     // fc00::/7
            return true;
        }
        return $b0 === 0xFE && ($b1 & 0xC0) === 0x80;                    // fe80::/10
    }

    private function istPrivatIPv4(string $ip, bool $mitLoopback): bool
    {
        $n = ip2long($ip);
        if ($n === false) {
            return false;
        }
        $netze = [['10.0.0.0', 8], ['172.16.0.0', 12], ['192.168.0.0', 16]];
        if ($mitLoopback) {
            $netze[] = ['127.0.0.0', 8];
        }
        foreach ($netze as [$netz, $bits]) {
            $maske = (-1 << (32 - $bits)) & 0xFFFFFFFF;
            if (($n & $maske) === (((int) ip2long($netz)) & $maske)) {
                return true;
            }
        }
        return false;
    }

    /** Benutzer/Passwort aus HTTP-Basic-Auth; leer, wenn nicht vorhanden. */
    private function basicAuth(): array
    {
        if (isset($_SERVER['PHP_AUTH_USER'])) {
            return [(string) $_SERVER['PHP_AUTH_USER'], (string) ($_SERVER['PHP_AUTH_PW'] ?? '')];
        }
        // Rueckfall: Kopfzeile selbst auswerten
        $kopf = (string) ($_SERVER['HTTP_AUTHORIZATION'] ?? ($_SERVER['REDIRECT_HTTP_AUTHORIZATION'] ?? ''));
        if (stripos($kopf, 'Basic ') === 0) {
            $roh = base64_decode(trim(substr($kopf, 6)), true);
            if (is_string($roh) && strpos($roh, ':') !== false) {
                [$u, $p] = explode(':', $roh, 2);
                return [$u, $p];
            }
        }
        return ['', ''];
    }

    /** Erste private IPv4 aus Sys_GetNetworkInfo(), sonst 127.0.0.1. */
    private function eigeneIP(): string
    {
        $info = null;
        try {
            if (function_exists('Sys_GetNetworkInfo')) {
                $info = @Sys_GetNetworkInfo();
            }
        } catch (Throwable $e) {
            $info = null;
        }
        if (!is_array($info)) {
            return '127.0.0.1';
        }
        // bevorzugte Felder (IP, ...) zuerst, danach alle anderen Textfelder durchsuchen
        $kandidaten = [];
        $sammeln = function ($wert, int $tiefe = 0) use (&$kandidaten, &$sammeln): void {
            if (is_string($wert)) {
                foreach (preg_split('/[\s,;]+/', $wert) ?: [] as $teil) {
                    $kandidaten[] = $teil;
                }
            } elseif (is_array($wert) && $tiefe < 4) {
                foreach ($wert as $w) {
                    $sammeln($w, $tiefe + 1);
                }
            }
        };
        foreach ($info as $adapter) {
            if (!is_array($adapter)) {
                continue;
            }
            foreach (['IP', 'IPAddress', 'Address', 'IPs', 'Addresses'] as $feld) {
                if (isset($adapter[$feld])) {
                    $sammeln($adapter[$feld]);
                }
            }
        }
        $sammeln($info);
        foreach ($kandidaten as $ip) {
            $ip = (string) preg_replace('#/\d+$#', '', trim((string) $ip));
            if (filter_var($ip, FILTER_VALIDATE_IP, FILTER_FLAG_IPV4) !== false && $this->istPrivatIPv4($ip, false)) {
                return $ip;
            }
        }
        return '127.0.0.1';
    }

    // ---- api=laden ---------------------------------------------------

    private function editorLaden(): array
    {
        $seiten = [];
        $liste = json_decode($this->ReadPropertyString('Seiten'), true);
        foreach (is_array($liste) ? $liste : [] as $s) {
            $seiten[] = [
                'name'    => (string) ($s['Name'] ?? ''),
                'spalten' => max(self::RASTER_MIN, min(self::RASTER_MAX, (int) ($s['Spalten'] ?? 2))),
                'zeilen'  => max(self::RASTER_MIN, min(self::RASTER_MAX, (int) ($s['Zeilen'] ?? 3))),
            ];
        }

        $kacheln = [];
        foreach ($this->kacheln() as $k) {
            $optionen = $this->optionenMigriert($k);   // alte Balken-Kacheln -> optionen.diagramm
            $kacheln[] = [
                'seite'        => (int) ($k['Seite'] ?? 1) - 1,
                'x'            => (int) ($k['Spalte'] ?? 1) - 1,
                'y'            => (int) ($k['Zeile'] ?? 1) - 1,
                'b'            => max(1, (int) ($k['Breite'] ?? 1)),
                'h'            => max(1, (int) ($k['Hoehe'] ?? 1)),
                'typ'          => (string) ($k['Typ'] ?? 'schalter'),
                'text'         => (string) ($k['Text'] ?? ''),
                'variable'     => (int) ($k['Variable'] ?? 0),
                'skript'       => (int) ($k['Skript'] ?? 0),
                'symbol'       => (string) ($k['Symbol'] ?? ''),
                'symbol_aktiv' => (string) ($k['SymbolAktiv'] ?? ''),
                'farbe'        => $this->farbeInt($k['Farbe'] ?? -1),
                'farbe_aktiv'  => $this->farbeInt($k['FarbeAktiv'] ?? -1),
                'min'          => $this->zahlAusgabe((float) ($k['Min'] ?? 0)),
                'max'          => $this->zahlAusgabe((float) ($k['Max'] ?? 100)),
                'optionen'     => count($optionen) > 0 ? $optionen : new stdClass(),   // immer JSON-Objekt
            ];
        }

        $display = $this->displayDaten();
        return [
            'instanz'     => [
                'id'    => $this->InstanceID,
                'name'  => IPS_GetName($this->InstanceID),
                'topic' => $this->ReadPropertyString('Topic'),
            ],
            'display'     => $display,
            'ausrichtung' => $display['ausrichtung'],
            'kopf'        => $this->kopf(),
            'seiten'      => $seiten,
            'kacheln'     => $kacheln,
        ];
    }

    /** Farbe aus der Liste: int 0xRRGGBB, -1 = transparent/Standard. */
    private function farbeInt($wert): int
    {
        $f = (int) $wert;
        return $f < 0 ? -1 : ($f & 0xFFFFFF);
    }

    /** Ganze Zahlen als int ausgeben (21 statt 21.0). */
    private function zahlAusgabe(float $f)
    {
        if (!is_finite($f)) {
            return 0;
        }
        if (floor($f) === $f && abs($f) < 2147483648) {
            return (int) $f;
        }
        return $f;
    }

    // ---- api=speichern -----------------------------------------------

    private function editorSpeichern(string $body): array
    {
        if (strlen($body) > 2 * 1024 * 1024) {
            return ['ok' => false, 'fehler' => 'Die gesendeten Daten sind zu groß.'];
        }
        $daten = json_decode($body, true);
        if (!is_array($daten)) {
            return ['ok' => false, 'fehler' => 'Die gesendeten Daten sind kein gültiges JSON.'];
        }
        $seiten = [];
        $kacheln = [];
        $warnungen = [];
        $fehler = $this->layoutPruefen($daten, $seiten, $kacheln, $warnungen);
        if ($fehler !== '') {
            return ['ok' => false, 'fehler' => $fehler];
        }
        // Kopfzeile (optional; fehlt "kopf", bleibt die Einstellung unveraendert)
        $kopf = null;
        if (array_key_exists('kopf', $daten)) {
            $kopf = [];
            $fehler = $this->kopfPruefen($daten['kopf'], $kopf, $warnungen);
            if ($fehler !== '') {
                return ['ok' => false, 'fehler' => $fehler];
            }
        }
        try {
            IPS_SetProperty($this->InstanceID, 'Seiten', (string) json_encode($seiten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
            IPS_SetProperty($this->InstanceID, 'Kacheln', (string) json_encode($kacheln, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
            if ($kopf !== null) {
                IPS_SetProperty($this->InstanceID, 'Kopf', (string) json_encode($kopf, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
            }
            IPS_ApplyChanges($this->InstanceID);   // ApplyChanges sendet automatisch an das Display
        } catch (Throwable $e) {
            return ['ok' => false, 'fehler' => 'Speichern in Symcon fehlgeschlagen: ' . $e->getMessage()];
        }
        $this->SendDebug('Editor', 'Layout gespeichert: ' . count($seiten) . ' Seiten, ' . count($kacheln) . ' Kacheln', 0);
        $antwort = ['ok' => true];
        if (count($warnungen) > 0) {
            $antwort['warnungen'] = $warnungen;
        }
        return $antwort;
    }

    /** Prueft das Objekt "kopf" aus dem Editor (docs/schnittstelle-kacheln-3.md 4.1). Rueckgabe: Fehlertext oder ''. */
    private function kopfPruefen($kopf, array &$aus, array &$warnungen): string
    {
        $aus = [];
        if (!is_array($kopf) || ($kopf !== [] && $this->istListe($kopf))) {
            return 'Kopfzeile: „kopf“ muss ein Objekt sein.';
        }
        foreach (self::KOPF_SCHALTER as $feld => $standard) {
            $w = $kopf[$feld] ?? $standard;
            if (!is_bool($w) && !is_int($w)) {
                return 'Kopfzeile: „' . $feld . '“ muss wahr oder falsch sein.';
            }
            $aus[$feld] = (bool) $w;
        }
        foreach (['temperatur' => 'Temperatur', 'text' => 'Text'] as $feld => $bez) {
            $roh = $kopf[$feld] ?? 0;
            if ($roh === null || $roh === false) {
                $roh = 0;
            }
            $vid = $this->ganzzahl($roh);
            if ($vid === null || $vid < 0) {
                return 'Kopfzeile: ' . $bez . ' muss eine Variablen-ID sein (0 = aus).';
            }
            if ($vid > 0 && !IPS_VariableExists($vid)) {
                $warnungen[] = 'Kopfzeile (' . $bez . '): Die Variable #' . $vid . ' gibt es nicht (mehr).';
            }
            $aus[$feld] = $vid;
        }
        return '';
    }

    /**
     * Prueft das Editor-Layout (0-basiert) vollstaendig und wandelt es in die
     * Listen-Eigenschaften (1-basiert) um. Rueckgabe: Fehlertext oder ''.
     * Fehlende Variablen/Skripte sind nur Warnungen ($warnungen), kein Abbruch.
     */
    private function layoutPruefen(array $daten, array &$seitenListe, array &$kachelListe, array &$warnungen): string
    {
        $seitenListe = [];
        $kachelListe = [];
        $warnungen = [];

        if (!isset($daten['seiten']) || !is_array($daten['seiten']) || !$this->istListe($daten['seiten'])) {
            return 'Die Liste der Seiten fehlt.';
        }
        if (!isset($daten['kacheln']) || !is_array($daten['kacheln']) || !$this->istListe($daten['kacheln'])) {
            return 'Die Liste der Kacheln fehlt.';
        }
        $anzahl = count($daten['seiten']);
        if ($anzahl < 1 || $anzahl > self::MAX_SEITEN) {
            return 'Es sind 1 bis ' . self::MAX_SEITEN . ' Seiten erlaubt (gesendet: ' . $anzahl . ').';
        }
        if (count($daten['kacheln']) > self::MAX_KACHELN) {
            return 'Es sind höchstens ' . self::MAX_KACHELN . ' Kacheln erlaubt (gesendet: ' . count($daten['kacheln']) . ').';
        }

        $raster = [];
        foreach ($daten['seiten'] as $i => $s) {
            $nr = 'Seite ' . ($i + 1);
            if (!is_array($s)) {
                return $nr . ': ungültige Angaben.';
            }
            $name = $s['name'] ?? '';
            if (!is_string($name) || !mb_check_encoding($name, 'UTF-8')) {
                return $nr . ': Der Name muss ein Text sein.';
            }
            if (mb_strlen($name, 'UTF-8') > self::MAX_TEXT) {
                return $nr . ': Der Name ist zu lang (höchstens ' . self::MAX_TEXT . ' Zeichen).';
            }
            $spalten = $this->ganzzahl($s['spalten'] ?? null);
            $zeilen = $this->ganzzahl($s['zeilen'] ?? null);
            if ($spalten === null || $spalten < self::RASTER_MIN || $spalten > self::RASTER_MAX) {
                return $nr . ': Die Spaltenzahl muss zwischen ' . self::RASTER_MIN . ' und ' . self::RASTER_MAX . ' liegen.';
            }
            if ($zeilen === null || $zeilen < self::RASTER_MIN || $zeilen > self::RASTER_MAX) {
                return $nr . ': Die Zeilenzahl muss zwischen ' . self::RASTER_MIN . ' und ' . self::RASTER_MAX . ' liegen.';
            }
            $raster[$i] = [$spalten, $zeilen];
            $seitenListe[] = ['Name' => $name, 'Spalten' => $spalten, 'Zeilen' => $zeilen];
        }

        $belegt = [];   // [seite][y][x] => Kachelnummer (1-basiert)
        foreach ($daten['kacheln'] as $i => $k) {
            $nr = 'Kachel ' . ($i + 1);
            if (!is_array($k)) {
                return $nr . ': ungültige Angaben.';
            }
            if (isset($k['text']) && is_string($k['text']) && $k['text'] !== '' && mb_check_encoding($k['text'], 'UTF-8')) {
                $nr .= ' („' . mb_substr($k['text'], 0, self::MAX_TEXT, 'UTF-8') . '“)';
            }

            $seite = $this->ganzzahl($k['seite'] ?? null);
            if ($seite === null || $seite < 0 || $seite >= $anzahl) {
                return $nr . ': Diese Seite gibt es nicht.';
            }
            $nr .= ' auf Seite ' . ($seite + 1);
            $x = $this->ganzzahl($k['x'] ?? null);
            $y = $this->ganzzahl($k['y'] ?? null);
            $b = $this->ganzzahl($k['b'] ?? 1);
            $h = $this->ganzzahl($k['h'] ?? 1);
            if ($x === null || $y === null || $b === null || $h === null) {
                return $nr . ': Position und Größe müssen ganze Zahlen sein.';
            }
            [$spalten, $zeilen] = $raster[$seite];
            if ($x < 0 || $y < 0 || $b < 1 || $h < 1 || $x + $b > $spalten || $y + $h > $zeilen) {
                return $nr . ': Die Kachel liegt nicht ganz im Raster (' . $spalten . ' × ' . $zeilen . ').';
            }
            for ($yy = $y; $yy < $y + $h; $yy++) {
                for ($xx = $x; $xx < $x + $b; $xx++) {
                    if (isset($belegt[$seite][$yy][$xx])) {
                        return $nr . ': Sie überlappt mit Kachel ' . $belegt[$seite][$yy][$xx] . '.';
                    }
                    $belegt[$seite][$yy][$xx] = $i + 1;
                }
            }

            $typ = $k['typ'] ?? null;
            if (!is_string($typ) || !in_array($typ, self::KACHEL_TYPEN, true)) {
                return $nr . ': Unbekannter Typ (erlaubt: ' . implode(', ', self::KACHEL_TYPEN) . ').';
            }

            $text = $k['text'] ?? '';
            if (!is_string($text) || !mb_check_encoding($text, 'UTF-8')) {
                return $nr . ': Die Beschriftung muss ein Text sein.';
            }
            if (mb_strlen($text, 'UTF-8') > self::MAX_TEXT) {
                return $nr . ': Die Beschriftung ist zu lang (höchstens ' . self::MAX_TEXT . ' Zeichen).';
            }

            $symbole = [];
            foreach (['symbol' => 'Das Symbol', 'symbol_aktiv' => 'Das aktive Symbol'] as $feld => $bez) {
                $sym = $k[$feld] ?? '';
                if (!is_string($sym) || !mb_check_encoding($sym, 'UTF-8')) {
                    return $nr . ': ' . $bez . ' muss ein Text sein.';
                }
                if (strlen($sym) > self::MAX_SYMBOL) {
                    return $nr . ': ' . $bez . ' hat einen zu langen Namen (höchstens ' . self::MAX_SYMBOL . ' Zeichen).';
                }
                $symbole[$feld] = $sym;
            }

            $variable = $this->ganzzahl($k['variable'] ?? 0);
            if ($variable === null || $variable < 0) {
                return $nr . ': Die Variable muss eine Objekt-ID sein.';
            }
            if ($variable > 0 && !IPS_VariableExists($variable)) {
                $warnungen[] = $nr . ': Die Variable #' . $variable . ' gibt es nicht (mehr).';
            }
            $skript = $this->ganzzahl($k['skript'] ?? 0);
            if ($skript === null || $skript < 0) {
                return $nr . ': Das Skript muss eine Objekt-ID sein.';
            }
            if ($skript > 0 && !IPS_ScriptExists($skript)) {
                $warnungen[] = $nr . ': Das Skript #' . $skript . ' gibt es nicht (mehr).';
            }
            if ($typ === 'werte') {
                // Werte-Kachel: Variablen stehen in optionen.werte, kein Skript (kacheln-5 2)
                $variable = 0;
                $skript = 0;
            }

            $optionen = [];
            $fehler = $this->optionenPruefen($k['optionen'] ?? [], $typ, $nr, $optionen, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            if ($typ === 'rollo') {
                // kacheln-7 2.3: Zustand ueber den vorhandenen Mechanismus wert/<id> (Spalte "Variable"),
                // Skript steht in optionen.rollo
                $variable = (int) $optionen['rollo']['zustand'];
                $skript = 0;
            } elseif ($typ === 'heizung' || $typ === 'seite') {
                // Variablen stehen in optionen.heizung bzw. gar keine (kacheln-7 3, 4)
                $variable = 0;
                $skript = 0;
            }
            if ($typ === 'seite' && $optionen['seite']['ziel'] >= $anzahl) {
                // kacheln-7 4.1: ungueltige Zielseite -> 0
                $warnungen[] = $nr . ': Zielseite fehlt (Seite ' . ($optionen['seite']['ziel'] + 1)
                    . ' gibt es nicht), Ziel ist jetzt Seite 1.';
                $optionen['seite']['ziel'] = 0;
            }

            $farben = [];
            foreach (['farbe' => 'Die Farbe', 'farbe_aktiv' => 'Die aktive Farbe'] as $feld => $bez) {
                $f = $this->ganzzahl($k[$feld] ?? -1);
                if ($f === null || $f < -1 || $f > 0xFFFFFF) {
                    return $nr . ': ' . $bez . ' ist ungültig.';
                }
                $farben[$feld] = $f;
            }

            $min = $k['min'] ?? 0;
            $max = $k['max'] ?? 100;
            if (!$this->istZahl($min) || !$this->istZahl($max)) {
                return $nr . ': Min und Max müssen Zahlen sein.';
            }
            if ((float) $min > (float) $max) {
                return $nr . ': Min darf nicht größer als Max sein.';
            }

            $kachelListe[] = [
                'Seite'       => $seite + 1,
                'Spalte'      => $x + 1,
                'Zeile'       => $y + 1,
                'Breite'      => $b,
                'Hoehe'       => $h,
                'Typ'         => $typ,
                'Text'        => $text,
                'Variable'    => $variable,
                'Skript'      => $skript,
                'Symbol'      => $symbole['symbol'],
                'SymbolAktiv' => $symbole['symbol_aktiv'],
                'Farbe'       => $farben['farbe'],
                'FarbeAktiv'  => $farben['farbe_aktiv'],
                'Min'         => (float) $min,
                'Max'         => (float) $max,
                'Optionen'    => count($optionen) > 0
                    ? (string) json_encode($optionen, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES) : '',
            ];
        }
        return '';
    }

    /**
     * Prueft und normalisiert das Objekt "optionen" einer Kachel (schnittstelle-kacheln-2.md 2, 3.4).
     * $aus = bereinigte Optionen (nur bekannte Felder). Rueckgabe: Fehlertext oder ''.
     */
    private function optionenPruefen($o, string $typ, string $nr, array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($o === null) {
            return '';
        }
        // {} kommt als [] an; eine nichtleere Liste ist kein Objekt
        if (!is_array($o) || ($o !== [] && $this->istListe($o))) {
            return $nr . ': „optionen“ muss ein Objekt sein.';
        }

        // zeile2
        if (isset($o['zeile2'])) {
            $z2 = $o['zeile2'];
            if (!is_string($z2) || !mb_check_encoding($z2, 'UTF-8')) {
                return $nr . ': Die 2. Zeile muss ein Text sein.';
            }
            if (mb_strlen($z2, 'UTF-8') > self::MAX_TEXT) {
                return $nr . ': Die 2. Zeile ist zu lang (höchstens ' . self::MAX_TEXT . ' Zeichen).';
            }
            if ($z2 !== '') {
                $aus['zeile2'] = $z2;
            }
        }

        // zustaende
        if (isset($o['zustaende'])) {
            $liste = $o['zustaende'];
            if (!is_array($liste) || !$this->istListe($liste)) {
                return $nr . ': Die Zustände müssen eine Liste sein.';
            }
            if (count($liste) > self::MAX_ZUSTAENDE) {
                return $nr . ': Höchstens ' . self::MAX_ZUSTAENDE . ' Zustände erlaubt.';
            }
            $regeln = [];
            foreach ($liste as $j => $r) {
                $rn = $nr . ', Zustand ' . ($j + 1);
                if (!is_array($r)) {
                    return $rn . ': ungültige Angaben.';
                }
                $op = $r['op'] ?? null;
                if (!is_string($op) || !in_array($op, self::ZUSTAND_OPS, true)) {
                    return $rn . ': Unbekannter Vergleich (erlaubt: ' . implode(' ', self::ZUSTAND_OPS) . ').';
                }
                $wert = $r['wert'] ?? '';
                if (is_bool($wert)) {
                    $wert = $wert ? 'true' : 'false';
                } elseif (is_int($wert) || is_float($wert)) {
                    $wert = (string) $wert;
                }
                if (!is_string($wert) || !mb_check_encoding($wert, 'UTF-8') || mb_strlen($wert, 'UTF-8') > self::MAX_TEXT) {
                    return $rn . ': Der Vergleichswert muss ein Text (höchstens ' . self::MAX_TEXT . ' Zeichen) sein.';
                }
                if (in_array($op, ['<', '<=', '>', '>='], true) && $this->zahlAusText($wert) === null) {
                    return $rn . ': Für „' . $op . '“ muss der Vergleichswert eine Zahl sein.';
                }
                $text = $r['text'] ?? '';
                if (!is_string($text) || !mb_check_encoding($text, 'UTF-8') || mb_strlen($text, 'UTF-8') > self::MAX_TEXT) {
                    return $rn . ': Der Text muss ein Text (höchstens ' . self::MAX_TEXT . ' Zeichen) sein.';
                }
                $farbe = $this->ganzzahl($r['farbe'] ?? -1);
                if ($farbe === null || $farbe < -1 || $farbe > 0xFFFFFF) {
                    return $rn . ': Die Farbe ist ungültig.';
                }
                $symbol = $r['symbol'] ?? '';
                if (!is_string($symbol) || strlen($symbol) > self::MAX_SYMBOL) {
                    return $rn . ': Das Symbol ist ungültig.';
                }
                $regeln[] = ['op' => $op, 'wert' => $wert, 'text' => $text, 'farbe' => $farbe, 'symbol' => $symbol];
            }
            if (count($regeln) > 0) {
                $aus['zustaende'] = $regeln;
            }
        }

        // trend
        if (isset($o['trend'])) {
            $t = $o['trend'];
            $stunden = is_array($t) ? $this->ganzzahl($t['stunden'] ?? 0) : null;
            if ($stunden === null || !in_array($stunden, self::TREND_STUNDEN, true)) {
                return $nr . ': Der Trend-Zeitraum ist ungültig (erlaubt: 0, 1, 6, 24, 168 Stunden).';
            }
            if ($stunden > 0) {
                $aus['trend'] = ['stunden' => $stunden];
            }
        }

        // balken/linie: alte Balken-Kachel (optionen.energie) in optionen.diagramm umwandeln
        $diagramm = $typ === 'balken' || $typ === 'linie';
        if ($typ === 'balken' && !isset($o['diagramm']) && is_array($o['energie'] ?? null)) {
            $o['diagramm'] = $this->diagrammAusEnergie($o['energie']);
        }

        // energie (bei Diagrammen nicht mehr verwendet)
        if (isset($o['energie']) && !$diagramm) {
            $energie = [];
            $fehler = $this->energiePruefen($o['energie'], $nr, $energie, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            if (count($energie) > 0) {
                $aus['energie'] = $energie;
            }
        }

        // kalender
        if (isset($o['kalender']) || $typ === 'kalender') {
            $kal = $o['kalender'] ?? [];
            if (!is_array($kal)) {
                return $nr . ': Die Kalender-Angaben sind ungültig.';
            }
            $instanz = $this->ganzzahl($kal['instanz'] ?? 0);
            $tage = $this->ganzzahl($kal['tage'] ?? 7);
            $max = $this->ganzzahl($kal['max'] ?? 6);
            if ($instanz === null || $instanz < 0) {
                return $nr . ': Die Kalender-Instanz muss eine Objekt-ID sein.';
            }
            if ($typ === 'kalender' && ($instanz === 0 || !IPS_InstanceExists($instanz))) {
                return $nr . ': Kalender-Instanz ' . ($instanz > 0 ? '#' . $instanz . ' ' : '') . 'fehlt.';
            }
            if ($tage === null || $tage < 1 || $tage > 31) {
                return $nr . ': Kalender: 1 bis 31 Tage erlaubt.';
            }
            if ($max === null || $max < 1 || $max > 20) {
                return $nr . ': Kalender: 1 bis 20 Termine erlaubt.';
            }
            if ($instanz > 0 && $typ === 'kalender' && !function_exists('KAL_Termine')) {
                $warnungen[] = $nr . ': Das Modul „Kalender“ ist nicht installiert (KAL_Termine fehlt).';
            }
            $aus['kalender'] = ['instanz' => $instanz, 'tage' => $tage, 'max' => $max];
        }

        // diagramm (balken/linie)
        if ($diagramm) {
            $d = [];
            $fehler = $this->diagrammPruefen($o['diagramm'] ?? [], $typ, $nr, $d, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            $aus['diagramm'] = $d;
        }

        // kamera
        if (isset($o['kamera']) || $typ === 'kamera') {
            $kam = [];
            $fehler = $this->kameraPruefen($o['kamera'] ?? [], $typ, $nr, $kam, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            $aus['kamera'] = $kam;
        }

        // spotify / spotify_fav (schnittstelle-kacheln-4.md 2)
        // (bei anderen Typen werden Reste aus einem Typwechsel verworfen)
        if ($typ === 'spotify' || $typ === 'spotify_fav') {
            $sp = [];
            $fehler = $this->spotifyPruefen($o['spotify'] ?? [], $typ, $nr, $sp, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            $aus['spotify'] = $sp;
        }

        // werte (schnittstelle-kacheln-5.md 2): keine Zustaende/Trend; Reste anderer Typen verworfen
        if ($typ === 'werte') {
            unset($aus['zustaende'], $aus['trend']);
            $w = [];
            $fehler = $this->wertePruefen($o['werte'] ?? [], $nr, $w, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            $aus['werte'] = $w;
        }

        // wetter (schnittstelle-kacheln-6.md 3); bei anderen Typen werden Reste aus einem Typwechsel verworfen
        if ($typ === 'wetter') {
            $wt = [];
            $fehler = $this->wetterPruefen($o['wetter'] ?? [], $nr, $wt, $warnungen);
            if ($fehler !== '') {
                return $fehler;
            }
            $aus['wetter'] = $wt;
        }

        // rollo, heizung, seite (schnittstelle-kacheln-7.md): keine Zustaende/Trend;
        // bei anderen Typen werden Reste aus einem Typwechsel verworfen
        if ($typ === 'rollo' || $typ === 'heizung' || $typ === 'seite') {
            unset($aus['zustaende'], $aus['trend']);
            $neu = [];
            if ($typ === 'rollo') {
                $fehler = $this->rolloPruefen($o['rollo'] ?? [], $nr, $neu, $warnungen);
            } elseif ($typ === 'heizung') {
                $fehler = $this->heizungPruefen($o['heizung'] ?? [], $nr, $neu, $warnungen);
            } else {
                $fehler = $this->seitePruefen($o['seite'] ?? [], $nr, $neu, $warnungen);
            }
            if ($fehler !== '') {
                return $fehler;
            }
            $aus[$typ] = $neu;
        }
        return '';
    }

    /** Objekt-ID aus dem Editor pruefen (null/false = 0); null bei ungueltigem Wert. */
    private function objektIDPruefen($w): ?int
    {
        if ($w === null || $w === false) {
            $w = 0;
        }
        $id = $this->ganzzahl($w);
        return $id === null || $id < 0 ? null : $id;
    }

    /** Prueft optionen.rollo = {"zustand", "ziel", "hoch", "runter", "skript"} (docs/schnittstelle-kacheln-7.md 2.1). */
    private function rolloPruefen($r, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($r === null) {
            $r = [];
        }
        if (!is_array($r) || ($r !== [] && $this->istListe($r))) {
            return $nr . ': Die Rollo-Angaben müssen ein Objekt sein.';
        }
        $ids = [];
        foreach (['zustand' => 'Die Zustand-Variable', 'ziel' => 'Die Ziel-Variable', 'skript' => 'Das Skript'] as $feld => $bez) {
            $id = $this->objektIDPruefen($r[$feld] ?? 0);
            if ($id === null) {
                return $nr . ': Rollo: ' . $bez . ' muss eine Objekt-ID sein.';
            }
            $ids[$feld] = $id;
        }
        $texte = [];
        foreach (['hoch' => self::ROLLO_HOCH, 'runter' => self::ROLLO_RUNTER] as $feld => $standard) {
            $w = $r[$feld] ?? $standard;
            if ($w === null) {
                $w = $standard;
            } elseif (is_bool($w)) {
                $w = $w ? 'true' : 'false';
            } elseif (is_int($w) || (is_float($w) && is_finite($w))) {
                $w = (string) $w;
            }
            if (!is_string($w) || !mb_check_encoding($w, 'UTF-8') || mb_strlen($w, 'UTF-8') > self::MAX_TEXT) {
                return $nr . ': Rollo: Der Wert für „' . $feld . '“ muss ein Text (höchstens ' . self::MAX_TEXT . ' Zeichen) sein.';
            }
            $w = trim($w);
            $texte[$feld] = $w === '' ? $standard : $w;
        }

        // fehlende Objekte nur als Warnung: Display zeigt dann "–" bzw. ausgegraute Pfeile (2.1, 2.2)
        if ($ids['zustand'] === 0) {
            $warnungen[] = $nr . ': Rollo: keine Zustand-Variable gewählt.';
        } elseif (!IPS_VariableExists($ids['zustand'])) {
            $warnungen[] = $nr . ': Rollo: Die Variable #' . $ids['zustand'] . ' gibt es nicht (mehr).';
        }
        if ($ids['skript'] > 0) {
            if (!IPS_ScriptExists($ids['skript'])) {
                $warnungen[] = $nr . ': Rollo: Das Skript #' . $ids['skript'] . ' gibt es nicht (mehr).';
            }
        } else {
            $ziel = $ids['ziel'] > 0 ? $ids['ziel'] : $ids['zustand'];
            if ($ids['ziel'] > 0 && !IPS_VariableExists($ids['ziel'])) {
                $warnungen[] = $nr . ': Rollo: Die Ziel-Variable #' . $ids['ziel'] . ' gibt es nicht (mehr).';
            } elseif ($ziel > 0 && IPS_VariableExists($ziel)) {
                if (!HasAction($ziel)) {
                    $warnungen[] = $nr . ': Rollo: Die Variable #' . $ziel . ' hat keine Aktion, die Pfeile sind ausgegraut.';
                } else {
                    $vtyp = (int) IPS_GetVariable($ziel)['VariableType'];
                    if ($vtyp === VARIABLETYPE_INTEGER || $vtyp === VARIABLETYPE_FLOAT) {
                        foreach ($texte as $feld => $t) {
                            if (!is_numeric(str_replace(',', '.', $t))) {
                                $warnungen[] = $nr . ': Rollo: Der Wert für „' . $feld . '“ ist keine Zahl.';
                            }
                        }
                    }
                }
            }
        }
        $aus = [
            'zustand' => $ids['zustand'],
            'ziel'    => $ids['ziel'],
            'hoch'    => $texte['hoch'],
            'runter'  => $texte['runter'],
            'skript'  => $ids['skript'],
        ];
        return '';
    }

    /** Prueft optionen.heizung = {"soll", "ist", "min", "max", "schritt"} (docs/schnittstelle-kacheln-7.md 3.1). */
    private function heizungPruefen($h, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($h === null) {
            $h = [];
        }
        if (!is_array($h) || ($h !== [] && $this->istListe($h))) {
            return $nr . ': Die Heizungs-Angaben müssen ein Objekt sein.';
        }
        $ids = [];
        foreach (['soll' => 'Die Soll-Variable', 'ist' => 'Die Ist-Variable'] as $feld => $bez) {
            $id = $this->objektIDPruefen($h[$feld] ?? 0);
            if ($id === null) {
                return $nr . ': Heizung: ' . $bez . ' muss eine Objekt-ID sein.';
            }
            $ids[$feld] = $id;
        }
        // min/max/schritt: leer/0 = aus Profil bzw. Darstellung der Soll-Variable
        $zahlen = [];
        foreach (['min' => 'Min', 'max' => 'Max', 'schritt' => 'Schritt'] as $feld => $bez) {
            $w = $h[$feld] ?? 0;
            if ($w === null || $w === '') {
                $w = 0;
            }
            if (!$this->istZahl($w) || abs((float) $w) > 1000000) {
                return $nr . ': Heizung: ' . $bez . ' muss eine Zahl sein (leer = aus dem Profil).';
            }
            $zahlen[$feld] = (float) $w;
        }
        if ($zahlen['schritt'] < 0) {
            return $nr . ': Heizung: Der Schritt muss größer als 0 sein (leer = aus dem Profil).';
        }
        if ($zahlen['min'] != 0.0 && $zahlen['max'] != 0.0 && $zahlen['min'] >= $zahlen['max']) {
            return $nr . ': Heizung: Min muss kleiner als Max sein.';
        }

        if ($ids['soll'] === 0) {
            $warnungen[] = $nr . ': Heizung: keine Soll-Variable gewählt.';
        } elseif (!IPS_VariableExists($ids['soll'])) {
            $warnungen[] = $nr . ': Heizung: Die Variable #' . $ids['soll'] . ' gibt es nicht (mehr).';
        } elseif (!HasAction($ids['soll'])) {
            $warnungen[] = $nr . ': Heizung: Die Soll-Variable #' . $ids['soll'] . ' hat keine Aktion, nur Anzeige.';
        }
        if ($ids['ist'] > 0 && !IPS_VariableExists($ids['ist'])) {
            $warnungen[] = $nr . ': Heizung: Die Variable #' . $ids['ist'] . ' gibt es nicht (mehr).';
        }
        $aus = [
            'soll'    => $ids['soll'],
            'ist'     => $ids['ist'],
            'min'     => $this->zahlAusgabe($zahlen['min']),
            'max'     => $this->zahlAusgabe($zahlen['max']),
            'schritt' => $this->zahlAusgabe($zahlen['schritt']),
        ];
        // Bereich nach Profil-Ergaenzung pruefen (z. B. Min 35 bei Profil-Max 30)
        $b = $this->heizungBereich(['soll' => $ids['soll'], 'ist' => $ids['ist'], 'min' => $zahlen['min'],
            'max' => $zahlen['max'], 'schritt' => $zahlen['schritt']]);
        if (($zahlen['min'] != 0.0 && $b['min'] != $zahlen['min']) || ($zahlen['max'] != 0.0 && $b['max'] != $zahlen['max'])) {
            $warnungen[] = $nr . ': Heizung: Min/Max passen nicht zum Profil der Soll-Variable, es gilt '
                . str_replace('.', ',', (string) $this->zahlAusgabe($b['min'])) . ' bis '
                . str_replace('.', ',', (string) $this->zahlAusgabe($b['max'])) . '.';
        }
        return '';
    }

    /** Prueft optionen.seite = {"ziel"} (docs/schnittstelle-kacheln-7.md 4.1); ungueltiges Ziel -> 0 (Warnung). */
    private function seitePruefen($s, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($s === null) {
            $s = [];
        }
        if (!is_array($s) || ($s !== [] && $this->istListe($s))) {
            return $nr . ': Die Seiten-Angaben müssen ein Objekt sein.';
        }
        $ziel = $this->objektIDPruefen($s['ziel'] ?? 0);
        if ($ziel === null) {
            $warnungen[] = $nr . ': Zielseite fehlt, Ziel ist jetzt Seite 1.';
            $ziel = 0;
        }
        $aus = ['ziel' => $ziel];
        return '';
    }

    /** Prueft optionen.wetter = {"instanz", "tage"} (docs/schnittstelle-kacheln-6.md 3). */
    private function wetterPruefen($w, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($w === null) {
            $w = [];
        }
        if (!is_array($w) || ($w !== [] && $this->istListe($w))) {
            return $nr . ': Die Wetter-Angaben müssen ein Objekt sein.';
        }
        $instanz = $this->ganzzahl($w['instanz'] ?? 0);
        if ($instanz === null || $instanz < 0) {
            return $nr . ': Die Wetter-Instanz muss eine Objekt-ID sein.';
        }
        $tage = $this->ganzzahl($w['tage'] ?? 5);
        if ($tage === null || $tage < 0 || $tage > self::WETTER_MAX_TAGE) {
            return $nr . ': Wetter: 0 bis ' . self::WETTER_MAX_TAGE . ' Tage erlaubt (0 = nur „jetzt“).';
        }
        // fehlende Instanz nur als Warnung: Display zeigt dann "–" (kacheln-6 3/4)
        if ($instanz === 0) {
            $warnungen[] = $nr . ': keine Wetter-Instanz gewählt.';
        } elseif (!$this->wetterInstanzOk($instanz)) {
            $warnungen[] = $nr . ': keine Wetter-Instanz – #' . $instanz . ' ist keine Instanz des Moduls „Wetter (Open-Meteo)“.';
        } elseif (!function_exists('WTR_Daten')) {
            $warnungen[] = $nr . ': Das Modul „Wetter (Open-Meteo)“ ist nicht installiert (WTR_Daten fehlt).';
        }
        $aus = ['instanz' => $instanz, 'tage' => $tage];
        return '';
    }

    /** Prueft optionen.werte (docs/schnittstelle-kacheln-5.md 2); immer MAX_REIHEN Reihen in $aus. */
    private function wertePruefen($w, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($w === null) {
            $w = [];
        }
        if (!is_array($w) || ($w !== [] && $this->istListe($w))) {
            return $nr . ': Die Werte-Angaben müssen ein Objekt sein.';
        }
        $reihen = $w['reihen'] ?? [];
        if (!is_array($reihen) || !$this->istListe($reihen)) {
            return $nr . ': Die Werte müssen eine Liste sein.';
        }
        if (count($reihen) > self::MAX_REIHEN) {
            return $nr . ': Höchstens ' . self::MAX_REIHEN . ' Werte erlaubt.';
        }
        $liste = [];
        $belegt = 0;
        foreach ($reihen as $j => $r) {
            $rn = $nr . ', Wert ' . ($j + 1);
            if (!is_array($r) || ($r !== [] && $this->istListe($r))) {
                return $rn . ': ungültige Angaben.';
            }
            $vid = $this->ganzzahl($r['variable'] ?? 0);
            if ($vid === null || $vid < 0) {
                return $rn . ': Die Variable muss eine Objekt-ID sein.';
            }
            $name = $r['name'] ?? '';
            if (!is_string($name) || !mb_check_encoding($name, 'UTF-8') || mb_strlen($name, 'UTF-8') > self::MAX_TEXT) {
                return $rn . ': Der Name muss ein Text (höchstens ' . self::MAX_TEXT . ' Zeichen) sein.';
            }
            $symbol = $r['symbol'] ?? '';
            if (!is_string($symbol) || !mb_check_encoding($symbol, 'UTF-8') || strlen($symbol) > self::MAX_SYMBOL) {
                return $rn . ': Das Symbol ist ungültig.';
            }
            $farbe = $this->ganzzahl($r['farbe'] ?? -1);
            if ($farbe === null || $farbe < -1 || $farbe > 0xFFFFFF) {
                return $rn . ': Die Farbe ist ungültig.';
            }
            if ($vid > 0) {
                if (IPS_VariableExists($vid)) {
                    $belegt++;
                } else {
                    $warnungen[] = $rn . ': Die Variable #' . $vid . ' gibt es nicht (mehr).';
                }
            }
            $liste[] = ['variable' => $vid, 'name' => $name, 'symbol' => $symbol, 'farbe' => $farbe];
        }
        while (count($liste) < self::MAX_REIHEN) {
            $liste[] = ['variable' => 0, 'name' => '', 'symbol' => '', 'farbe' => -1];
        }
        if ($belegt === 0) {
            $warnungen[] = $nr . ': keine Variable zugeordnet';
        }
        $aus = ['reihen' => $liste];
        return '';
    }

    /** Prueft optionen.diagramm (docs/schnittstelle-kacheln-3.md 3.1). */
    private function diagrammPruefen($d, string $typ, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($d === null) {
            $d = [];
        }
        if (!is_array($d) || ($d !== [] && $this->istListe($d))) {
            return $nr . ': Die Diagramm-Angaben müssen ein Objekt sein.';
        }
        $zeitraum = $d['zeitraum'] ?? '24h';
        if (!is_string($zeitraum) || !isset(self::DIAGRAMM_RASTER['balken'][$zeitraum])) {
            return $nr . ': Ungültiger Zeitraum (erlaubt: ' . implode(', ', array_keys(self::DIAGRAMM_RASTER['balken'])) . ').';
        }
        foreach (['gestapelt' => false, 'legende' => true] as $feld => $standard) {
            $w = $d[$feld] ?? $standard;
            if (!is_bool($w) && !is_int($w)) {
                return $nr . ': „' . $feld . '“ muss wahr oder falsch sein.';
            }
        }
        $reihen = $d['reihen'] ?? [];
        if (!is_array($reihen) || !$this->istListe($reihen)) {
            return $nr . ': Die Diagramm-Reihen müssen eine Liste sein.';
        }
        if (count($reihen) > self::MAX_REIHEN) {
            return $nr . ': Höchstens ' . self::MAX_REIHEN . ' Reihen erlaubt.';
        }
        $archiv = $this->archivID();
        $liste = [];
        $belegt = 0;
        foreach ($reihen as $j => $r) {
            $rn = $nr . ', Reihe ' . ($j + 1);
            if (!is_array($r) || ($r !== [] && $this->istListe($r))) {
                return $rn . ': ungültige Angaben.';
            }
            $vid = $this->ganzzahl($r['variable'] ?? 0);
            if ($vid === null || $vid < 0) {
                return $rn . ': Die Variable muss eine Objekt-ID sein.';
            }
            $name = $r['name'] ?? '';
            if (!is_string($name) || !mb_check_encoding($name, 'UTF-8') || mb_strlen($name, 'UTF-8') > self::MAX_TEXT) {
                return $rn . ': Der Legendentext muss ein Text (höchstens ' . self::MAX_TEXT . ' Zeichen) sein.';
            }
            $farbe = $this->ganzzahl($r['farbe'] ?? -1);
            if ($farbe === null || $farbe < -1 || $farbe > 0xFFFFFF) {
                return $rn . ': Die Farbe ist ungültig.';
            }
            [$archiviert, $zaehler] = $this->archivStatus($archiv, $vid);
            $art = $r['art'] ?? null;
            if ($art === null || $art === '') {
                $art = $zaehler ? 'zaehler' : 'wert';   // Vorbelegung wie im Editor
            }
            if (!is_string($art) || !in_array($art, self::DIAGRAMM_ARTEN, true)) {
                return $rn . ': Unbekannte Art (erlaubt: ' . implode(', ', self::DIAGRAMM_ARTEN) . ').';
            }
            if ($vid > 0) {
                $belegt++;
                if (!IPS_VariableExists($vid)) {
                    $warnungen[] = $rn . ': Die Variable #' . $vid . ' gibt es nicht (mehr).';
                } elseif (!$archiviert) {
                    $warnungen[] = $rn . ': Die Variable #' . $vid . ' wird nicht archiviert (keine Diagrammwerte).';
                }
            }
            $liste[] = ['variable' => $vid, 'name' => $name, 'farbe' => $farbe, 'art' => $art];
        }
        if ($belegt === 0) {
            $warnungen[] = $nr . ': Dem Diagramm ist keine Variable zugeordnet.';
        }
        $aus = [
            'zeitraum'  => $zeitraum,
            'gestapelt' => $typ === 'balken' && (bool) ($d['gestapelt'] ?? false),
            'legende'   => (bool) ($d['legende'] ?? true),
            'reihen'    => $liste,
        ];
        return '';
    }

    /** Prueft optionen.kamera (docs/schnittstelle-kacheln-3.md 5.1). */
    private function kameraPruefen($k, string $typ, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($k === null) {
            $k = [];
        }
        if (!is_array($k) || ($k !== [] && $this->istListe($k))) {
            return $nr . ': Die Kamera-Angaben müssen ein Objekt sein.';
        }
        $url = $k['url'] ?? '';
        if (!is_string($url) || strlen($url) > 1024 || preg_match('/[\x00-\x20\x7F]/', trim($url)) === 1) {
            return $nr . ': Die Kamera-Adresse ist ungültig.';
        }
        $url = trim($url);
        if ($url !== '' && preg_match('#^https?://[^/?\#]+#i', $url) !== 1) {
            return $nr . ': Die Kamera-Adresse muss mit http:// oder https:// beginnen.';
        }
        if ($url === '' && $typ === 'kamera') {
            $warnungen[] = $nr . ': Keine Kamera-Adresse eingetragen.';
        }
        foreach (['benutzer' => 'Der Benutzer', 'passwort' => 'Das Passwort'] as $feld => $bez) {
            $w = $k[$feld] ?? '';
            if (!is_string($w) || strlen($w) > 128 || preg_match('/[\x00-\x1F\x7F]/', $w) === 1) {
                return $nr . ': ' . $bez . ' der Kamera ist ungültig (höchstens 128 Zeichen).';
            }
        }
        $intervall = $this->ganzzahl($k['intervall'] ?? 10);
        if ($intervall === null || $intervall < 2 || $intervall > 300) {
            return $nr . ': Kamera-Intervall: 2 bis 300 Sekunden erlaubt.';
        }
        $voll = $this->ganzzahl($k['vollbild_intervall'] ?? 2);
        if ($voll === null || $voll < 1 || $voll > 30) {
            return $nr . ': Vollbild-Intervall: 1 bis 30 Sekunden erlaubt.';
        }
        $aus = [
            'url'                => $url,
            'benutzer'           => (string) ($k['benutzer'] ?? ''),
            'passwort'           => (string) ($k['passwort'] ?? ''),
            'intervall'          => $intervall,
            'vollbild_intervall' => $voll,
        ];
        return '';
    }

    /** Prueft optionen.spotify (docs/schnittstelle-kacheln-4.md 2); fehlende Instanz/URI nur als Warnung. */
    private function spotifyPruefen($s, string $typ, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if ($s === null) {
            $s = [];
        }
        if (!is_array($s) || ($s !== [] && $this->istListe($s))) {
            return $nr . ': Die Spotify-Angaben müssen ein Objekt sein.';
        }
        $inst = $this->ganzzahl($s['instanz'] ?? 0);
        if ($inst === null || $inst < 0) {
            return $nr . ': Die Spotify-Instanz muss eine Objekt-ID sein.';
        }
        if ($inst === 0) {
            $warnungen[] = $nr . ': Keine Spotify-Instanz gewählt.';
        } elseif (!$this->spotifyInstanzOk($inst)) {
            $warnungen[] = $nr . ': #' . $inst . ' ist keine Instanz des Symcon-Moduls Spotify.';
        } elseif (!function_exists('SPO_MakeAPIRequest')) {
            $warnungen[] = $nr . ': Das Symcon-Modul Spotify ist nicht installiert (SPO_MakeAPIRequest fehlt).';
        }
        $aus['instanz'] = $inst;
        $uriOk = function ($u): bool {
            return is_string($u) && strlen($u) <= 256 && preg_match('/[\x00-\x20\x7F]/', $u) !== 1;
        };
        $nameOk = function ($n): bool {
            return is_string($n) && mb_check_encoding($n, 'UTF-8') && mb_strlen($n, 'UTF-8') <= self::MAX_TEXT;
        };

        if ($typ === 'spotify_fav') {
            $uri = $s['uri'] ?? '';
            $name = $s['name'] ?? '';
            if (!$uriOk($uri)) {
                return $nr . ': Die Spotify-URI ist ungültig (höchstens 256 Zeichen, ohne Leerzeichen).';
            }
            if (!$nameOk($name)) {
                return $nr . ': Der Name des Favoriten ist ungültig (höchstens ' . self::MAX_TEXT . ' Zeichen).';
            }
            if ($uri === '') {
                $warnungen[] = $nr . ': Kein Spotify-Favorit (URI) gewählt.';
            }
            $aus['uri'] = $uri;
            $aus['name'] = $name;
            return '';
        }

        $intervall = $this->ganzzahl($s['intervall'] ?? 5);
        if ($intervall === null || $intervall < 3 || $intervall > 60) {
            return $nr . ': Spotify-Abfrage-Intervall: 3 bis 60 Sekunden erlaubt.';
        }
        $cover = $s['cover'] ?? true;
        if (!is_bool($cover) && !is_int($cover)) {
            return $nr . ': „cover“ muss wahr oder falsch sein.';
        }
        $liste = $s['favoriten'] ?? [];
        if (!is_array($liste) || !$this->istListe($liste)) {
            return $nr . ': Die Spotify-Favoriten müssen eine Liste sein.';
        }
        if (count($liste) > self::SPOTIFY_MAX_FAV) {
            return $nr . ': Höchstens ' . self::SPOTIFY_MAX_FAV . ' Spotify-Favoriten erlaubt.';
        }
        $fav = [];
        foreach ($liste as $j => $f) {
            $fn = $nr . ', Favorit ' . ($j + 1);
            if (!is_array($f)) {
                return $fn . ': ungültige Angaben.';
            }
            $uri = $f['uri'] ?? '';
            $name = $f['name'] ?? '';
            if (!$uriOk($uri)) {
                return $fn . ': Die URI ist ungültig (höchstens 256 Zeichen, ohne Leerzeichen).';
            }
            if (!$nameOk($name)) {
                return $fn . ': Der Name ist ungültig (höchstens ' . self::MAX_TEXT . ' Zeichen).';
            }
            if ($uri !== '') {   // leere Zeilen weglassen
                $fav[] = ['uri' => $uri, 'name' => $name];
            }
        }
        $aus['intervall'] = $intervall;
        $aus['cover'] = (bool) $cover;
        $aus['favoriten'] = $fav;
        return '';
    }

    /** Prueft den Block optionen.energie (energie-kacheln.md 3.1). */
    private function energiePruefen($e, string $nr, ?array &$aus, array &$warnungen): string
    {
        $aus = [];
        if (!is_array($e) || ($e !== [] && $this->istListe($e))) {
            return $nr . ': Die Energie-Angaben müssen ein Objekt sein.';
        }
        $modus = $e['modus'] ?? 'leistung';
        if (!in_array($modus, ['leistung', 'tag'], true)) {
            return $nr . ': Energie-Modus muss „leistung“ oder „tag“ sein.';
        }
        $schwelle = $e['schwelle_w'] ?? 10;
        if (!$this->istZahl($schwelle) || (float) $schwelle < 0) {
            return $nr . ': Die Schwelle (W) muss eine Zahl ≥ 0 sein.';
        }
        $ansicht = $e['ansicht'] ?? 'strom';
        if (!in_array($ansicht, ['strom', 'einfach'], true)) {
            return $nr . ': Balken-Ansicht muss „strom“ oder „einfach“ sein.';
        }
        $quellen = $e['quellen'] ?? [];
        if (!is_array($quellen) || !$this->istListe($quellen)) {
            return $nr . ': Die Energie-Quellen müssen eine Liste sein.';
        }
        if (count($quellen) > self::MAX_QUELLEN) {
            return $nr . ': Höchstens ' . self::MAX_QUELLEN . ' Energie-Quellen erlaubt.';
        }
        $liste = [];
        $rollen = [];
        foreach ($quellen as $j => $q) {
            $qn = $nr . ', Quelle ' . ($j + 1);
            if (!is_array($q)) {
                return $qn . ': ungültige Angaben.';
            }
            $rolle = $q['rolle'] ?? null;
            if (!is_string($rolle) || !in_array($rolle, self::ENERGIE_ROLLEN, true)) {
                return $qn . ': Unbekannte Rolle.';
            }
            if (isset($rollen[$rolle])) {
                return $qn . ': Die Rolle „' . $rolle . '“ ist doppelt.';
            }
            $rollen[$rolle] = true;
            $vid = $this->ganzzahl($q['variable'] ?? 0);
            if ($vid === null || $vid < 0) {
                return $qn . ': Die Variable muss eine Objekt-ID sein.';
            }
            if ($vid > 0 && !IPS_VariableExists($vid)) {
                $warnungen[] = $qn . ' (' . $rolle . '): Die Variable #' . $vid . ' gibt es nicht (mehr).';
            }
            $eintrag = ['rolle' => $rolle, 'variable' => $vid];
            if (isset($q['art'])) {
                if (!in_array($q['art'], self::ENERGIE_ARTEN, true)) {
                    return $qn . ': Unbekannte Art (erlaubt: ' . implode(', ', self::ENERGIE_ARTEN) . ').';
                }
                $eintrag['art'] = $q['art'];
            }
            if (isset($q['einheit'])) {
                if (!is_string($q['einheit']) || strlen($q['einheit']) > 16) {
                    return $qn . ': Die Einheit ist ungültig.';
                }
                $eintrag['einheit'] = $q['einheit'];
            }
            foreach (['faktor', 'kwh_je_m3'] as $feld) {
                if (isset($q[$feld])) {
                    if (!$this->istZahl($q[$feld])) {
                        return $qn . ': „' . $feld . '“ muss eine Zahl sein.';
                    }
                    $eintrag[$feld] = $q[$feld];
                }
            }
            if (isset($q['umkehren'])) {
                $eintrag['umkehren'] = (bool) $q['umkehren'];
            }
            if (isset($q['farbe'])) {
                $f = $this->ganzzahl($q['farbe']);
                if ($f === null || $f < -1 || $f > 0xFFFFFF) {
                    return $qn . ': Die Farbe ist ungültig.';
                }
                $eintrag['farbe'] = $f;
            }
            if (isset($q['name'])) {
                if (!is_string($q['name']) || !mb_check_encoding($q['name'], 'UTF-8') || mb_strlen($q['name'], 'UTF-8') > self::MAX_TEXT) {
                    return $qn . ': Der Name ist ungültig (höchstens ' . self::MAX_TEXT . ' Zeichen).';
                }
                if ($q['name'] !== '') {
                    $eintrag['name'] = $q['name'];
                }
            }
            if ($vid > 0 && IPS_VariableExists($vid) && ($eintrag['art'] ?? '') !== 'wert' && !$this->istArchiviert($vid)) {
                $warnungen[] = $qn . ' (' . $rolle . '): Die Variable #' . $vid . ' wird nicht archiviert (keine Tages-/Stundenwerte).';
            }
            $liste[] = $eintrag;
        }
        $aus = [
            'modus'      => $modus,
            'umschalten' => !empty($e['umschalten']),
            'co2'        => !array_key_exists('co2', $e) || !empty($e['co2']),
            'schwelle_w' => $schwelle,
            'ansicht'    => $ansicht,
            'quellen'    => $liste,
        ];
        return '';
    }

    /** Ganze Zahl aus JSON (int oder ganzzahliger float), sonst null. */
    private function ganzzahl($w): ?int
    {
        if (is_int($w)) {
            return $w;
        }
        if (is_float($w) && is_finite($w) && floor($w) === $w && abs($w) < 2147483648) {
            return (int) $w;
        }
        return null;
    }

    private function istZahl($w): bool
    {
        return is_int($w) || (is_float($w) && is_finite($w));
    }

    private function istListe(array $a): bool
    {
        return $a === [] || array_keys($a) === range(0, count($a) - 1);
    }

    // ---- api=bibliothek / api=werte -----------------------------------

    private function editorBibliothek(): array
    {
        // eigene Statusvariablen (Online/Anwesenheit) nicht anbieten
        $eigene = [];
        foreach (['Online', 'Anwesenheit'] as $ident) {
            try {
                $id = @IPS_GetObjectIDByIdent($ident, $this->InstanceID);
                if (is_int($id) && $id > 0) {
                    $eigene[$id] = true;
                }
            } catch (Throwable $e) {
                // nicht vorhanden
            }
        }

        $cache = [];
        $objekte = [];
        $raeume = [];
        $archiv = $this->archivID();

        foreach (IPS_GetVariableList() as $vid) {
            $vid = (int) $vid;
            if (isset($eigene[$vid]) || !IPS_VariableExists($vid)) {
                continue;
            }
            try {
                $o = IPS_GetObject($vid);
                $info = $this->variablenInfo($vid);
                [$pfad, $raum, $kat] = $this->pfadUndRaum((int) $o['ParentID'], $cache);
                $name = (string) $o['ObjectName'];
                $objektIcon = (string) ($o['ObjectIcon'] ?? '');
                $aktion = (bool) HasAction($vid);
                $art = $this->art($info, $aktion, $name, $pfad, $objektIcon);
                $wert = $this->wertInfo($vid, $info['min']);
                [$archiviert, $zaehler] = $this->archivStatus($archiv, $vid);
                $objekte[] = [
                    'id'     => $vid,
                    'objekt' => 'variable',
                    'name'   => $name,
                    'pfad'   => $pfad,
                    'raum'   => $raum,
                    'kat'    => $kat,
                    'vtyp'   => $info['vtyp'],
                    'profil' => $info['profil'],
                    'aktion' => $aktion,
                    'art'    => $art,
                    'symbol' => $this->symbolVorschlag([$objektIcon, $info['icon']], $art),
                    'wert'   => $wert['wert'],
                    'an'     => $wert['an'],
                    'zahl'   => $wert['zahl'],
                    'min'    => $this->zahlAusgabe($info['min']),
                    'max'    => $this->zahlAusgabe($info['max']),
                    'zaehler'    => $zaehler,      // Archiv aggregiert als Zaehler (Vorbelegung Diagramm-Art)
                    'archiviert' => $archiviert,
                ];
                if ($raum !== '') {
                    $raeume[$raum] = true;
                }
            } catch (Throwable $e) {
                $this->SendDebug('Bibliothek', 'Variable ' . $vid . ': ' . $e->getMessage(), 0);
            }
        }

        foreach (IPS_GetScriptList() as $sid) {
            $sid = (int) $sid;
            try {
                $o = IPS_GetObject($sid);
                [$pfad, $raum, $kat] = $this->pfadUndRaum((int) $o['ParentID'], $cache);
                $objekte[] = [
                    'id'     => $sid,
                    'objekt' => 'skript',
                    'name'   => (string) $o['ObjectName'],
                    'pfad'   => $pfad,
                    'raum'   => $raum,
                    'kat'    => $kat,
                    'vtyp'   => -1,
                    'profil' => '',
                    'aktion' => true,
                    'art'    => 'skript',
                    'symbol' => $this->symbolVorschlag([(string) ($o['ObjectIcon'] ?? '')], 'skript'),
                    'wert'   => '',
                    'an'     => false,
                    'zahl'   => 0,
                    'min'    => 0,
                    'max'    => 100,
                    'zaehler'    => false,
                    'archiviert' => false,
                ];
                if ($raum !== '') {
                    $raeume[$raum] = true;
                }
            } catch (Throwable $e) {
                $this->SendDebug('Bibliothek', 'Skript ' . $sid . ': ' . $e->getMessage(), 0);
            }
        }

        usort($objekte, function (array $a, array $b): int {
            $c = strcasecmp($a['pfad'], $b['pfad']);
            return $c !== 0 ? $c : strcasecmp($a['name'], $b['name']);
        });
        $raeume = array_map('strval', array_keys($raeume));
        sort($raeume, SORT_STRING | SORT_FLAG_CASE);

        // alle Kategorien ab Wurzel (fuer die Kategorie-Auswahl im Editor)
        $kategorien = [];
        foreach (IPS_GetCategoryList() as $cid) {
            $cid = (int) $cid;
            try {
                $o = IPS_GetObject($cid);
                $name = (string) $o['ObjectName'];
                [$elternPfad] = $this->pfadUndRaum((int) $o['ParentID'], $cache);
                $kategorien[] = [
                    'id'     => $cid,
                    'name'   => $name,
                    'pfad'   => $elternPfad === '' ? $name : $elternPfad . ' / ' . $name,
                    'eltern' => (int) $o['ParentID'],
                ];
            } catch (Throwable $e) {
                $this->SendDebug('Bibliothek', 'Kategorie ' . $cid . ': ' . $e->getMessage(), 0);
            }
        }
        usort($kategorien, function (array $a, array $b): int {
            $c = strcasecmp($a['pfad'], $b['pfad']);
            return $c !== 0 ? $c : $a['id'] <=> $b['id'];
        });

        // Instanzen des Moduls "Kalender" (leer, wenn nicht installiert)
        $kalender = [];
        try {
            $ids = @IPS_GetInstanceListByModuleID(self::KALENDER_MODUL);
        } catch (Throwable $e) {
            $ids = [];
        }
        foreach (is_array($ids) ? $ids : [] as $kid) {
            $kid = (int) $kid;
            if (IPS_InstanceExists($kid)) {
                $kalender[] = ['id' => $kid, 'name' => IPS_GetName($kid)];
            }
        }

        // Instanzen des Moduls "Wetter (Open-Meteo)" (leer, wenn nicht installiert; kacheln-6 3)
        $wetter = [];
        try {
            $ids = @IPS_GetInstanceListByModuleID(self::WETTER_MODUL);
        } catch (Throwable $e) {
            $ids = [];
        }
        foreach (is_array($ids) ? $ids : [] as $wid) {
            $wid = (int) $wid;
            if (IPS_InstanceExists($wid)) {
                $wetter[] = ['id' => $wid, 'name' => IPS_GetName($wid)];
            }
        }

        // Instanzen des Symcon-Moduls "Spotify" mit den Favoriten aus dem Profil (kacheln-4 2, 9)
        $spotify = [];
        foreach ($this->spotifyInstanzen() as $sid) {
            $spotify[] = ['id' => $sid, 'name' => IPS_GetName($sid), 'favoriten' => $this->spotifyProfilFavoriten($sid)];
        }

        return ['raeume' => $raeume, 'kategorien' => $kategorien, 'kalender' => $kalender, 'wetter' => $wetter,
            'spotify' => $spotify, 'objekte' => $objekte];
    }

    // ---- api=verlauf / api=vorschau ------------------------------------

    /** ?api=verlauf&id=..&stunden=1|6|24|168 (gleiche Berechnung wie <topic>/trend/<id>). */
    private function editorVerlauf(string $id, string $stunden): array
    {
        if ($id === '' || strlen($id) > 10 || !ctype_digit($id)) {
            return ['ok' => false, 'fehler' => 'Ungültige Variablen-ID'];
        }
        if ($stunden === '' || strlen($stunden) > 4 || !ctype_digit($stunden)) {
            return ['ok' => false, 'fehler' => 'Ungültiger Zeitraum'];
        }
        $fehler = '';
        $t = $this->trendDaten((int) $id, (int) $stunden, $fehler);
        if ($t === null) {
            return ['ok' => false, 'fehler' => $fehler];
        }
        return ['ok' => true, 'p' => $t['p'], 'min' => $t['min'], 'max' => $t['max']];
    }

    /** ?api=vorschau (POST, eine Kachel im Editorformat) -> Paket wie fuer das Display. */
    private function editorVorschau(string $body): array
    {
        if (strlen($body) > 256 * 1024) {
            return ['ok' => false, 'fehler' => 'Die gesendeten Daten sind zu groß.'];
        }
        $k = json_decode($body, true);
        if (!is_array($k)) {
            return ['ok' => false, 'fehler' => 'Die gesendeten Daten sind kein gültiges JSON.'];
        }
        $typ = is_string($k['typ'] ?? null) ? $k['typ'] : '';
        if (!in_array($typ, ['energie', 'balken', 'linie', 'kalender', 'spotify', 'wetter', 'rollo', 'heizung'], true)) {
            return ['ok' => false, 'fehler' => 'Vorschau nur für energie, balken, linie, kalender, spotify, wetter, rollo und heizung.'];
        }
        $optionen = [];
        $warnungen = [];
        $fehler = $this->optionenPruefen($k['optionen'] ?? [], $typ, 'Kachel', $optionen, $warnungen);
        if ($fehler !== '') {
            return ['ok' => false, 'fehler' => $fehler];
        }
        $kachel = [
            'Typ'      => $typ,
            'Variable' => 0,
            'Skript'   => 0,
            'Optionen' => $optionen,
        ];
        $konfig = null;
        try {
            if ($typ === 'energie') {
                $en = $optionen['energie'] ?? [];
                $modus = is_array($en) && ($en['modus'] ?? '') === 'tag' ? 'tag' : 'leistung';
                $paket = $this->energiePaket($kachel, $modus);
            } elseif ($typ === 'balken' || $typ === 'linie') {
                $paket = $this->diagrammPaket($typ, $this->diagrammOptionen($kachel));
            } elseif ($typ === 'spotify') {
                // Paket aus /me/player (kacheln-4 9); ohne Instanz -> Fehler, Editor zeigt Beispieldaten
                $inst = $this->spotifyOptionen($optionen)['instanz'];
                if (!$this->spotifyInstanzOk($inst)) {
                    return ['ok' => false, 'fehler' => 'Keine Spotify-Instanz gewählt.'];
                }
                $paket = $this->spotifyPaketHolen($inst, false);
            } elseif ($typ === 'wetter') {
                // ohne Instanz -> Fehler, Editor zeigt Beispieldaten
                $inst = $this->wetterOptionen($optionen)['instanz'];
                if (!$this->wetterInstanzOk($inst)) {
                    return ['ok' => false, 'fehler' => 'Keine Wetter-Instanz gewählt.'];
                }
                if (!function_exists('WTR_Daten')) {
                    return ['ok' => false, 'fehler' => 'Das Modul „Wetter (Open-Meteo)“ ist nicht installiert.'];
                }
                $paket = $this->wetterPaket($optionen);
            } elseif ($typ === 'rollo') {
                // wie wert/<id> bei "anzeige": formatierter Zustand in "t" (kacheln-7 2.3); dazu config-Feld rollo
                $r = $this->rolloOptionen($optionen);
                if ($r['zustand'] <= 0 || !IPS_VariableExists($r['zustand'])) {
                    return ['ok' => false, 'fehler' => 'Keine Zustand-Variable gewählt.'];
                }
                $paket = ['t' => $this->formatiert($r['zustand'])];
                $konfig = ['steuerbar' => $this->rolloSteuerbar($r)];
            } elseif ($typ === 'heizung') {
                // wie heizung/<id> {soll, st, it} (kacheln-7 3.3); dazu config-Feld heizung (3.2)
                $h = $this->heizungOptionen($optionen);
                $paket = $this->heizungPaket($optionen);
                if (count($paket) === 0) {
                    return ['ok' => false, 'fehler' => 'Keine Soll- oder Ist-Variable gewählt.'];
                }
                $konfig = $this->heizungBereich($h);
                $konfig['steuerbar'] = $this->heizungSteuerbar($h);
                $konfig['ist'] = $h['ist'] > 0 && IPS_VariableExists($h['ist']);
            } else {
                $paket = $this->kalenderPaket($optionen);
            }
        } catch (Throwable $e) {
            return ['ok' => false, 'fehler' => 'Berechnung fehlgeschlagen: ' . $e->getMessage()];
        }
        $antwort = ['ok' => true, 'paket' => $paket];
        if ($konfig !== null) {
            // rollo/heizung: Felder wie in <topic>/config (Bereich des Drehreglers, steuerbar)
            $antwort['konfig'] = $konfig;
        }
        if (count($warnungen) > 0) {
            $antwort['warnungen'] = $warnungen;
        }
        return $antwort;
    }

    private function editorWerte(string $ids): array
    {
        $werte = new stdClass();   // immer als JSON-Objekt ausgeben, auch leer
        $anzahl = 0;
        foreach (explode(',', $ids) as $teil) {
            $teil = trim($teil);
            if ($teil === '' || strlen($teil) > 10 || !ctype_digit($teil)) {
                continue;
            }
            $vid = (int) $teil;
            $schluessel = (string) $vid;
            if ($vid <= 0 || isset($werte->$schluessel) || !IPS_VariableExists($vid)) {
                continue;
            }
            if (++$anzahl > 1000) {
                break;
            }
            try {
                $info = $this->variablenInfo($vid);
                $werte->$schluessel = $this->wertInfo($vid, $info['min']);
            } catch (Throwable $e) {
                $this->SendDebug('Werte', 'Variable ' . $vid . ': ' . $e->getMessage(), 0);
            }
        }
        return ['werte' => $werte];
    }

    /** Wert einer Variable fuer den Editor: formatierter Text, an, Zahl. */
    private function wertInfo(int $vid, float $min): array
    {
        try {
            $roh = @GetValue($vid);
        } catch (Throwable $e) {
            $roh = null;
        }
        if (is_bool($roh)) {
            $zahl = $roh ? 1 : 0;
        } elseif (is_int($roh)) {
            $zahl = $roh;
        } elseif (is_float($roh)) {
            $zahl = is_finite($roh) ? $roh : 0;
        } else {
            $zahl = 0;
        }
        return [
            'wert' => $this->formatiert($vid),
            'an'   => $roh === null ? false : $this->istAn($roh, $min),
            'zahl' => $zahl,
        ];
    }

    /** GetValueFormatted ohne Warnungen/Ausnahmen (z. B. bei fehlendem Profil). */
    private function formatiert(int $vid): string
    {
        try {
            $t = @GetValueFormatted($vid);
            if (is_string($t)) {
                return $t;
            }
        } catch (Throwable $e) {
            // Rueckfall unten
        }
        try {
            $w = @GetValue($vid);
            if (is_bool($w)) {
                return $w ? 'An' : 'Aus';
            }
            return is_scalar($w) ? (string) $w : '';
        } catch (Throwable $e) {
            return '';
        }
    }

    /**
     * Profil-/Darstellungsdaten einer Variable.
     * Profil: VariableCustomProfile vor VariableProfile. Symcon-8-Darstellungen
     * (VariableCustomPresentation / VariablePresentation) werden - falls vorhanden -
     * nur ergaenzend und defensiv gelesen.
     */
    private function variablenInfo(int $vid): array
    {
        $v = IPS_GetVariable($vid);
        $d = $this->darstellung($vid, $v);

        $profilName = (string) ($v['VariableCustomProfile'] ?? '');
        if ($profilName === '') {
            $profilName = (string) ($v['VariableProfile'] ?? '');
        }
        if ($profilName === '') {
            $profilName = $d['profil'];
        }
        $profil = null;
        if ($profilName !== '' && IPS_VariableProfileExists($profilName)) {
            $profil = IPS_GetVariableProfile($profilName);
        }

        $min = 0.0;
        $max = 100.0;
        if (is_array($profil) && isset($profil['MinValue'], $profil['MaxValue'])) {
            $min = (float) $profil['MinValue'];
            $max = (float) $profil['MaxValue'];
        }
        if ($d['min'] !== null && $d['max'] !== null) {
            $min = $d['min'];
            $max = $d['max'];
        }
        if (!is_finite($min) || !is_finite($max) || $max <= $min) {   // z. B. Bool-Profile mit 0/0
            $min = 0.0;
            $max = 100.0;
        }

        $suffix = $d['suffix'];
        if ($suffix === '' && is_array($profil)) {
            $suffix = (string) ($profil['Suffix'] ?? '');
        }
        $icon = $d['icon'];
        if ($icon === '' && is_array($profil)) {
            $icon = (string) ($profil['Icon'] ?? '');
        }
        $assoz = $d['optionen'] || (is_array($profil) && !empty($profil['Associations']));

        return [
            'vtyp'   => (int) $v['VariableType'],
            'profil' => $profilName,
            'min'    => $min,
            'max'    => $max,
            'suffix' => $suffix,
            'icon'   => trim($icon),
            'assoz'  => $assoz,
            'darst'  => $d['art'],
        ];
    }

    /**
     * Symcon-8-Darstellung defensiv auslesen (Felder ICON, SUFFIX, MIN, MAX, OPTIONS, PROFILE,
     * Gross-/Kleinschreibung egal). Quelle: IPS_GetVariablePresentation() (Symcon 8.1+),
     * sonst evtl. vorhandene Felder in IPS_GetVariable(). Fehlt alles, kommen leere Werte zurueck.
     */
    private function darstellung(int $vid, array $v): array
    {
        $erg = ['icon' => '', 'suffix' => '', 'min' => null, 'max' => null, 'schritt' => null, 'optionen' => false,
            'profil' => '', 'art' => ''];
        $quellen = [];
        if (function_exists('IPS_GetVariablePresentation')) {
            try {
                $quellen[] = @IPS_GetVariablePresentation($vid);
            } catch (Throwable $e) {
                // keine Darstellung
            }
        }
        foreach (['VariableCustomPresentation', 'VariablePresentation'] as $feld) {
            if (isset($v[$feld])) {
                $quellen[] = $v[$feld];
            }
        }
        foreach ($quellen as $p) {
            if (is_string($p)) {
                $p = json_decode($p, true);
            }
            if (!is_array($p) || count($p) === 0) {
                continue;
            }
            $p = array_change_key_case($p, CASE_UPPER);
            if (isset($p['ICON']) && is_string($p['ICON'])) {
                $erg['icon'] = trim($p['ICON']);
            }
            if (isset($p['SUFFIX']) && is_string($p['SUFFIX'])) {
                $erg['suffix'] = $p['SUFFIX'];
            }
            if (isset($p['MIN'], $p['MAX']) && is_numeric($p['MIN']) && is_numeric($p['MAX'])) {
                $erg['min'] = (float) $p['MIN'];
                $erg['max'] = (float) $p['MAX'];
            }
            if (isset($p['OPTIONS'])) {
                $o = is_string($p['OPTIONS']) ? json_decode($p['OPTIONS'], true) : $p['OPTIONS'];
                $erg['optionen'] = is_array($o) && count($o) > 0;
            }
            if (isset($p['PROFILE']) && is_string($p['PROFILE'])) {
                $erg['profil'] = $p['PROFILE'];
            }
            foreach (['STEP_SIZE', 'STEPSIZE'] as $feld) {
                if (isset($p[$feld]) && is_numeric($p[$feld])) {
                    $erg['schritt'] = (float) $p[$feld];
                    break;
                }
            }
            // Art der Darstellung (GUID), z. B. Rollladen (kacheln-7 5)
            if (isset($p['PRESENTATION']) && is_string($p['PRESENTATION'])) {
                $erg['art'] = $p['PRESENTATION'];
            }
            break;   // erste vorhandene Darstellung gewinnt
        }
        return $erg;
    }

    /**
     * Pfad (Namen der Eltern, " / "), Raum (naechste Kategorie nach oben, sonst "") und
     * IDs aller Kategorien oberhalb (von aussen nach innen).
     */
    private function pfadUndRaum(int $parent, array &$cache): array
    {
        $namen = [];
        $raum = '';
        $kat = [];
        $schutz = 0;
        while ($parent > 0 && $schutz++ < 64) {
            if (!isset($cache[$parent])) {
                if (!IPS_ObjectExists($parent)) {
                    break;
                }
                $po = IPS_GetObject($parent);
                $cache[$parent] = [(string) $po['ObjectName'], (int) $po['ObjectType'], (int) $po['ParentID']];
            }
            [$name, $typ, $naechster] = $cache[$parent];
            array_unshift($namen, $name);
            if ($typ === 0) {                   // ObjectType 0 = Kategorie
                if ($raum === '') {
                    $raum = $name;
                }
                array_unshift($kat, $parent);
            }
            $parent = $naechster;
        }
        return [implode(' / ', $namen), $raum, $kat];
    }

    /**
     * Art einer Variable fuer Filter und Vorbelegung im Editor. Regeln, erste passende gewinnt:
     *  1. String                                                         -> text
     *  2. Profil ~ShutterPosition / ~Shutter*, Profilname mit "rollo"/"jalousie" oder Darstellung "Rollladen" -> rollo
     *  3. Profil ~Temperature* oder Suffix mit "°C"                      -> heizung mit Aktion, sonst wert
     *  4. Bool ohne Aktion                                               -> status
     *  5. Bool mit Aktion: Name/Pfad/Profil/Icon enthaelt licht, lampe, leuchte, beleuchtung,
     *     light, lamp oder bulb                                          -> licht, sonst schalter
     *  6. Int/Float mit Aktion und (Profil ~Intensity* oder Suffix "%")  -> dimmer
     *  7. Int mit Aktion und Profil-Assoziationen (bzw. Darstellungs-Optionen) -> auswahl
     *  8. alles andere                                                   -> wert
     * Skripte bekommen immer "skript" (siehe editorBibliothek).
     */
    private function art(array $info, bool $aktion, string $name, string $pfad, string $objektIcon): string
    {
        $vtyp = (int) $info['vtyp'];
        $profil = strtolower((string) $info['profil']);
        $suffix = strtolower(trim((string) $info['suffix']));

        if ($vtyp === VARIABLETYPE_STRING) {
            return 'text';
        }
        if (strpos($profil, '~shutter') === 0 || strpos($profil, 'rollo') !== false || strpos($profil, 'jalousie') !== false) {
            return 'rollo';
        }
        // Symcon-8-Darstellung "Rollladen" (Konstante nur in neueren Versionen vorhanden)
        $darst = (string) ($info['darst'] ?? '');
        if ($darst !== '' && defined('VARIABLE_PRESENTATION_SHUTTER')
            && strcasecmp($darst, (string) constant('VARIABLE_PRESENTATION_SHUTTER')) === 0) {
            return 'rollo';
        }
        if (strpos($profil, '~temperature') === 0 || strpos($suffix, '°c') !== false) {
            return $aktion ? 'heizung' : 'wert';
        }
        if ($vtyp === VARIABLETYPE_BOOLEAN) {
            if (!$aktion) {
                return 'status';
            }
            $hinweise = strtolower($name . ' ' . $pfad . ' ' . $info['profil'] . ' ' . $info['icon'] . ' ' . $objektIcon);
            return preg_match('/licht|lampe|leuchte|beleuchtung|light|lamp|bulb/', $hinweise) === 1 ? 'licht' : 'schalter';
        }
        if ($aktion && (strpos($profil, '~intensity') === 0 || $suffix === '%')) {
            return 'dimmer';
        }
        if ($vtyp === VARIABLETYPE_INTEGER && $aktion && $info['assoz']) {
            return 'auswahl';
        }
        return 'wert';
    }

    /** Erstes gesetztes Icon (Objekt, Darstellung/Profil), sonst Standard je Art. */
    private function symbolVorschlag(array $icons, string $art): string
    {
        foreach ($icons as $icon) {
            $icon = trim((string) $icon);
            if ($icon !== '' && strlen($icon) <= self::MAX_SYMBOL) {
                return $icon;
            }
        }
        $standard = [
            'licht'    => 'lightbulb',
            'schalter' => 'power-off',
            'status'   => 'circle-info',
            'dimmer'   => 'sliders',
            'rollo'    => 'bars-staggered',
            'heizung'  => 'temperature-half',
            'wert'     => 'gauge',
            'auswahl'  => 'list',
            'text'     => 'font',
            'skript'   => 'play',
        ];
        return $standard[$art] ?? 'circle-info';
    }
}
