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
 *   <basis>/energie/<id>  Symcon -> Display  Energie-/Balken-Pakete (docs/energie-kacheln.md 2.2)
 *   <basis>/kalender/<id> Symcon -> Display  {"v":1,"ts":..,"t":[{"s","e","g","ti","o","f"}]} (retained)
 *   <basis>/kopf          Symcon -> Display  {"temp":"21,5 °C","zeit":1733500000} Kopfzeile (retained)
 *   <basis>/aktion/<id>   Display -> Symcon  "toggle" | "1" | Zahl
 *   <basis>/hallo         Display -> Symcon  Display ist (neu) verbunden -> alles senden
 *                                            Nutzlast {"modell":"lcd4b","version":"..."} (aeltere Firmware: leer/Text)
 *   <basis>/status        Display -> Symcon  "online" / "offline" (Last Will)
 *   <basis>/anwesenheit   Display -> Symcon  "1" / "0" (Radar)
 */
class ESP32P4Display extends IPSModule
{
    private const MQTT_SERVER = '{C6D2AEB3-6E1F-4B2E-8E69-3A1A00246850}';
    private const MQTT_TX = '{043EA491-0325-4ADD-8FC2-A30C8EEB4D3F}';
    private const WEBHOOK_CONTROL = '{015A6EB8-D6E5-4B93-B496-0D3F77AE9FE1}';

    /** Port der Symcon-Verwaltungskonsole / des WebServers fuer Hooks */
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
    private const KACHEL_TYPEN = ['schalter', 'taster', 'dimmer', 'anzeige', 'frei', 'energie', 'balken', 'kalender'];

    /** Archive Control (Kerninstanz) und Modul "Kalender" (Ordner Kalender/) */
    private const ARCHIV_MODUL = '{43192F0B-135B-4CE7-A0A7-1475603F3060}';
    private const KALENDER_MODUL = '{7E3A1D52-4C8B-4F0A-9B61-2D5E8C7A3F14}';

    /** Optionen (docs/schnittstelle-kacheln-2.md Abschnitt 2) */
    private const MAX_ZUSTAENDE = 8;
    private const ZUSTAND_OPS = ['=', '!=', '<', '<=', '>', '>=', '*'];
    private const TREND_STUNDEN = [0, 1, 6, 24, 168];
    private const TREND_PUNKTE = 48;
    private const MAX_QUELLEN = 16;
    private const ENERGIE_ROLLEN = ['pv', 'netz', 'netz_bezug', 'netz_einsp', 'akku', 'akku_laden', 'akku_entladen',
        'akku_soc', 'haus', 'gas', 'wasser', 'quelle1', 'quelle2', 'quelle3', 'quelle4'];
    private const ENERGIE_ARTEN = ['leistung', 'zaehler', 'wert'];
    /** Rollen der gestapelten Balken: Rolle der Quelle => Feld im Paket */
    private const BALKEN_STROM = ['netz_bezug' => 'bezug', 'pv' => 'pv', 'akku_entladen' => 'entl',
        'netz_einsp' => 'einsp', 'akku_laden' => 'laden'];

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
        $this->RegisterPropertyInteger('KopfTemperatur', 0);
        $this->RegisterPropertyString('Seiten', json_encode([
            ['Name' => 'Start', 'Spalten' => 2, 'Zeilen' => 3]
        ]));
        $this->RegisterPropertyString('Kacheln', '[]');
        $this->RegisterPropertyString('EditorPasswort', '');

        $this->RegisterAttributeString('Beobachtet', '[]');
        // zuletzt vom Display (Topic "hallo") gemeldet: {"modell":"","version":"","zeit":0}
        $this->RegisterAttributeString('DisplayGemeldet', '{}');

        $this->RegisterVariableBoolean('Online', 'Online', '', 1);
        $this->RegisterVariableBoolean('Anwesenheit', 'Anwesenheit', '~Presence', 2);

