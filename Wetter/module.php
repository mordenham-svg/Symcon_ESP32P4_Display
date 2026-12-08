<?php

declare(strict_types=1);

/**
 * Wetter (Open-Meteo)
 *
 * Ruft die aktuelle Lage und die Tagesvorhersage bei Open-Meteo ab (kostenlos, ohne Konto/Schluessel)
 * und stellt sie fuer die Kachel `wetter` des Wanddisplays bereit (siehe docs/schnittstelle-kacheln-6.md,
 * Abschnitte 1 und 2).
 *
 *   WTR_Daten($id)    JSON {"v":1,"ts":..,"jetzt":{..},"tage":[..]} fuer das Display-Modul
 *   WTR_Abrufen($id)  sofort abrufen (auch Timer "Abruf" per RequestAction-Ident "Abrufen")
 *
 * Variable "LetzteAktualisierung" wird nach jedem erfolgreichen Abruf gesetzt (auch ohne Aenderung);
 * das Display-Modul beobachtet sie (VM_UPDATE) und sendet daraufhin <topic>/wetter/<id>.
 */
class Wetter extends IPSModule
{
    private const ADRESSE = 'https://api.open-meteo.com/v1/forecast';
    private const ZONE = 'Europe/Berlin';

    /** Symcon-Standortsteuerung (Eigenschaft "Location" als JSON {"latitude":..,"longitude":..}) */
    private const STANDORT_GUID = '{45E97A63-F870-408A-B259-2933F7EABF74}';

    private const STATUS_ABRUF = 201;
    private const STATUS_STANDORT = 202;

    private const PROFIL_NIEDERSCHLAG = 'WTR.Niederschlag';

    /** Wochentage kurz, Index = ISO-Wochentag - 1 (unabhaengig von der PHP-Locale) */
    private const TAGNAMEN = ['Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa', 'So'];

    public function Create()
    {
        parent::Create();

        // 0/0 = Standort aus der Symcon-Standortsteuerung
        $this->RegisterPropertyFloat('Breite', 0.0);
        $this->RegisterPropertyFloat('Laenge', 0.0);
        $this->RegisterPropertyInteger('Intervall', 15);
        $this->RegisterPropertyInteger('Tage', 7);

        // Letzte gute Antwort von Open-Meteo (Rohdaten) und Zeit des Abrufs
        $this->RegisterAttributeString('Antwort', '');
        $this->RegisterAttributeInteger('Abrufzeit', 0);

        if (!IPS_VariableProfileExists(self::PROFIL_NIEDERSCHLAG)) {
            IPS_CreateVariableProfile(self::PROFIL_NIEDERSCHLAG, VARIABLETYPE_FLOAT);
            IPS_SetVariableProfileDigits(self::PROFIL_NIEDERSCHLAG, 1);
            IPS_SetVariableProfileText(self::PROFIL_NIEDERSCHLAG, '', ' mm');
            IPS_SetVariableProfileIcon(self::PROFIL_NIEDERSCHLAG, 'Rainfall');
        }

        $this->RegisterVariableFloat('Temperatur', 'Temperatur', '~Temperature', 1);
        $this->RegisterVariableFloat('Gefuehlt', 'Gefühlte Temperatur', '~Temperature', 2);
        $this->RegisterVariableInteger('Feuchte', 'Luftfeuchte', '~Humidity', 3);
        $this->RegisterVariableFloat('Wind', 'Wind', '~WindSpeed.kmh', 4);
        $this->RegisterVariableFloat('Niederschlag', 'Niederschlag', self::PROFIL_NIEDERSCHLAG, 5);
        $this->RegisterVariableString('Zustand', 'Zustand', '', 6);
        $this->RegisterVariableInteger('Code', 'WMO-Code', '', 7);
        $this->RegisterVariableInteger('LetzteAktualisierung', 'Letzte Aktualisierung', '~UnixTimestamp', 8);

        $this->RegisterTimer('Abruf', 0, 'IPS_RequestAction($_IPS[\'TARGET\'], \'Abrufen\', 0);');
    }

    public function ApplyChanges()
    {
        parent::ApplyChanges();

        // Abruf kurz nach dem Speichern (nicht hier, damit die Konsole nicht bis zu 10 s wartet);
        // Abrufen() stellt danach das normale Intervall ein.
        $this->SetTimerInterval('Abruf', 2000);
    }

