# E68: experimenteller USB-Test für Waveshare ETH-2RO

**Nicht für den Alltag, nicht für Guition und nicht für den Web-Installer.** Der CI-Build ist kein Gerätetest. Gedacht nur für `Waveshare ESP32-P4-86-Panel-ETH-2RO` mit **ESP32-P4 v1.3** (Chiprevision, nicht Platinenaufdruck), **32 MiB Flash**, und quadratischem **8904ANT / JD9365DA (720×720)** mit GT911. Die Vorgänger-Portierung [#102](https://github.com/tobymarks/evcc-garage-display/pull/102) berichtete v1.3; sie wurde für diesen Build nicht ausgeführt. Andere P4-Chiprevisionen, der ST7703-Bildschirm, PoE-/rahmenlose Modelle und die Variante ohne ETH-2RO-Basis sind nicht freigegeben. Wenn du Modell, Chiprevision oder Panel nicht anhand der Geräte-/Lieferdaten und USB-Ausgabe zuordnen kannst: **nicht flashen**. Die App startet ihre Peripherie nur auf Chiprevision v1.3; das ersetzt nicht die Prüfung vor dem Flashen.

## Vorher: Download prüfen und Rückweg vorbereiten

1. Das GitHub-Actions-Artefakt aus dem verlinkten Lauf herunterladen (GitHub-Anmeldung nötig, 14 Tage Aufbewahrung). ZIP entpacken, `sha256sum -c SHA256SUMS` ausführen und `PROVENANCE.json` mit Commit und Lauf abgleichen. `FLASH-ARGS.txt` enthält die Komponenten und Offsets aus demselben CI-Build. Nicht mit anderen Paketen mischen. Die Schritte unten benutzen Espressifs `esptool` v5 (CI: 5.6.0), eine Shell und ein USB-Datenkabel.
2. Nur ein separates Testgerät **ohne Last an den Relais** verwenden. USB am in der [Waveshare-Anleitung](https://www.waveshare.com/wiki/ESP32-P4-86-Panel-ETH-2RO) als **USB TO UART** bezeichneten USB-C-Port anschließen, nicht USB OTG oder den C6-Anschluss. Den seriellen Monitor schließen. Falls keine Verbindung zustande kommt: BOOT halten, RESET kurz drücken und loslassen, dann BOOT loslassen (oder BOOT beim Einschalten halten). Beispielport ersetzen:

   ```sh
   PORT=/dev/ttyUSB0
   esptool --chip esp32p4 --port "$PORT" flash-id
   esptool --chip esp32p4 --port "$PORT" get-security-info
   ```

   Ausgabe muss ESP32-P4 **v1.3** und **32 MB** Flash nennen. Nur fortfahren, wenn Secure Boot und Flash Encryption ausgeschaltet sind und esptool normalen ROM-Zugang meldet. Bei abweichendem Chip, gesperrtem Downloadmodus, unklarer Ausgabe oder Schutzfunktionen nicht fortfahren. Keine Sicherheitsfunktionen ändern und kein `--force`.
3. **Vor jedem Schreibbefehl:** kompletten Flash zweimal auslesen und vergleichen. `0x2000000` gilt ausschließlich nach Bestätigung der 32 MiB an diesem Gerät. Die Backups bleiben privat (können WLAN-Zugangsdaten und Passwörter enthalten):

   ```sh
   umask 077
   esptool --chip esp32p4 --port "$PORT" --baud 460800 read-flash 0x0 0x2000000 original-eth2ro.bin
   esptool --chip esp32p4 --port "$PORT" --baud 460800 read-flash 0x0 0x2000000 original-eth2ro-check.bin
   test "$(wc -c < original-eth2ro.bin)" -eq 33554432 &&
     cmp original-eth2ro.bin original-eth2ro-check.bin &&
     sha256sum original-eth2ro.bin > original-eth2ro.sha256
   ```

   Backup und Prüfsumme getrennt vom ZIP sicher aufbewahren. Nicht fortfahren, wenn Lesen/Vergleich scheitert oder der Rückweg über denselben Port nicht bereitsteht.

## Schreiben (erst nach erfolgreichem Backup)

Im entpackten, geprüften Paket unter Bash. Das Schreiben verwendet die einzelnen CI-Komponenten, **kein** zusammengefügtes Komplett-Image, kein `erase-flash`, kein OTA. Nicht in ein anderes Gerät schreiben. Je nach bisherigem Partitionslayout können lokale Einstellungen erhalten bleiben oder von der Testfirmware neu angelegt werden; das Voll-Backup ist der Rückweg.

```bash
read -r -a FLASH_ARGS < FLASH-ARGS.txt
esptool --chip esp32p4 --port "$PORT" --baud 460800 write-flash \
  --flash-mode keep --flash-freq keep --flash-size keep "${FLASH_ARGS[@]}"
```

Nach erfolgreicher Prüfung normal resetten bzw. Strom kurz aus/ein (BOOT nicht halten). Bei schwarzem Display keine andere Firmware auf Verdacht ausprobieren: seriellen Log am gleichen UART prüfen und, falls nötig, zurückspielen.

## Prüfen

- Kaltstart mit RJ45 an einem DHCP-Switch/Router, ohne WLAN-Einrichtung. Die DHCP-Lease im Router suchen; `http://<IP>:8080/settings` im selben LAN öffnen. Alternativ zeigt langes Drücken auf den Titel die IP (die vorhandene Touch-PIN-Regel gilt weiter). Für den Versuch ein vertrauenswürdiges Test-LAN verwenden, kein Portforwarding. Bei gesetztem Web-Passwort braucht `/settings` und `/diag` weiterhin Anmeldung als `admin`.
- In `/settings` die Adresse und den Port einer Test-evcc-Instanz eintragen, speichern und nach dem ggf. erforderlichen Neustart Daten, Helligkeit, Wischen und Touch prüfen. Änderungen in `/settings` betreffen das Display, nicht evcc. Keine Ladebefehle ausprobieren; evcc wird nur gelesen. Keine Relais anschließen oder testen. `/update` und `/wifiscan` sollen 404 liefern; es gibt keine Netz-Firmwareinstallation.
- `/diag` vor dem Kabelziehen notieren (Laufzeit, RJ45-Generation, erfolgreiche evcc-Abfrage). Kabel abziehen, Daten sollen verschwinden. Vor dem Wiederanstecken den Wert am Testserver ändern. Nach DHCP muss ohne Neustart ein neuer Wert erscheinen; `/diag` muss größere Laufzeit und eine neue Generation zeigen. Falls möglich auch kalt ohne Kabel starten und später anstecken. Nur Modell/Chiprevision, Firmwareversion und Beobachtung melden, keine IPs, Backups oder Zugangsdaten.

## Rückweg / Recovery

Bei nicht startender App ist der ROM-Bootloader unabhängig davon erreichbar: am selben **USB TO UART**-Port BOOT halten, RESET betätigen, BOOT loslassen. Wenn `flash-id` nicht wieder exakt denselben Chip meldet oder das Backup nicht mehr zuordnungsfähig ist: stoppen. Nur das zuvor gelesene Voll-Backup **dieses** Geräts zurückschreiben. Keine fremden Hersteller-Images, keine C6-/OTP-/eFuse-Operationen:

```sh
sha256sum -c original-eth2ro.sha256 &&
  esptool --chip esp32p4 --port "$PORT" --baud 460800 write-flash \
    --flash-mode keep --flash-freq keep --flash-size keep 0x0 original-eth2ro.bin
```

Anschließend normal booten und die vorherige Firmware prüfen. Das Paket behauptet weder einen erfolgreichen physischen Test noch eine automatische Rückkehr.

Hardwarequellen: [Waveshare-Wiki mit Haupt- und Basisplatinen-Schaltplan und Ethernet-Demo](https://www.waveshare.com/wiki/ESP32-P4-86-Panel-ETH-2RO), [Waveshare BSP 9be477d](https://github.com/waveshareteam/waveshare_boards/tree/9be477dc7edf81b4b61b0163470214da857ef481/boards/esp32_p4_wifi6_touch_lcd_4b) (8904ANT-Registerdaten unter Apache-2.0), [pioarduino 55.03.313](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.313). Kein Hersteller- oder PR-Treibercode im Testzweig übernommen.
