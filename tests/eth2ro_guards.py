"""Check target-only source boundaries without building firmware."""
from pathlib import Path
import subprocess
import re


def preprocessed(name, eth):
    text = Path('src', name).read_text()
    text = re.sub(r'^\s*#\s*(include|pragma|error)\b[^\n]*', '', text, flags=re.M)
    opts = ['-DGARAGE_ETH2RO'] if eth else []
    return subprocess.check_output(['c++', '-E', '-P', *opts, '-x', 'c++', '-'], input=text, text=True)


for eth in (False, True):
    main = preprocessed('main.cpp', eth)
    client = preprocessed('evcc_client.cpp', eth)
    display = preprocessed('display.cpp', eth)
    for forbidden in ('ArduinoOTA.', 'updater::', '"/update"', "fetch('/update", 'WiFi.mode(', 'wm.autoConnect(',
                      'evcc::requestMode', 'evcc::requestPhases', 'evcc::requestVehicle'):
        assert (forbidden in main) == (not eth), forbidden
    for forbidden in ('http.POST(', 'http.sendRequest(', 'setPlan(uint8_t', 'evcc::requestMode', 'allowTouchDispatch(session)'):
        assert (forbidden in client) == (not eth), forbidden
    assert 'http.GET()' in client and '/api/state?jq=' in client
    assert 'guarded("/settings", handleSettings)' in main and 'web.authenticate(WEB_USER, password.c_str())' in main
    assert ('eth2ro::begin(' in main) == eth
    assert ('esp_lcd_new_rgb_panel(' in display) != eth
    assert ('eth2ro::panelBegin(' in display) == eth
