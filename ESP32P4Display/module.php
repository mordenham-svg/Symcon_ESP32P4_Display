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
    private const KACHEL_TYPEN = ['schalter', 'taster', 'dimmer', 'anzeige'];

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
    }

    public function ApplyChanges()
    {
        parent::ApplyChanges();

        // nur Nachrichten dieses Displays empfangen ("/" kann im JSON als "\/" kodiert sein)
        $teile = array_map(fn ($t) => preg_quote($t), explode('/', $this->ReadPropertyString('Topic')));
        $this->SetReceiveDataFilter('.*"Topic":"' . implode('(\\\\\/|\/)', $teile) . '.*');

        // Variablen beobachten, damit Änderungen sofort ans Display gehen
        foreach (json_decode($this->ReadAttributeString('Beobachtet'), true) as $vid) {
            $this->UnregisterMessage($vid, VM_UPDATE);
        }
        $beobachtet = [];
        $vids = array_map(fn ($k) => (int) $k['Variable'], $this->kacheln());
        $vids[] = $this->ReadPropertyInteger('KopfTemperatur');
        foreach ($vids as $vid) {
            if ($vid > 0 && IPS_VariableExists($vid) && !in_array($vid, $beobachtet, true)) {
                $this->RegisterMessage($vid, VM_UPDATE);
                $beobachtet[] = $vid;
            }
        }
        $this->WriteAttributeString('Beobachtet', json_encode($beobachtet));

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
        if ($SenderID === $this->ReadPropertyInteger('KopfTemperatur')) {
            $this->kopfSenden();
        }
        foreach ($this->kacheln() as $id => $k) {
            if ((int) $k['Variable'] === $SenderID) {
                $this->wertSenden($id, $k);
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
            $kacheln[] = [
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
        $daten = [
            't'  => GetValueFormatted($vid),
            'v'  => is_numeric($wert) || is_bool($wert) ? (float) $wert : 0,
            'an' => $this->istAn($wert, (float) $k['Min']),
        ];
        $this->veroeffentlichen('wert/' . $id, json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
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

    private function veroeffentlichen(string $unterthema, string $payload): void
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
            'Retain'           => true,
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
        $fehler = $this->layoutPruefen($daten, $seiten, $kacheln);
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
        return ['ok' => true];
    }

    /**
     * Prueft das Editor-Layout (0-basiert) vollstaendig und wandelt es in die
     * Listen-Eigenschaften (1-basiert) um. Rueckgabe: Fehlertext oder ''.
     */
    private function layoutPruefen(array $daten, array &$seitenListe, array &$kachelListe): string
    {
        $seitenListe = [];
        $kachelListe = [];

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
                return $nr . ': Die Variable #' . $variable . ' gibt es nicht (mehr).';
            }
            $skript = $this->ganzzahl($k['skript'] ?? 0);
            if ($skript === null || $skript < 0) {
                return $nr . ': Das Skript muss eine Objekt-ID sein.';
            }
            if ($skript > 0 && !IPS_ScriptExists($skript)) {
                return $nr . ': Das Skript #' . $skript . ' gibt es nicht (mehr).';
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
            ];
        }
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
                [$pfad, $raum] = $this->pfadUndRaum((int) $o['ParentID'], $cache);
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
                [$pfad, $raum] = $this->pfadUndRaum((int) $o['ParentID'], $cache);
                $objekte[] = [
                    'id'     => $sid,
                    'objekt' => 'skript',
                    'name'   => (string) $o['ObjectName'],
                    'pfad'   => $pfad,
                    'raum'   => $raum,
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

        return ['raeume' => $raeume, 'objekte' => $objekte];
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

    /** Pfad (Namen der Eltern, " / ") und Raum (naechste Kategorie nach oben, sonst ""). */
    private function pfadUndRaum(int $parent, array &$cache): array
    {
        $namen = [];
        $raum = '';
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
            if ($raum === '' && $typ === 0) {   // ObjectType 0 = Kategorie
                $raum = $name;
            }
            $parent = $naechster;
        }
        return [implode(' / ', $namen), $raum];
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
