<?php

declare(strict_types=1);

/**
 * Kalender (iCal)
 *
 * Laedt eine iCal-Datei (z. B. Google "Privatadresse im iCal-Format"), loest Wiederholungen auf und
 * stellt die Termine der naechsten Tage bereit (siehe docs/schnittstelle-kacheln-2.md, Abschnitte 4.5 und 6).
 *
 *   KAL_Termine($id, $Tage, $Max)  JSON-Liste [{"s","e","g","ti","o","f"}] fuer das Display-Modul
 *   KAL_Abrufen($id)               sofort abrufen (auch Timer "Abruf")
 *   KAL_TestAuswerten($id, $Inhalt, $Ab, $Tage)  Parser mit festem Startdatum pruefen (Kalender/test/)
 *
 * Variable "LetzteAktualisierung" wird nach jedem erfolgreichen Abruf gesetzt; das Display-Modul
 * beobachtet sie (VM_UPDATE) und sendet daraufhin <topic>/kalender/<id>.
 *
 * Die Adresse ist geheim (wie ein Passwort): sie erscheint nie in Debug, Meldungen oder Variablen.
 */
class Kalender extends IPSModule
{
    /** Zeitzone fuer ganztaegige und "floating" Termine sowie fuer die Tagesgrenzen */
    private const ZONE = 'Europe/Berlin';

    private const STATUS_ABRUF = 201;
    private const STATUS_FORMAT = 202;

    private const MAX_TEXT = 47;
    /** Schutz gegen endlose Wiederholungsregeln (Perioden je Termin) */
    private const MAX_PERIODEN = 20000;

    private const WOCHENTAGE = ['MO' => 0, 'TU' => 1, 'WE' => 2, 'TH' => 3, 'FR' => 4, 'SA' => 5, 'SU' => 6];
    private const TAGNAMEN = ['Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa', 'So'];

    /** Haeufige Windows-Zeitzonennamen (Outlook/Exchange) */
    private const WINDOWS_ZONEN = [
        'W. Europe Standard Time'        => 'Europe/Berlin',
        'Central Europe Standard Time'   => 'Europe/Budapest',
        'Central European Standard Time' => 'Europe/Warsaw',
        'Romance Standard Time'          => 'Europe/Paris',
        'GMT Standard Time'              => 'Europe/London',
        'GTB Standard Time'              => 'Europe/Athens',
        'E. Europe Standard Time'        => 'Europe/Chisinau',
        'FLE Standard Time'              => 'Europe/Kiev',
        'Eastern Standard Time'          => 'America/New_York',
        'Pacific Standard Time'          => 'America/Los_Angeles',
        'UTC'                            => 'UTC',
        'Coordinated Universal Time'     => 'UTC'
    ];

    /** Zwischenspeicher fuer DateTimeZone-Objekte (nur innerhalb eines Aufrufs) */
    private $zonen = [];

    public function Create()
    {
        parent::Create();

        $this->RegisterPropertyString('Adresse', '');
        $this->RegisterPropertyInteger('Farbe', -1);
        $this->RegisterPropertyInteger('Intervall', 15);
        $this->RegisterPropertyInteger('TageVoraus', 31);

        // Aufgeloeste Termine: [{"s":..,"e":..,"g":bool,"ti":"..","o":".."}, ...]
        $this->RegisterAttributeString('Termine', '[]');

        $this->RegisterVariableString('NaechsterTermin', 'Nächster Termin', '', 1);
        $this->RegisterVariableInteger('LetzteAktualisierung', 'Letzte Aktualisierung', '~UnixTimestamp', 2);

        $this->RegisterTimer('Abruf', 0, 'KAL_Abrufen($_IPS[\'TARGET\']);');
    }

    public function ApplyChanges()
    {
        parent::ApplyChanges();

        if (trim($this->ReadPropertyString('Adresse')) === '') {
            $this->SetTimerInterval('Abruf', 0);
            $this->SetStatus(IS_INACTIVE);
        } else {
            // Abruf kurz nach dem Speichern (nicht hier, damit die Konsole nicht bis zu 10 s wartet);
            // Abrufen() stellt danach das normale Intervall ein.
            $this->SetTimerInterval('Abruf', 2000);
        }
        $this->naechsterTerminSetzen();
    }

