<?php

declare(strict_types=1);

/**
 * Wanddisplay (ESP32-P4, 5")
 *
 * Verbindet ein Wanddisplay über den MQTT-Server von IP-Symcon.
 *
 * Topics (Basis = Eigenschaft "Topic"):
 *   <basis>/config        Symcon -> Display  Konfiguration als JSON (retained)
 *   <basis>/wert/<id>     Symcon -> Display  {"t":"21,5 °C","v":21.5,"an":true} (retained)
 *   <basis>/kopf          Symcon -> Display  {"temp":"21,5 °C","zeit":1733500000} Kopfzeile (retained)
 *   <basis>/aktion/<id>   Display -> Symcon  "toggle" | "1" | Zahl
 *   <basis>/hallo         Display -> Symcon  Display ist (neu) verbunden -> alles senden
 *   <basis>/status        Display -> Symcon  "online" / "offline" (Last Will)
 *   <basis>/anwesenheit   Display -> Symcon  "1" / "0" (Radar)
 */
class ESP32P4Display extends IPSModule
{
    private const MQTT_SERVER = '{C6D2AEB3-6E1F-4B2E-8E69-3A1A00246850}';
    private const MQTT_TX = '{043EA491-0325-4ADD-8FC2-A30C8EEB4D3F}';

    public function Create()
    {
        parent::Create();

        $this->ConnectParent(self::MQTT_SERVER);

        $this->RegisterPropertyString('Topic', 'wanddisplay/display1');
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

        $this->RegisterAttributeString('Beobachtet', '[]');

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

        if ($this->HasActiveParent()) {
            $this->Senden();
        }
    }

    public function MessageSink($TimeStamp, $SenderID, $Message, $Data)
    {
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
            'v'       => 1,
            'anzeige' => [
                'timeout'   => $this->ReadPropertyInteger('Timeout'),
                'hell_an'   => $this->ReadPropertyInteger('HelligkeitAn'),
                'hell_ruhe' => $this->ReadPropertyInteger('HelligkeitRuhe'),
                'radar_cm'  => $this->ReadPropertyInteger('Radarweite'),
            ],
            'seiten'  => $seiten,
            'kacheln' => $kacheln,
        ];
        $this->veroeffentlichen('config', json_encode($konfig, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));

        $this->kopfSenden();
        foreach ($this->kacheln() as $id => $k) {
            $this->wertSenden($id, $k);
        }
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
        if (is_bool($wert)) {
            $an = $wert;
        } elseif (is_numeric($wert)) {
            $an = (float) $wert > (float) $k['Min'];
        } else {
            $an = $wert !== '';
        }
        $daten = [
            't'  => GetValueFormatted($vid),
            'v'  => is_numeric($wert) || is_bool($wert) ? (float) $wert : 0,
            'an' => $an,
        ];
        $this->veroeffentlichen('wert/' . $id, json_encode($daten, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES));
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
}