    public function RequestAction($Ident, $Value)
    {
        switch ($Ident) {
            case 'Abrufen':
                $this->Abrufen();
                break;
            default:
                throw new Exception('Ungültiger Ident: ' . $Ident);
        }
    }

    /**
     * Ruft Open-Meteo ab und setzt die Variablen. Timer "Abruf" und Knopf "Jetzt abrufen".
     * Bei Fehlern bleiben die letzten guten Daten erhalten.
     */
    public function Abrufen(): bool
    {
        $this->SetTimerInterval('Abruf', $this->intervall() * 60 * 1000);

        $ort = $this->standort();
        if ($ort === null) {
            $this->fehler(self::STATUS_STANDORT, 'Kein Standort: Breite/Länge eintragen oder in der Standortsteuerung setzen');
            return false;
        }

        $adresse = self::ADRESSE
            . '?latitude=' . $this->zahl($ort[0])
            . '&longitude=' . $this->zahl($ort[1])
            . '&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,precipitation,wind_speed_10m'
            . '&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,precipitation_sum,sunrise,sunset'
            . '&timezone=Europe%2FBerlin'
            . '&forecast_days=' . $this->tage()
            . '&wind_speed_unit=kmh';
        $this->SendDebug('Abruf', $adresse, 0);

        $fehler = '';
        $inhalt = $this->laden($adresse, $fehler);
        if ($inhalt === null) {
            $this->fehler(self::STATUS_ABRUF, 'Abruf fehlgeschlagen: ' . $fehler);
            return false;
        }
        $daten = json_decode($inhalt, true);
        if (!is_array($daten) || !isset($daten['current']) || !is_array($daten['current'])
            || !isset($daten['daily']['time']) || !is_array($daten['daily']['time'])) {
            $this->fehler(self::STATUS_ABRUF, 'Abruf fehlgeschlagen: Antwort ist kein gültiges Open-Meteo-JSON');
            return false;
        }

        $jetzt = time();
        $this->WriteAttributeString('Antwort', $inhalt);
        $this->WriteAttributeInteger('Abrufzeit', $jetzt);
        $this->SendDebug('Abruf', strlen($inhalt) . ' Bytes, ' . count($daten['daily']['time']) . ' Tage', 0);

        if ($this->status() !== IS_ACTIVE) {
            $this->SetStatus(IS_ACTIVE);
        }

        $c = $daten['current'];
        $code = $this->ganz($c['weather_code'] ?? null, -1);
        $this->setzen('Temperatur', $this->runden($c['temperature_2m'] ?? null));
        $this->setzen('Gefuehlt', $this->runden($c['apparent_temperature'] ?? null));
        $this->setzen('Feuchte', $this->ganz($c['relative_humidity_2m'] ?? null, 0));
        $this->setzen('Wind', $this->runden($c['wind_speed_10m'] ?? null));
        $this->setzen('Niederschlag', $this->runden($c['precipitation'] ?? null));
        $this->setzen('Zustand', $this->wmo($code, true)[0]);
        $this->setzen('Code', $code);
        // Signal fuer das Display-Modul (VM_UPDATE), auch wenn unveraendert
        $this->SetValue('LetzteAktualisierung', $jetzt);
        return true;
    }

    /**
     * Display-fertige Daten aus der letzten guten Antwort (Format: Schnittstelle 6, Abschnitt 2).
     * Ohne Daten: {"v":1,"ts":0,"jetzt":null,"tage":[]}.
     */
    public function Daten(): string
    {
        $aus = ['v' => 1, 'ts' => $this->ReadAttributeInteger('Abrufzeit'), 'jetzt' => null, 'tage' => []];
        $daten = json_decode($this->ReadAttributeString('Antwort'), true);
        if (is_array($daten)) {
            $aus = $this->aufbereiten($daten, $aus['ts']);
        }
        return (string) json_encode($aus, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES
            | JSON_PRESERVE_ZERO_FRACTION | JSON_INVALID_UTF8_SUBSTITUTE);
    }

    // ------------------------------------------------------------------------------------------
    // Aufbereitung
    // ------------------------------------------------------------------------------------------