    /**
     * Laedt die iCal-Datei und loest die Termine auf. Timer "Abruf" und Knopf "Jetzt abrufen".
     */
    public function Abrufen(): bool
    {
        $adresse = trim($this->ReadPropertyString('Adresse'));
        if ($adresse === '') {
            $this->SetTimerInterval('Abruf', 0);
            $this->SetStatus(IS_INACTIVE);
            return false;
        }
        $this->SetTimerInterval('Abruf', max(5, $this->ReadPropertyInteger('Intervall')) * 60 * 1000);

        if (stripos($adresse, 'webcal://') === 0) {
            $adresse = 'https://' . substr($adresse, 9);
        }

        $fehler = '';
        $inhalt = $this->laden($adresse, $fehler);
        if ($inhalt === null) {
            $this->fehler(self::STATUS_ABRUF, 'Abruf fehlgeschlagen: ' . $fehler);
            $this->naechsterTerminSetzen();
            return false;
        }

        $jetzt = time();
        $von = $this->tagesbeginn($jetzt, 0);
        $bis = $this->tagesbeginn($jetzt, max(1, $this->ReadPropertyInteger('TageVoraus')) + 1);
        $termine = $this->auswerten($inhalt, $von, $bis);
        if ($termine === null) {
            $this->fehler(self::STATUS_FORMAT, 'Die Adresse liefert keinen iCal-Kalender (BEGIN:VCALENDAR fehlt)');
            $this->naechsterTerminSetzen();
            return false;
        }

        $json = (string) json_encode($termine, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
        $geaendert = $json !== $this->ReadAttributeString('Termine');
        $this->WriteAttributeString('Termine', $json);
        $this->SendDebug('Abruf', strlen($inhalt) . ' Bytes, ' . count($termine) . ' Termine im Zeitraum'
            . ($geaendert ? ' (geändert)' : ' (unverändert)'), 0);

        if ($this->status() !== IS_ACTIVE) {
            $this->SetStatus(IS_ACTIVE);
        }
        $this->naechsterTerminSetzen();
        // Signal fuer das Display-Modul (VM_UPDATE), auch wenn unveraendert
        $this->SetValue('LetzteAktualisierung', $jetzt);
        return true;
    }

    /**
     * Termine ab jetzt (laufende eingeschlossen) bis heute 00:00 + $Tage Tage, hoechstens $Max,
     * laufende zuerst, sonst nach Beginn sortiert. Format siehe Schnittstelle 4.5.
     */
    public function Termine(int $Tage, int $Max): string
    {
        $jetzt = time();
        $grenze = $this->tagesbeginn($jetzt, max(1, min(366, $Tage)));
        $farbe = $this->ReadPropertyInteger('Farbe');
        $alle = json_decode($this->ReadAttributeString('Termine'), true);
        if (!is_array($alle)) {
            $alle = [];
        }
        $liste = $this->auswahl($alle, $jetzt, $grenze, max(1, min(100, $Max)), $farbe < 0 ? -1 : $farbe);
        return (string) json_encode($liste, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES | JSON_INVALID_UTF8_SUBSTITUTE);
    }

    /**
     * Testhilfe: wertet iCal-Text aus, Zeitraum ab $Ab (JJJJ-MM-TT, 00:00 Europe/Berlin) fuer $Tage Tage.
     * Liefert alle Vorkommen mit lesbarer Zeit (Europe/Berlin), siehe Kalender/README.md.
     */
    public function TestAuswerten(string $Inhalt, string $Ab, int $Tage): string
    {
        try {
            $start = new DateTimeImmutable($Ab . ' 00:00:00', $this->zone(''));
        } catch (Throwable $e) {
            return 'Ab muss JJJJ-MM-TT sein';
        }
        $von = $start->getTimestamp();
        $bis = $this->tagesbeginn($von, max(1, $Tage));
        $termine = $this->auswerten($Inhalt, $von, $bis);
        if ($termine === null) {
            return 'kein iCal-Kalender';
        }
        $aus = [];
        foreach ($termine as $t) {
            $aus[] = $this->zeitText($t['s']) . ' – ' . $this->zeitText($t['e']) . ($t['g'] ? ' ganztägig' : '')
                . ' | ' . $t['ti'] . ($t['o'] !== '' ? ' | ' . $t['o'] : '');
        }
        return implode("\n", $aus);
    }

    // ------------------------------------------------------------------------------------------
    // Abruf, Status, Variablen
    // ------------------------------------------------------------------------------------------

    private function laden(string $adresse, string &$fehler): ?string
    {
        $kontext = stream_context_create([
            'http' => [
                'method'          => 'GET',
                'timeout'         => 10,
                'user_agent'      => 'Mozilla/5.0 (compatible; iCal-Client)',
                'header'          => "Accept: text/calendar, */*\r\n",
                'follow_location' => 1,
                'max_redirects'   => 5,
                'ignore_errors'   => true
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
            $text = is_array($e) ? (string) $e['message'] : '';
            // Meldung ohne Adresse (geheim)
            $text = (string) preg_replace('#(?:https?|webcal)://\S+#i', '<Adresse>', $text);
            $text = str_replace($adresse, '<Adresse>', $text);
            $fehler = 'keine Verbindung oder Zeitüberschreitung' . ($text !== '' ? ' (' . $text . ')' : '');
            return null;
        }
        $code = 0;
        foreach ($kopf as $zeile) {
            if (preg_match('#^HTTP/\S+\s+(\d{3})#', (string) $zeile, $m)) {
                $code = (int) $m[1];    // nach Weiterleitungen gilt die letzte Statuszeile
            }
        }
        if ($code !== 0 && ($code < 200 || $code >= 300)) {
            $fehler = 'HTTP ' . $code;
            return null;
        }
        if (strncmp($inhalt, "\x1f\x8b", 2) === 0) {
            $entpackt = @gzdecode($inhalt);
            if ($entpackt !== false) {
                $inhalt = $entpackt;
            }
        }
        return $inhalt;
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

    private function naechsterTerminSetzen(): void
    {
        $jetzt = time();
        $liste = json_decode($this->Termine(max(1, $this->ReadPropertyInteger('TageVoraus')) + 1, 1), true);
        $text = 'keine Termine';
        if (is_array($liste) && count($liste) > 0) {
            $t = $liste[0];
            if ($t['s'] <= $jetzt) {
                $wann = 'Jetzt';
            } else {
                $wann = $this->tagText($t['s'], $jetzt) . ($t['g'] ? '' : ', ' . $this->uhrzeit($t['s']));
            }
            $text = $wann . ' – ' . $t['ti'];
        }
        if ($this->GetValue('NaechsterTermin') !== $text) {
            $this->SetValue('NaechsterTermin', $text);
        }
    }

    // ------------------------------------------------------------------------------------------
    // Auswahl und Zeit-Hilfen
    // ------------------------------------------------------------------------------------------

    private function auswahl(array $alle, int $jetzt, int $grenze, int $max, int $farbe): array
    {
        $treffer = [];
        foreach ($alle as $t) {
            if (!is_array($t) || !isset($t['s'], $t['e'])) {
                continue;
            }
            $s = (int) $t['s'];
            $e = (int) $t['e'];
            if (($e > $jetzt || $s >= $jetzt) && $s < $grenze) {
                $treffer[] = [
                    'laufend' => ($s <= $jetzt && $e > $jetzt) ? 0 : 1,
                    's'       => $s,
                    'e'       => $e,
                    'g'       => (bool) ($t['g'] ?? false),
                    'ti'      => (string) ($t['ti'] ?? ''),
                    'o'       => (string) ($t['o'] ?? '')
                ];
            }
        }
        usort($treffer, function (array $a, array $b): int {
            return [$a['laufend'], $a['s'], $a['e'], $a['ti']] <=> [$b['laufend'], $b['s'], $b['e'], $b['ti']];
        });
        $aus = [];
        foreach (array_slice($treffer, 0, $max) as $t) {
            $aus[] = ['s' => $t['s'], 'e' => $t['e'], 'g' => $t['g'], 'ti' => $t['ti'], 'o' => $t['o'], 'f' => $farbe];
        }
        return $aus;
    }

    /** 00:00 (Europe/Berlin) des Tages von $ts plus $plusTage Tage */
    private function tagesbeginn(int $ts, int $plusTage): int
    {
        $zone = $this->zone('');
        return $this->lokalZeit($zone, $this->tagVonZeit($ts, $zone) + $plusTage, 0);
    }

    private function lokal(int $ts): DateTimeImmutable
    {
        return (new DateTimeImmutable('@' . $ts))->setTimezone($this->zone(''));
    }

    private function zeitText(int $ts): string
    {
        $d = $this->lokal($ts);
        return self::TAGNAMEN[(int) $d->format('N') - 1] . ' ' . $d->format('d.m.Y H:i');
    }

    private function uhrzeit(int $ts): string
    {
        return $this->lokal($ts)->format('H:i');
    }

    private function tagText(int $ts, int $jetzt): string
    {
        $zone = $this->zone('');
        $diff = $this->tagVonZeit($ts, $zone) - $this->tagVonZeit($jetzt, $zone);
        if ($diff === 0) {
            return 'Heute';
        }
        if ($diff === 1) {
            return 'Morgen';
        }
        $d = $this->lokal($ts);
        return self::TAGNAMEN[(int) $d->format('N') - 1] . ' ' . $d->format('j.n.');
    }

    // ------------------------------------------------------------------------------------------
    // iCal-Parser (RFC 5545, ohne Bibliotheken)
    // ------------------------------------------------------------------------------------------

    /**
     * Liefert alle Vorkommen, die den Zeitraum [$von, $bis) beruehren, sortiert;
     * null, wenn der Text kein Kalender ist.
     */
    private function auswerten(string $ics, int $von, int $bis): ?array
    {
        if (strpos($ics, 'BEGIN:VCALENDAR') === false) {
            return null;
        }
        if (strncmp($ics, "\xEF\xBB\xBF", 3) === 0) {
            $ics = substr($ics, 3);
        }
        // Zeilenenden vereinheitlichen, dann entfalten (Folgezeile beginnt mit Leerzeichen oder Tab)
        $ics = str_replace(["\r\n", "\r"], "\n", $ics);
        $ics = (string) preg_replace('/\n[ \t]/', '', $ics);
        if (!preg_match('//u', $ics) && function_exists('mb_convert_encoding')) {
            $ics = (string) mb_convert_encoding($ics, 'UTF-8', 'ISO-8859-1');
        }

        $roh = $this->komponentenLesen($ics);

        // Ueberschriebene Vorkommen je UID (RECURRENCE-ID, auch abgesagte)
        $ueber = [];
        $ereignisse = [];
        foreach ($roh as $r) {
            try {
                $ev = $this->ereignisLesen($r);
            } catch (Throwable $e) {
                $this->SendDebug('Parser', 'Termin übersprungen: ' . $e->getMessage(), 0);
                continue;
            }
            if ($ev === null) {
                continue;
            }
            if ($ev['rid'] !== null) {
                $ueber[$ev['uid']][$ev['rid']] = true;
            }
            $ereignisse[] = $ev;
        }

        $termine = [];
        foreach ($ereignisse as $ev) {
            if ($ev['abgesagt']) {
                continue;
            }
            try {
                $starts = ($ev['rid'] === null && $ev['regel'] !== null)
                    ? $this->wiederholungen($ev, $von, $bis)
                    : [$ev['tag0']];
            } catch (Throwable $e) {
                $this->SendDebug('Parser', 'Wiederholung übersprungen: ' . $e->getMessage(), 0);
                $starts = [$ev['tag0']];
            }
            $ausgelassen = ($ev['rid'] === null) ? ($ueber[$ev['uid']] ?? []) : [];
            foreach ($starts as $tag) {
                $s = $this->lokalZeit($ev['tz'], $tag, $ev['sek0']);
                if (isset($ev['exTs'][$s]) || isset($ev['exTag'][$tag]) || isset($ausgelassen[$s])) {
                    continue;
                }
                $e = $ev['ganz']
                    ? $this->lokalZeit($ev['tz'], $tag + $ev['dauerTage'], 0)
                    : $s + $ev['dauerSek'];
                if (($e > $von || $s >= $von) && $s < $bis) {
                    $termine[] = ['s' => $s, 'e' => $e, 'g' => $ev['ganz'], 'ti' => $ev['titel'], 'o' => $ev['ort']];
                }
            }
        }
        usort($termine, function (array $a, array $b): int {
            return [$a['s'], $a['e'], $a['ti']] <=> [$b['s'], $b['e'], $b['ti']];
        });
        return $termine;
    }

    /** Zerlegt den entfalteten Text in VEVENT-Eigenschaften: [ ['NAME' => [[param, wert], ...]], ... ] */
    private function komponentenLesen(string $ics): array
    {
        $ereignisse = [];
        $stapel = [];
        $aktuell = null;
        foreach (explode("\n", $ics) as $zeile) {
            if (trim($zeile) === '') {
                continue;
            }
            $teil = $this->zeileZerlegen($zeile);
            if ($teil === null) {
                continue;
            }
            [$name, $param, $wert] = $teil;
            if ($name === 'BEGIN') {
                $komp = strtoupper(trim($wert));
                $stapel[] = $komp;
                if ($komp === 'VEVENT') {
                    $aktuell = [];
                }
                continue;
            }
            if ($name === 'END') {
                if (strtoupper(trim($wert)) === 'VEVENT' && $aktuell !== null) {
                    $ereignisse[] = $aktuell;
                    $aktuell = null;
                }
                array_pop($stapel);
                continue;
            }
            if ($aktuell === null || end($stapel) !== 'VEVENT') {
                continue;   // VCALENDAR, VTIMEZONE, VALARM ...
            }
            $aktuell[$name][] = [$param, $wert];
        }
        return $ereignisse;
    }

    /** "NAME;P1=a;P2="b:c":wert" -> [NAME, [P1 => a, P2 => b:c], wert] */
    private function zeileZerlegen(string $zeile): ?array
    {
        $laenge = strlen($zeile);
        $inAnf = false;
        $pos = -1;
        for ($i = 0; $i < $laenge; $i++) {
            $c = $zeile[$i];
            if ($c === '"') {
                $inAnf = !$inAnf;
            } elseif ($c === ':' && !$inAnf) {
                $pos = $i;
                break;
            }
        }
        if ($pos <= 0) {
            return null;
        }
        $kopf = substr($zeile, 0, $pos);
        $wert = (string) substr($zeile, $pos + 1);
        preg_match_all('/(?:[^;"]|"[^"]*")+/', $kopf, $m);
        $teile = $m[0];
        $name = strtoupper(trim((string) array_shift($teile)));
        $punkt = strrpos($name, '.');     // Gruppen-Praefix "item1.SUMMARY"
        if ($punkt !== false) {
            $name = substr($name, $punkt + 1);
        }
        if ($name === '') {
            return null;
        }
        $param = [];
        foreach ($teile as $t) {
            $p = strpos($t, '=');
            if ($p === false) {
                continue;
            }
            $param[strtoupper(trim(substr($t, 0, $p)))] = trim(substr($t, $p + 1), " \t\"");
        }
        return [$name, $param, $wert];
    }

    /** Ein VEVENT auswerten; null ohne gueltiges DTSTART */
    private function ereignisLesen(array $r): ?array
    {
        if (!isset($r['DTSTART'][0])) {
            return null;
        }
        $start = $this->datumLesen($r['DTSTART'][0][0], $r['DTSTART'][0][1], $this->zone(''));
        if ($start === null) {
            return null;
        }
        $tz = $start['tz'];
        $ganz = $start['ganz'];

        $dauerTage = 1;
        $dauerSek = 0;
        $ende = isset($r['DTEND'][0]) ? $this->datumLesen($r['DTEND'][0][0], $r['DTEND'][0][1], $tz) : null;
        if ($ende !== null) {
            if ($ganz) {
                $dauerTage = max(1, $ende['tag'] - $start['tag']);   // DTEND exklusiv
            } else {
                $dauerSek = max(0, $ende['ts'] - $start['ts']);
            }
        } elseif (isset($r['DURATION'][0])) {
            $sek = $this->dauerLesen($r['DURATION'][0][1]);
            if ($ganz) {
                $dauerTage = max(1, intdiv($sek + 86399, 86400));
            } else {
                $dauerSek = max(0, $sek);
            }
        }

        $regel = null;
        if (isset($r['RRULE'][0])) {
            $regel = $this->regelLesen($r['RRULE'][0][1], $tz);
        }

        $exTs = [];
        $exTag = [];
        foreach ($r['EXDATE'] ?? [] as [$p, $w]) {
            foreach (explode(',', $w) as $einzel) {
                $d = $this->datumLesen($p, $einzel, $tz);
                if ($d === null) {
                    continue;
                }
                if ($d['ganz']) {
                    $exTag[$d['tag']] = true;
                } else {
                    $exTs[$d['ts']] = true;
                }
            }
        }

        $rid = null;
        if (isset($r['RECURRENCE-ID'][0])) {
            $d = $this->datumLesen($r['RECURRENCE-ID'][0][0], $r['RECURRENCE-ID'][0][1], $tz);
            if ($d !== null) {
                $rid = $d['ts'];
            }
        }

        $status = strtoupper(trim($r['STATUS'][0][1] ?? ''));
        return [
            'uid'       => trim($r['UID'][0][1] ?? ''),
            'rid'       => $rid,
            'abgesagt'  => $status === 'CANCELLED',
            'titel'     => $this->bereinigen($this->text($r['SUMMARY'][0][1] ?? '')),
            'ort'       => $this->bereinigen($this->text($r['LOCATION'][0][1] ?? '')),
            'tz'        => $tz,
            'ganz'      => $ganz,
            'tag0'      => $start['tag'],
            'sek0'      => $start['sek'],
            'dauerTage' => $dauerTage,
            'dauerSek'  => $dauerSek,
            'regel'     => $regel,
            'exTs'      => $exTs,
            'exTag'     => $exTag
        ];
    }

    /**
     * Datum/Zeit lesen: JJJJMMTT (ganztaegig, Europe/Berlin), JJJJMMTTThhmmssZ (UTC),
     * JJJJMMTTThhmmss mit TZID oder "floating" (dann $standard).
     * Ergebnis: ganz, tz, tag (lokale Tagesnummer), sek (Sekunden seit lokaler Mitternacht), ts
     */
    private function datumLesen(array $param, string $wert, DateTimeZone $standard): ?array
    {
        $wert = trim($wert);
        if (preg_match('/^(\d{4})(\d{2})(\d{2})$/', $wert, $m)) {
            $tz = $this->zone('');
            $tag = $this->tagNummer((int) $m[1], (int) $m[2], (int) $m[3]);
            return ['ganz' => true, 'tz' => $tz, 'tag' => $tag, 'sek' => 0, 'ts' => $this->lokalZeit($tz, $tag, 0)];
        }
        if (preg_match('/^(\d{4})(\d{2})(\d{2})T(\d{2})(\d{2})(\d{2})(Z?)$/i', $wert, $m)) {
            if ($m[7] !== '') {
                $tz = $this->zone('UTC');
            } elseif (isset($param['TZID']) && $param['TZID'] !== '') {
                $tz = $this->zone($param['TZID']);
            } else {
                $tz = $standard;
            }
            $tag = $this->tagNummer((int) $m[1], (int) $m[2], (int) $m[3]);
            $sek = min(86399, (int) $m[4] * 3600 + (int) $m[5] * 60 + min(59, (int) $m[6]));
            return ['ganz' => false, 'tz' => $tz, 'tag' => $tag, 'sek' => $sek, 'ts' => $this->lokalZeit($tz, $tag, $sek)];
        }
        return null;
    }

    /** DURATION (z. B. PT1H30M, P1D, P2W, -PT15M) in Sekunden */
    private function dauerLesen(string $wert): int
    {
        if (!preg_match('/^([+-]?)P(?:(\d+)W)?(?:(\d+)D)?(?:T(?:(\d+)H)?(?:(\d+)M)?(?:(\d+)S)?)?$/i', trim($wert), $m)) {
            return 0;
        }
        $sek = (int) ($m[2] ?? 0) * 604800 + (int) ($m[3] ?? 0) * 86400
            + (int) ($m[4] ?? 0) * 3600 + (int) ($m[5] ?? 0) * 60 + (int) ($m[6] ?? 0);
        return $m[1] === '-' ? -$sek : $sek;
    }

    /** RRULE lesen; null bei nicht unterstuetzter Frequenz (dann nur das erste Vorkommen) */
    private function regelLesen(string $wert, DateTimeZone $tz): ?array
    {
        $r = ['FREQ' => '', 'INTERVAL' => 1, 'COUNT' => 0, 'UNTIL' => null, 'BYDAY' => [],
              'BYMONTHDAY' => [], 'BYMONTH' => [], 'BYSETPOS' => [], 'WKST' => 0];
        foreach (explode(';', trim($wert)) as $teil) {
            $kv = explode('=', $teil, 2);
            if (count($kv) !== 2) {
                continue;
            }
            $k = strtoupper(trim($kv[0]));
            $v = trim($kv[1]);
            switch ($k) {
                case 'FREQ':
                    $r['FREQ'] = strtoupper($v);
                    break;
                case 'INTERVAL':
                    $r['INTERVAL'] = max(1, (int) $v);
                    break;
                case 'COUNT':
                    $r['COUNT'] = max(0, (int) $v);
                    break;
                case 'UNTIL':
                    $r['UNTIL'] = $this->datumLesen([], $v, $tz);
                    break;
                case 'BYDAY':
                    foreach (explode(',', $v) as $x) {
                        if (preg_match('/^([+-]?\d{1,2})?(MO|TU|WE|TH|FR|SA|SU)$/i', trim($x), $m)) {
                            $r['BYDAY'][] = [(int) $m[1], self::WOCHENTAGE[strtoupper($m[2])]];
                        }
                    }
                    break;
                case 'BYMONTHDAY':
                    foreach (explode(',', $v) as $x) {
                        $n = (int) trim($x);
                        if ($n !== 0 && $n >= -31 && $n <= 31) {
                            $r['BYMONTHDAY'][] = $n;
                        }
                    }
                    break;
                case 'BYMONTH':
                    foreach (explode(',', $v) as $x) {
                        $n = (int) trim($x);
                        if ($n >= 1 && $n <= 12) {
                            $r['BYMONTH'][] = $n;
                        }
                    }
                    break;
                case 'BYSETPOS':
                    foreach (explode(',', $v) as $x) {
                        $n = (int) trim($x);
                        if ($n !== 0 && $n >= -366 && $n <= 366) {
                            $r['BYSETPOS'][] = $n;
                        }
                    }
                    break;
                case 'WKST':
                    $r['WKST'] = self::WOCHENTAGE[strtoupper($v)] ?? 0;
                    break;
            }
        }
        if (!in_array($r['FREQ'], ['DAILY', 'WEEKLY', 'MONTHLY', 'YEARLY'], true)) {
            return null;
        }
        return $r;
    }

    /**
     * Lokale Starttage (Tagesnummern in der Zeitzone des Termins) aller Vorkommen bis zum Zeitraumende.
     * DTSTART ist immer das erste Vorkommen und zaehlt bei COUNT mit; EXDATE zaehlt ebenfalls mit (RFC 5545).
     */
    private function wiederholungen(array $ev, int $von, int $bis): array
    {
        $r = $ev['regel'];
        $tz = $ev['tz'];
        $tag0 = $ev['tag0'];
        $int = $r['INTERVAL'];
        [$j0, $m0, $d0] = $this->datumAusTag($tag0);

        $bisTag = $this->tagVonZeit($bis, $tz) + 1;
        $laengeTage = $ev['ganz'] ? $ev['dauerTage'] : intdiv($ev['dauerSek'], 86400) + 1;
        $vonTag = $this->tagVonZeit($von, $tz) - $laengeTage - 1;
        $wochenStart0 = $tag0 - $this->mod($this->wochentag($tag0) - $r['WKST'], 7);
        $monat0 = $j0 * 12 + ($m0 - 1);

        // Ohne COUNT: Perioden vor dem Zeitraum ueberspringen
        $k = 0;
        if ($r['COUNT'] === 0 && $vonTag > $tag0) {
            [$jv, $mv] = $this->datumAusTag($vonTag);
            switch ($r['FREQ']) {
                case 'DAILY':
                    $k = intdiv($vonTag - $tag0, $int);
                    break;
                case 'WEEKLY':
                    $k = intdiv($vonTag - $wochenStart0, 7 * $int) - 1;
                    break;
                case 'MONTHLY':
                    $k = intdiv($jv * 12 + ($mv - 1) - $monat0, $int) - 1;
                    break;
                default:
                    $k = intdiv($jv - $j0, $int) - 1;
            }
            $k = max(0, $k);
        }

        $until = $r['UNTIL'];
        $liste = [$tag0];
        $anzahl = 1;
        if ($r['COUNT'] > 0 && $anzahl >= $r['COUNT']) {
            return $liste;
        }
        for ($n = 0; $n < self::MAX_PERIODEN; $n++, $k++) {
            switch ($r['FREQ']) {
                case 'DAILY':
                    $periodenStart = $tag0 + $k * $int;
                    $tage = $this->tageDaily($r, $periodenStart);
                    break;
                case 'WEEKLY':
                    $periodenStart = $wochenStart0 + 7 * $k * $int;
                    $tage = $this->tageWeekly($r, $periodenStart, $this->wochentag($tag0));
                    break;
                case 'MONTHLY':
                    $mi = $monat0 + $k * $int;
                    $periodenStart = $this->tagNummer(intdiv($mi, 12), $mi % 12 + 1, 1);
                    $tage = $this->tageMonat($r, intdiv($mi, 12), $mi % 12 + 1, $d0);
                    $tage = $this->filterMonat($r, $tage);
                    break;
                default:
                    $jahr = $j0 + $k * $int;
                    $periodenStart = $this->tagNummer($jahr, 1, 1);
                    $tage = $this->tageYearly($r, $jahr, $m0, $d0);
            }
            if ($periodenStart > $bisTag) {
                break;
            }
            $tage = $this->setPos($r, $tage);
            foreach ($tage as $t) {
                if ($t <= $tag0) {
                    continue;
                }
                if ($t > $bisTag) {
                    break 2;
                }
                if ($until !== null) {
                    if ($until['ganz']) {
                        if ($t > $until['tag']) {
                            break 2;
                        }
                    } elseif ($this->lokalZeit($tz, $t, $ev['sek0']) > $until['ts']) {
                        break 2;
                    }
                }
                $liste[] = $t;
                $anzahl++;
                if ($r['COUNT'] > 0 && $anzahl >= $r['COUNT']) {
                    break 2;
                }
            }
        }
        return $liste;
    }

    private function tageDaily(array $r, int $t): array
    {
        [$j, $m, $d] = $this->datumAusTag($t);
        if ($r['BYMONTH'] && !in_array($m, $r['BYMONTH'], true)) {
            return [];
        }
        if ($r['BYMONTHDAY']) {
            $n = $this->monatsLaenge($j, $m);
            if (!in_array($d, $r['BYMONTHDAY'], true) && !in_array($d - $n - 1, $r['BYMONTHDAY'], true)) {
                return [];
            }
        }
        if ($r['BYDAY']) {
            $wt = $this->wochentag($t);
            $passt = false;
            foreach ($r['BYDAY'] as [$ord, $w]) {
                if ($w === $wt) {
                    $passt = true;
                }
            }
            if (!$passt) {
                return [];
            }
        }
        return [$t];
    }

    private function tageWeekly(array $r, int $wochenStart, int $wt0): array
    {
        $tage = [];
        if ($r['BYDAY']) {
            foreach ($r['BYDAY'] as [$ord, $w]) {
                $tage[] = $wochenStart + $this->mod($w - $r['WKST'], 7);
            }
        } else {
            $tage[] = $wochenStart + $this->mod($wt0 - $r['WKST'], 7);
        }
        return $this->filterMonat($r, $this->sortiert($tage));
    }

    private function filterMonat(array $r, array $tage): array
    {
        if (!$r['BYMONTH']) {
            return $tage;
        }
        $aus = [];
        foreach ($tage as $t) {
            if (in_array($this->datumAusTag($t)[1], $r['BYMONTH'], true)) {
                $aus[] = $t;
            }
        }
        return $aus;
    }

    /** Tage eines Monats nach BYMONTHDAY/BYDAY (Ordnungszahlen bezogen auf den Monat), sonst Tag $d0 */
    private function tageMonat(array $r, int $j, int $m, int $d0): array
    {
        $n = $this->monatsLaenge($j, $m);
        $erster = $this->tagNummer($j, $m, 1);
        $nachTag = null;
        if ($r['BYMONTHDAY']) {
            $nachTag = [];
            foreach ($r['BYMONTHDAY'] as $md) {
                $d = $md > 0 ? $md : $n + $md + 1;
                if ($d >= 1 && $d <= $n) {
                    $nachTag[] = $erster + $d - 1;
                }
            }
        }
        $nachWt = null;
        if ($r['BYDAY']) {
            $nachWt = $this->wochentageIn($erster, $erster + $n - 1, $r['BYDAY']);
        }
        if ($nachTag !== null && $nachWt !== null) {
            return $this->sortiert(array_values(array_intersect($nachTag, $nachWt)));
        }
        if ($nachTag !== null) {
            return $this->sortiert($nachTag);
        }
        if ($nachWt !== null) {
            return $nachWt;
        }
        return $d0 <= $n ? [$erster + $d0 - 1] : [];
    }

    private function tageYearly(array $r, int $j, int $m0, int $d0): array
    {
        $tage = [];
        if ($r['BYMONTH']) {
            foreach ($r['BYMONTH'] as $m) {
                $tage = array_merge($tage, $this->tageMonat($r, $j, $m, $d0));
            }
        } elseif ($r['BYDAY'] && !$r['BYMONTHDAY']) {
            // Ordnungszahlen bezogen auf das Jahr (z. B. 20MO)
            $tage = $this->wochentageIn($this->tagNummer($j, 1, 1), $this->tagNummer($j, 12, 31), $r['BYDAY']);
        } elseif ($r['BYMONTHDAY']) {
            for ($m = 1; $m <= 12; $m++) {
                $tage = array_merge($tage, $this->tageMonat($r, $j, $m, $d0));
            }
        } else {
            $tage = $this->tageMonat($r, $j, $m0, $d0);   // 29.2. nur in Schaltjahren
        }
        return $this->sortiert($tage);
    }

    /** Wochentage im Bereich [$a, $b]; Ordnungszahl 0 = alle, 1 = erster, -1 = letzter ... */
    private function wochentageIn(int $a, int $b, array $byday): array
    {
        $tage = [];
        foreach ($byday as [$ord, $w]) {
            $treffer = [];
            for ($t = $a + $this->mod($w - $this->wochentag($a), 7); $t <= $b; $t += 7) {
                $treffer[] = $t;
            }
            if ($ord === 0) {
                $tage = array_merge($tage, $treffer);
            } else {
                $i = $ord > 0 ? $ord - 1 : count($treffer) + $ord;
                if ($i >= 0 && $i < count($treffer)) {
                    $tage[] = $treffer[$i];
                }
            }
        }
        return $this->sortiert($tage);
    }

    private function setPos(array $r, array $tage): array
    {
        if (!$r['BYSETPOS'] || !$tage) {
            return $tage;
        }
        $aus = [];
        $n = count($tage);
        foreach ($r['BYSETPOS'] as $p) {
            $i = $p > 0 ? $p - 1 : $n + $p;
            if ($i >= 0 && $i < $n) {
                $aus[] = $tage[$i];
            }
        }
        return $this->sortiert($aus);
    }

    private function sortiert(array $tage): array
    {
        $tage = array_values(array_unique($tage));
        sort($tage);
        return $tage;
    }

    // ------------------------------------------------------------------------------------------
    // Text
    // ------------------------------------------------------------------------------------------

    /** iCal-Escapes aufloesen: \\ \; \, \n \N */
    private function text(string $wert): string
    {
        return (string) preg_replace_callback('/\\\\(.)/s', function (array $m): string {
            return ($m[1] === 'n' || $m[1] === 'N') ? ' ' : $m[1];
        }, $wert);
    }

    /** Emoji und Steuerzeichen entfernen, Leerraum zusammenfassen, auf 47 Bytes (ganze Zeichen) kuerzen */
    private function bereinigen(string $s): string
    {
        $s = (string) preg_replace(
            '/[\x{1F000}-\x{1FAFF}\x{2600}-\x{27BF}\x{2300}-\x{23FF}\x{2B00}-\x{2BFF}\x{2190}-\x{21FF}'
            . '\x{FE00}-\x{FE0F}\x{200B}-\x{200F}\x{E0000}-\x{E007F}\x{20E3}\x{3030}\x{303D}\x{3297}\x{3299}]/u',
            '',
            $s
        );
        $s = (string) preg_replace('/[\x00-\x1F\x7F]+/', ' ', $s);
        $s = trim((string) preg_replace('/\s+/u', ' ', $s));
        if (strlen($s) > self::MAX_TEXT) {
            $s = rtrim($this->kuerzen($s, self::MAX_TEXT));
        }
        return $s;
    }

    /** UTF-8-Text auf hoechstens $bytes Bytes kuerzen, ohne ein Zeichen zu zerschneiden */
    private function kuerzen(string $s, int $bytes): string
    {
        if (function_exists('mb_strcut')) {
            return mb_strcut($s, 0, $bytes, 'UTF-8');
        }
        $aus = '';
        foreach (preg_split('//u', $s, -1, PREG_SPLIT_NO_EMPTY) ?: [] as $c) {
            if (strlen($aus) + strlen($c) > $bytes) {
                break;
            }
            $aus .= $c;
        }
        return $aus;
    }

    // ------------------------------------------------------------------------------------------
    // Kalender-Rechnung (Tagesnummer = Tage seit 1.1.1970, Wochentag 0 = Montag)
    // ------------------------------------------------------------------------------------------

    private function zone(string $name): DateTimeZone
    {
        $name = trim($name, " \t\"");
        if ($name === '') {
            $name = self::ZONE;
        }
        if (isset($this->zonen[$name])) {
            return $this->zonen[$name];
        }
        $kandidaten = [];
        if (isset(self::WINDOWS_ZONEN[$name])) {
            $kandidaten[] = self::WINDOWS_ZONEN[$name];
        }
        $kandidaten[] = $name;
        $pfad = explode('/', trim($name, '/'));    // z. B. "/freeassociation.sourceforge.net/Tzfile/Europe/Berlin"
        if (count($pfad) >= 2) {
            $kandidaten[] = implode('/', array_slice($pfad, -2));
            $kandidaten[] = trim($name, '/');
        }
        $zone = null;
        foreach ($kandidaten as $k) {
            try {
                $zone = new DateTimeZone($k);
                break;
            } catch (Throwable $e) {
                $zone = null;
            }
        }
        if ($zone === null) {
            $this->SendDebug('Parser', 'Unbekannte Zeitzone "' . $name . '", verwende ' . self::ZONE, 0);
            $zone = new DateTimeZone(self::ZONE);
        }
        $this->zonen[$name] = $zone;
        return $zone;
    }

    /** Unix-Zeit von Tag $tag, $sek Sekunden nach Mitternacht, in Zeitzone $tz (Sommerzeit beachtet) */
    private function lokalZeit(DateTimeZone $tz, int $tag, int $sek): int
    {
        [$j, $m, $d] = $this->datumAusTag($tag);
        $text = sprintf('%04d-%02d-%02d %02d:%02d:%02d', $j, $m, $d, intdiv($sek, 3600), intdiv($sek % 3600, 60), $sek % 60);
        return (new DateTimeImmutable($text, $tz))->getTimestamp();
    }

    /** Lokale Tagesnummer einer Unix-Zeit in Zeitzone $tz */
    private function tagVonZeit(int $ts, DateTimeZone $tz): int
    {
        $d = (new DateTimeImmutable('@' . $ts))->setTimezone($tz);
        return $this->tagNummer((int) $d->format('Y'), (int) $d->format('n'), (int) $d->format('j'));
    }

    private function tagNummer(int $j, int $m, int $d): int
    {
        $j -= $m <= 2 ? 1 : 0;
        $era = intdiv($j >= 0 ? $j : $j - 399, 400);
        $jde = $j - $era * 400;
        $mp = ($m + 9) % 12;
        $tdj = intdiv(153 * $mp + 2, 5) + $d - 1;
        $tde = $jde * 365 + intdiv($jde, 4) - intdiv($jde, 100) + $tdj;
        return $era * 146097 + $tde - 719468;
    }

    private function datumAusTag(int $z): array
    {
        $z += 719468;
        $era = intdiv($z >= 0 ? $z : $z - 146096, 146097);
        $tde = $z - $era * 146097;
        $jde = intdiv($tde - intdiv($tde, 1460) + intdiv($tde, 36524) - intdiv($tde, 146096), 365);
        $j = $jde + $era * 400;
        $tdj = $tde - (365 * $jde + intdiv($jde, 4) - intdiv($jde, 100));
        $mp = intdiv(5 * $tdj + 2, 153);
        $d = $tdj - intdiv(153 * $mp + 2, 5) + 1;
        $m = $mp < 10 ? $mp + 3 : $mp - 9;
        return [$j + ($m <= 2 ? 1 : 0), $m, $d];
    }

    private function wochentag(int $tag): int
    {
        return $this->mod($tag + 3, 7);
    }

    private function monatsLaenge(int $j, int $m): int
    {
        if ($m === 2) {
            return ($j % 4 === 0 && ($j % 100 !== 0 || $j % 400 === 0)) ? 29 : 28;
        }
        return in_array($m, [4, 6, 9, 11], true) ? 30 : 31;
    }

    private function mod(int $a, int $b): int
    {
        return (($a % $b) + $b) % $b;
    }
}
