#pragma once

#ifdef GARAGE_ETH2RO
#include <Arduino.h>
#include <esp_lcd_panel_ops.h>
#include "eth2ro_link.h"

namespace eth2ro {
extern Link link;
void begin(const String& hostname);
String settingsAddress();
esp_lcd_panel_handle_t panelBegin();
esp_err_t framebuffer(esp_lcd_panel_handle_t panel, void** pixels);
}
#endif