    private function aufbereiten(array $daten, int $ts): array
    {
        $aus = ['v' => 1, 'ts' => $ts, 'jetzt' => null, 'tage' => []];

        if (isset($daten['current']) && is_array($daten['current'])) {
            $c = $daten['current'];
            $code = $this->ganz($c['weather_code'] ?? null, -1);
            $tag = $this->ganz($c['is_day'] ?? null, 1) !== 0;
            [$txt, $sym] = $this->wmo($code, $tag);
            $aus['jetzt'] = [
                't'    => $this->runden($c['temperature_2m'] ?? null),
                'g'    => $this->runden($c['apparent_temperature'] ?? null),
                'rh'   => $this->ganz($c['relative_humidity_2m'] ?? null, 0),
                'wind' => $this->ganz($c['wind_speed_10m'] ?? null, 0),
                'n'    => $this->runden($c['precipitation'] ?? null),
                'code' => $code,
                'sym'  => $sym,
                'txt'  => $txt
            ];
        }

        $d = $daten['daily'] ?? null;
        if (is_array($d) && isset($d['time']) && is_array($d['time'])) {
            $anzahl = min(count($d['time']), $this->tage());
            for ($i = 0; $i < $anzahl; $i++) {
                $datum = (string) $d['time'][$i];
                $max = $d['temperature_2m_max'][$i] ?? null;
                $min = $d['temperature_2m_min'][$i] ?? null;
                $wt = $this->wochentag($datum);
                if ($wt === '' || !is_numeric($max) || !is_numeric($min)) {
                    break;      // unvollstaendiger Tag: Vorhersage hier abschneiden
                }
                $code = $this->ganz($d['weather_code'][$i] ?? null, -1);
                [$txt, $sym] = $this->wmo($code, true);
                $aus['tage'][] = [
                    'd'   => $datum,
                    'wt'  => $wt,
                    'sym' => $sym,
                    'txt' => $txt,
                    'max' => $this->runden($max),
                    'min' => $this->runden($min),
                    'rp'  => $this->ganz($d['precipitation_probability_max'][$i] ?? null, 0),
                    'rmm' => $this->runden($d['precipitation_sum'][$i] ?? null)
                ];
            }
        }
        return $aus;
    }

    /**
     * WMO-Wettercode → [deutscher Text, FontAwesome-Symbol]; $tag waehlt Sonne/Mond (nur "jetzt").
     */
    private function wmo(int $code, bool $tag): array
    {
        switch ($code) {
            case 0:
                return ['Klar', $tag ? 'sun' : 'moon'];
            case 1:
                return ['Überwiegend klar', $tag ? 'cloud-sun' : 'cloud-moon'];
            case 2:
                return ['Teilweise bewölkt', $tag ? 'cloud-sun' : 'cloud-moon'];
            case 3:
                return ['Bedeckt', 'cloud'];
            case 45:
            case 48:
                return ['Nebel', 'smog'];
            case 51:
            case 53:
            case 55:
            case 56:
            case 57:
                return ['Nieselregen', 'cloud-rain'];
            case 61:
            case 63:
            case 66:
            case 80:
            case 81:
                return ['Regen', 'cloud-rain'];
            case 65:
            case 67:
            case 82:
                return ['Starkregen', 'cloud-showers-heavy'];
            case 71:
            case 73:
            case 75:
            case 77:
            case 85:
            case 86:
                return ['Schnee', 'snowflake'];
            case 95:
            case 96:
            case 99:
                return ['Gewitter', 'cloud-bolt'];
            default:
                return ['—', 'cloud'];
        }
    }

    /** "JJJJ-MM-TT" → "Mo".."So" (leer bei ungueltigem Datum) */
    private function wochentag(string $datum): string
    {
        if (!preg_match('/^\d{4}-\d{2}-\d{2}$/', $datum)) {
            return '';
        }
        $d = DateTimeImmutable::createFromFormat('!Y-m-d', $datum, new DateTimeZone(self::ZONE));
        if ($d === false) {
            return '';
        }
        return self::TAGNAMEN[((int) $d->format('N')) - 1];
    }