        // Timer (Intervall wird in ApplyChanges gesetzt); Ausfuehrung ueber RequestAction
        $this->RegisterTimer('Takt5', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerTakt5\', 0);');
        $this->RegisterTimer('EnergieTakt', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerEnergie\', 0);');
        $this->RegisterTimer('Mitternacht', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'TimerMitternacht\', 0);');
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
        // Kachel-Variablen, Kopfzeile, Energie-Quellen, "LetzteAktualisierung" der Kalender-Instanzen
        $beobachtet = [];
        $vids = [$this->ReadPropertyInteger('KopfTemperatur')];
        foreach ($this->kacheln() as $k) {
            $vids[] = (int) ($k['Variable'] ?? 0);
            $typ = (string) ($k['Typ'] ?? '');
            $o = $this->optionen($k);
            if ($typ === 'energie' || $typ === 'balken') {
                foreach ($this->quellen($o) as $q) {
                    $vids[] = $q['vid'];
                }
            } elseif ($typ === 'kalender') {
                $vids[] = $this->kalenderVariable((int) ($o['kalender']['instanz'] ?? 0));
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
        if ($SenderID === $this->ReadPropertyInteger('KopfTemperatur')) {
            $this->kopfSenden();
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

    /** Kopfzeile: Temperatur und Uhrzeit (Rueckfall, falls das Display keinen Zeitserver erreicht). */
    private function kopfSenden(): void
    {
        $vid = $this->ReadPropertyInteger('KopfTemperatur');
        $daten = [
            'temp' => ($vid > 0 && IPS_VariableExists($vid)) ? GetValueFormatted($vid) : '',
            'zeit' => time(),
        ];
        $this->veroeffentlichen('kopf', json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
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

    private function veroeffentlichen(string $unterthema, string $payload, bool $retain = true): void
    {
        if (!$this->HasActiveParent()) {
            return;
        }
        $topic = $this->ReadPropertyString('Topic') . '/' . $unterthema;
        $this->SendDebug('Senden', $topic . ' = ' . $payload, 0);
        $this->SendDataToParent(json_encode([
            'DataID'           => self::MQTT_TX,
            'PacketType'       => 3,
            'QualityOfService' => 0,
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

    /** Zusatzfelder einer Kachel in <topic>/config: z2, trend, tap, energie, balken, kalender. */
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

        $e = is_array($o['energie'] ?? null) ? $o['energie'] : [];
        $quellen = $this->quellen($o);
        if ($typ === 'energie') {
            $rollen = [];
            foreach ($quellen as $rolle => $q) {
                if ($q['vid'] <= 0 && $rolle !== 'haus') {
                    continue;
                }
                $r = ['r' => $rolle, 'f' => $q['farbe']];
                if ($q['name'] !== '') {
                    $r['n'] = $q['name'];
                }
                $rollen[] = $r;
            }
            // Haus wird berechnet, wenn keine Haus-Variable zugeordnet ist
            if (!isset($quellen['haus'])) {
                foreach (['pv', 'netz', 'netz_bezug', 'akku'] as $rolle) {
                    if (isset($quellen[$rolle]) && $quellen[$rolle]['vid'] > 0) {
                        $rollen[] = ['r' => 'haus', 'f' => -1];
                        break;
                    }
                }
            }
            $eintrag['energie'] = [
                'modus'      => ($e['modus'] ?? '') === 'tag' ? 'tag' : 'leistung',
                'umschalten' => !empty($e['umschalten']),
                'rollen'     => $rollen,
            ];
        } elseif ($typ === 'balken') {
            $ansicht = ($e['ansicht'] ?? '') === 'einfach' ? 'einfach' : 'strom';
            $rollen = [];
            foreach ($this->balkenZuordnung($quellen, $ansicht) as $z) {
                $q = $quellen[$z['quelle']];
                // abgeleitete Reihen (z. B. Einspeisung aus "netz") bekommen die Standardfarbe
                $direkt = $z['quelle'] === $z['rolle'];
                $r = ['r' => $z['rolle'], 'f' => $direkt ? $q['farbe'] : -1];
                if ($direkt && $q['name'] !== '') {
                    $r['n'] = $q['name'];
                }
                $rollen[] = $r;
            }
            $eintrag['balken'] = ['ansicht' => $ansicht, 'rollen' => $rollen];
        } elseif ($typ === 'kalender') {
            $kal = is_array($o['kalender'] ?? null) ? $o['kalender'] : [];
            $eintrag['kalender'] = ['max' => max(1, min(20, (int) ($kal['max'] ?? 6)))];
        }
        return $eintrag;
    }

    /** Trend, Energie/Balken und Kalender einer Kachel senden (nach config bzw. per Timer). */
    private function zusatzSenden(int $id, array $k, bool $erzwingen): void
    {
        $this->trendSenden($id, $k, $erzwingen);
        switch ((string) ($k['Typ'] ?? '')) {
            case 'energie':
                $this->energieSenden($id, $k, $erzwingen);
                break;
            case 'balken':
                $this->balkenSenden($id, $k, $erzwingen);
                break;
            case 'kalender':
                $this->kalenderSenden($id, $k);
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
            if (($trend > 0 && (int) ($k['Variable'] ?? 0) > 0) || $typ === 'energie' || $typ === 'balken') {
                $takt5 = true;
            }
            if ($typ === 'kalender') {
                $mitternacht = true;
            }
        }
        $this->SetTimerInterval('Takt5', $takt5 ? $this->bisTakt5() : 0);
        $this->SetTimerInterval('Mitternacht', $mitternacht ? $this->bisMitternacht() : 0);
        $this->SetTimerInterval('EnergieTakt', 0);
    }

    /** Alle 5 min: Trends (nur geaenderte), Balken, Energie im Modus "tag". */
    private function takt5(): void
    {
        $this->SetTimerInterval('Takt5', $this->bisTakt5());
        if (!$this->HasActiveParent()) {
            return;
        }
        foreach ($this->kacheln() as $id => $k) {
            $this->trendSenden($id, $k, false);
            $typ = (string) ($k['Typ'] ?? '');
            if ($typ === 'balken') {
                $this->balkenSenden($id, $k, false);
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
        $q = $this->quellen($this->optionen($k));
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
            if ($haus === null && ($pv !== null || $bezug !== null)) {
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
                $p['co2'] = $haus > 0 ? max(0, min(100, $rund(($pvDirekt + ($entl ?? 0.0)) / $haus * 100))) : 0;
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
            $p['co2'] = $haus > 0 ? max(0, min(100, $rund(($pvDirekt + $akkuEntl) / $haus * 100))) : 0;
            $p['r'] = [$rund(max(0.0, $netz ?? 0.0)), $rund($pvDirekt), $rund($akkuEntl)];
        }
        return $p;
    }

    /**
     * Zuordnung Paketfeld => ['quelle' => Rolle der Quelle, 'teil' => 'pos'|'neg', 'rolle' => Rolle fuer config].
     * strom: bezug/pv/entl/einsp/laden (Rueckfall aus vorzeichenbehafteten "netz"/"akku"); einfach: "w".
     */
    private function balkenZuordnung(array $quellen, string $ansicht): array
    {
        $hat = fn (string $r): bool => isset($quellen[$r]) && $quellen[$r]['vid'] > 0 && $quellen[$r]['art'] !== 'wert';
        $z = [];
        if ($ansicht === 'einfach') {
            $kandidaten = array_unique(array_merge(['gas', 'wasser'], array_keys($quellen)));
            foreach ($kandidaten as $r) {
                if ($hat($r)) {
                    $z['w'] = ['quelle' => $r, 'teil' => 'pos', 'rolle' => $r];
                    break;
                }
            }
            return $z;
        }
        $rueckfall = [
            'bezug' => ['netz', 'pos'],
            'pv'    => null,
            'entl'  => ['akku', 'pos'],
            'einsp' => ['netz', 'neg'],
            'laden' => ['akku', 'neg'],
        ];
        foreach (self::BALKEN_STROM as $rolle => $feld) {
            if ($hat($rolle)) {
                $z[$feld] = ['quelle' => $rolle, 'teil' => 'pos', 'rolle' => $rolle];
            } elseif ($rueckfall[$feld] !== null && $hat($rueckfall[$feld][0])) {
                $z[$feld] = ['quelle' => $rueckfall[$feld][0], 'teil' => $rueckfall[$feld][1], 'rolle' => $rolle];
            }
        }
        return $z;
    }

    /** Paket fuer Typ "balken" (energie-kacheln.md 2.2); sum = Hausverbrauch (strom) bzw. Summe (einfach). */
    private function balkenPaket(array $k): array
    {
        $o = $this->optionen($k);
        $e = is_array($o['energie'] ?? null) ? $o['energie'] : [];
        $ansicht = ($e['ansicht'] ?? '') === 'einfach' ? 'einfach' : 'strom';
        $q = $this->quellen($o);
        $n = (int) date('G') + 1;
        $p = ['v' => 1, 't0' => (int) strtotime('today 00:00'), 'n' => $n];
        $c = [];
        $summe = 0;
        foreach ($this->balkenZuordnung($q, $ansicht) as $feld => $z) {
            $r = $this->reihe($q, $z['quelle'], $c);
            if ($r === null) {
                continue;
            }
            $werte = [];
            for ($i = 0; $i < $n; $i++) {
                $werte[] = (int) round($r[$z['teil']][$i] ?? 0.0);
            }
            $p[$feld] = $werte;
            $s = (int) array_sum($werte);
            $summe += ($feld === 'einsp' || $feld === 'laden') ? -$s : $s;
        }
        $p['sum'] = max(0, $summe);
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

    /** <topic>/energie/<id> fuer Typ "balken" (retained, nur bei Aenderung). */
    private function balkenSenden(int $id, array $k, bool $erzwingen): void
    {
        $json = (string) json_encode($this->balkenPaket($k), JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
        $hash = md5($json);
        if (!$erzwingen && $this->GetBuffer('Balken_' . $id) === $hash) {
            return;
        }
        $this->SetBuffer('Balken_' . $id, $hash);
        $this->veroeffentlichen('energie/' . $id, $json, true);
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
        return 'http://' . $this->eigeneIP() . ':' . self::SYMCON_PORT . $this->hookPfad();
    }

    /**
     * Wird vom WebHook-Control aufgerufen.
     * Routing nur ueber Query-Parameter: ?datei=..., ?api=..., sonst index.html.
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

        // 2. Optional Passwort (HTTP-Basic-Auth, Benutzer "admin")
        $passwort = $this->ReadPropertyString('EditorPasswort');
        if ($passwort !== '') {
            [$benutzer, $pw] = $this->basicAuth();
            $benutzerOk = hash_equals('admin', $benutzer);
            $pwOk = hash_equals($passwort, $pw);
            if (!$benutzerOk || !$pwOk) {
                header('WWW-Authenticate: Basic realm="Wanddisplay-Editor"');
                $this->hookFehler(401, 'Unauthorized', 'Anmeldung erforderlich.');
                return;
            }
        }

        // 3. Routing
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
        $kopfVid = $this->ReadPropertyInteger('KopfTemperatur');
        $temperatur = '';
        if ($kopfVid > 0 && IPS_VariableExists($kopfVid)) {
            $temperatur = $this->formatiert($kopfVid);
        }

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
            $optionen = $this->optionen($k);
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
            'kopf'        => ['temperatur' => $temperatur],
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
        try {
            IPS_SetProperty($this->InstanceID, 'Seiten', (string) json_encode($seiten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
            IPS_SetProperty($this->InstanceID, 'Kacheln', (string) json_encode($kacheln, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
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

            $optionen = [];
            $fehler = $this->optionenPruefen($k['optionen'] ?? [], $typ, $nr, $optionen, $warnungen);
            if ($fehler !== '') {
                return $fehler;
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

        // energie
        if (isset($o['energie'])) {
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

        return ['raeume' => $raeume, 'kategorien' => $kategorien, 'kalender' => $kalender, 'objekte' => $objekte];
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
        if (!in_array($typ, ['energie', 'balken', 'kalender'], true)) {
            return ['ok' => false, 'fehler' => 'Vorschau nur für energie, balken und kalender.'];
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
        try {
            if ($typ === 'energie') {
                $en = $optionen['energie'] ?? [];
                $modus = is_array($en) && ($en['modus'] ?? '') === 'tag' ? 'tag' : 'leistung';
                $paket = $this->energiePaket($kachel, $modus);
            } elseif ($typ === 'balken') {
                $paket = $this->balkenPaket($kachel);
            } else {
                $paket = $this->kalenderPaket($optionen);
            }
        } catch (Throwable $e) {
            return ['ok' => false, 'fehler' => 'Berechnung fehlgeschlagen: ' . $e->getMessage()];
        }
        $antwort = ['ok' => true, 'paket' => $paket];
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
        ];
    }

    /**
     * Symcon-8-Darstellung defensiv auslesen (Felder ICON, SUFFIX, MIN, MAX, OPTIONS, PROFILE,
     * Gross-/Kleinschreibung egal). Quelle: IPS_GetVariablePresentation() (Symcon 8.1+),
     * sonst evtl. vorhandene Felder in IPS_GetVariable(). Fehlt alles, kommen leere Werte zurueck.
     */
    private function darstellung(int $vid, array $v): array
    {
        $erg = ['icon' => '', 'suffix' => '', 'min' => null, 'max' => null, 'optionen' => false, 'profil' => ''];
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
     *  2. Profil ~ShutterPosition / ~Shutter* oder Profilname mit "rollo"/"jalousie" -> rollo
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
            'rollo'    => 'window-maximize',
            'heizung'  => 'temperature-half',
            'wert'     => 'gauge',
            'auswahl'  => 'list',
            'text'     => 'font',
            'skript'   => 'play',
        ];
        return $standard[$art] ?? 'circle-info';
    }
}
