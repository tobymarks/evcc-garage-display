# Arduino-DNS-Backport (#131)

Der Backport übernimmt ausschließlich die Sperre beim Leeren des DNS-Caches aus [Espressif PR #13092](https://github.com/espressif/arduino-esp32/pull/13092). Die Änderung entspricht dem Produktionsstand im Merge-Commit [`0af9bb20de112dcb822f4f57f75c22cae16a4fc0`](https://github.com/espressif/arduino-esp32/blob/0af9bb20de112dcb822f4f57f75c22cae16a4fc0/libraries/Network/src/NetworkManager.cpp). Die Upstream-Tests sind nicht Bestandteil des Backports.

Wie im [bisherigen Firmware-Build](https://github.com/tobymarks/evcc-garage-display/actions/runs/49863772012) bleiben pioarduino `55.03.312`, Arduino `3.3.12` (Tag-Commit `94afccf35fb1e401facddbcf9e13bcf7c76a31d8`) und ESP-IDF `5.5.5` erhalten. `platformio.ini` verwendet den konkreten Release statt `stable`. Die veröffentlichten SHA-256-Werte der Release-Archive:

| Archiv | SHA-256 |
| --- | --- |
| [platform-espressif32.zip (55.03.312)](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.312) | `a87867b9c83cda963679da588cd2d02a73d4d5aea7cde099f7492495d3226f15` |
| [esp32-core-3.3.12.tar.xz](https://github.com/espressif/arduino-esp32/releases/tag/3.3.12) | `37defcf84b9ec35668db8f8a9370dc0f232af6d5b4b502f847554cc0fbe2afe4` |
| [esp32-core-3.3.12-libs.tar.xz](https://github.com/espressif/arduino-esp32/releases/tag/3.3.12) | `a62b21a0b633ba0277ca64802e873adf82de28e54925cbf2ad45d6f7c3379750` |

Der Build prüft die SHA-256 der installierten `NetworkManager.cpp` und des korrigierten Ergebnisses. Die korrigierte Datei liegt nur im jeweiligen `.pio/build`-Verzeichnis. Das installierte Arduino-Paket bleibt unverändert. Die C++-Änderung stammt von Espressif (Copyright 2023 Espressif Systems (Shanghai) CO LTD); für diese Datei gilt gemäß SPDX-Header die [Apache License 2.0](../licenses/Apache-2.0.txt). Beim Wechsel auf einen Arduino-Stand mit der Korrektur den Hook und seinen Eintrag in der Firmware-Versionierung zusammen entfernen.

## Netzwerktest (noch offen)

Auf einem freigegebenen Testgerät in einem separaten WLAN ohne produktive evcc-Instanz: normal starten, einen bekannten Test-Host per DNS auflösen und die Uhr synchronisieren lassen. WLAN regulär kurz trennen und wieder verbinden, dann Auflösung und Uhr prüfen. Erst nach erfolgter Zeitsynchronisation über den vorgesehenen Test-OTA-Kanal nach einem Update suchen, das Testupdate installieren und Version, bestätigten Bootslot, Erreichbarkeit und normale Laufzeit danach prüfen. Abschließend den Ausgangsstand wiederherstellen. Der CI-Build ersetzt diesen Gerätetest nicht.