    /** Auf 0,1 runden; fehlende Werte → 0.0 */
    private function runden($wert): float
    {
        return is_numeric($wert) ? round((float) $wert, 1) : 0.0;
    }

    private function ganz($wert, int $standard): int
    {
        return is_numeric($wert) ? (int) round((float) $wert) : $standard;
    }

    // ------------------------------------------------------------------------------------------
    // Abruf, Standort, Status
    // ------------------------------------------------------------------------------------------

    private function intervall(): int
    {
        return max(10, min(120, $this->ReadPropertyInteger('Intervall')));
    }

    private function tage(): int
    {
        return max(1, min(7, $this->ReadPropertyInteger('Tage')));
    }

    /** [Breite, Laenge] aus den Eigenschaften, bei 0/0 aus der Standortsteuerung; null = keiner */
    private function standort(): ?array
    {
        $breite = $this->ReadPropertyFloat('Breite');
        $laenge = $this->ReadPropertyFloat('Laenge');
        if ($breite != 0.0 || $laenge != 0.0) {
            return $this->gueltig($breite, $laenge) ? [$breite, $laenge] : null;
        }
        foreach (IPS_GetInstanceListByModuleID(self::STANDORT_GUID) as $id) {
            $ort = @IPS_GetProperty($id, 'Location');
            if (is_string($ort)) {
                $ort = json_decode($ort, true);
            }
            if (is_array($ort) && is_numeric($ort['latitude'] ?? null) && is_numeric($ort['longitude'] ?? null)) {
                $breite = (float) $ort['latitude'];
                $laenge = (float) $ort['longitude'];
                if (($breite != 0.0 || $laenge != 0.0) && $this->gueltig($breite, $laenge)) {
                    return [$breite, $laenge];
                }
            }
        }
        return null;
    }

    private function gueltig(float $breite, float $laenge): bool
    {
        return $breite >= -90.0 && $breite <= 90.0 && $laenge >= -180.0 && $laenge <= 180.0;
    }

    /** Koordinate mit Punkt und hoechstens 4 Nachkommastellen (unabhaengig von der Locale) */
    private function zahl(float $wert): string
    {
        return number_format($wert, 4, '.', '');
    }

    private function laden(string $adresse, string &$fehler): ?string
    {
        $kontext = stream_context_create([
            'http' => [
                'method'        => 'GET',
                'timeout'       => 10,
                'user_agent'    => 'Mozilla/5.0 (compatible; Symcon-Wetter)',
                'header'        => "Accept: application/json\r\n",
                'ignore_errors' => true
            ],
            'ssl'  => [
                'verify_peer'      => true,
                'verify_peer_name' => true
            ]
        ]);
        $inhalt = @file_get_contents($adresse, false, $kontext);
        if (function_exists('http_get_last_response_headers')) {
            $kopf = http_get_last_response_headers() ?? [];
        } else {
            $kopf = $http_response_header ?? [];
        }
        if ($inhalt === false) {
            $e = error_get_last();
            $fehler = 'keine Verbindung oder Zeitüberschreitung' . (is_array($e) ? ' (' . $e['message'] . ')' : '');
            return null;
        }
        $code = 0;
        foreach ($kopf as $zeile) {
            if (preg_match('#^HTTP/\S+\s+(\d{3})#', (string) $zeile, $m)) {
                $code = (int) $m[1];
            }
        }
        if ($code !== 0 && ($code < 200 || $code >= 300)) {
            // Open-Meteo liefert bei Fehlern {"error":true,"reason":"..."}
            $j = json_decode($inhalt, true);
            $grund = is_array($j) && isset($j['reason']) ? ': ' . (string) $j['reason'] : '';
            $fehler = 'HTTP ' . $code . $grund;
            return null;
        }
        return $inhalt;
    }

    private function setzen(string $ident, $wert): void
    {
        if ($this->GetValue($ident) !== $wert) {
            $this->SetValue($ident, $wert);
        }
    }

    private function status(): int
    {
        return (int) IPS_GetInstance($this->InstanceID)['InstanceStatus'];
    }

    private function fehler(int $status, string $text): void
    {
        $this->SendDebug('Fehler', $text, 0);
        if ($this->status() !== $status) {
            $this->LogMessage($text, KL_WARNING);
            $this->SetStatus($status);
        }
    }
}
