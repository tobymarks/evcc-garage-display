#ifdef GARAGE_ETH2RO
#include "eth2ro.h"

#include <ETH.h>
#include <Network.h>
#include <esp_ldo_regulator.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_idf_version.h>

#include "board.h"
#include "eth2ro_8904ant.h"

#if !CONFIG_IDF_TARGET_ESP32P4 || !CONFIG_ETH_USE_ESP32_EMAC || ESP_IDF_VERSION != ESP_IDF_VERSION_VAL(5, 5, 6)
#error Wrong SDK/target for the ETH-2RO test firmware
#endif

namespace eth2ro {
Link link;
static String dhcpName;

// ETH-2RO schematic and vendor Ethernet example: IP101GRI at address 1;
// 50 MHz from the PHY into GPIO50. GPIO28 belongs to CRS_DV, not touch reset.
static_assert(ETH_RMII_TX_EN == 49 && ETH_RMII_TX0 == 34 && ETH_RMII_TX1 == 35 &&
              ETH_RMII_RX0 == 29 && ETH_RMII_RX1_EN == 30 && ETH_RMII_CRS_DV == 28 && ETH_RMII_CLK == 50,
              "Unexpected ESP32-P4 RMII pinout");

void begin(const String& hostname) {
  dhcpName = hostname;
  Network.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
      case ARDUINO_EVENT_ETH_START: ETH.setHostname(dhcpName.c_str()); break;
      case ARDUINO_EVENT_ETH_CONNECTED: link.carrier(true); break;
      case ARDUINO_EVENT_ETH_DISCONNECTED:
      case ARDUINO_EVENT_ETH_STOP: link.carrier(false); break;
      case ARDUINO_EVENT_ETH_GOT_IP: link.address(info.got_ip.ip_info.ip.addr != 0); break;
      case ARDUINO_EVENT_ETH_LOST_IP: link.address(false); break;
      default: break;
    }
  });
  if (!ETH.begin(ETH_PHY_IP101, 1, 31, 52, 51, static_cast<eth_clock_mode_t>(EMAC_CLK_EXT_IN))) {
    log_e("ETH-2RO IP101 start failed");
  }
}

String settingsAddress() {
  if (!Link::ready(link.snapshot())) return String();
  return "http://" + ETH.localIP().toString() + ":8080/settings";
}

esp_lcd_panel_handle_t panelBegin() {
  static esp_ldo_channel_handle_t phySupply = nullptr;
  esp_ldo_channel_config_t power{};
  power.chan_id = 3;
  power.voltage_mv = 2500;
  ESP_ERROR_CHECK(esp_ldo_acquire_channel(&power, &phySupply));

  esp_lcd_dsi_bus_handle_t bus = nullptr;
  esp_lcd_dsi_bus_config_t dsi{};
  dsi.num_data_lanes = 2;
  dsi.lane_bit_rate_mbps = 480;
  ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&dsi, &bus));

  esp_lcd_panel_io_handle_t control = nullptr;
  esp_lcd_dbi_io_config_t dbi{};
  dbi.lcd_cmd_bits = dbi.lcd_param_bits = 8;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(bus, &dbi, &control));

  pinMode(PIN_LCD_RESET, OUTPUT);
  digitalWrite(PIN_LCD_RESET, LOW);
  delay(20);
  digitalWrite(PIN_LCD_RESET, HIGH);
  delay(120);

  const auto write = [control](uint8_t command, uint8_t value) {
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(control, command, &value, 1));
  };
  for (size_t i = 0; i < sizeof(profile8904ant); i += 2) write(profile8904ant[i], profile8904ant[i + 1]);
  write(0x3a, 0x55);  // RGB565 on the panel, matching DPI and LVGL
  ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(control, 0x11, nullptr, 0));
  delay(120);
  ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(control, 0x29, nullptr, 0));
  delay(20);

  esp_lcd_dpi_panel_config_t video{};
  video.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
  video.dpi_clock_freq_mhz = 240.0f / 7.0f;
  video.pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565;
  video.num_fbs = 1;
  video.video_timing.h_size = LCD_WIDTH;
  video.video_timing.v_size = LCD_HEIGHT;
  video.video_timing.hsync_pulse_width = 24;
  video.video_timing.hsync_back_porch = video.video_timing.hsync_front_porch = 30;
  video.video_timing.vsync_pulse_width = 2;
  video.video_timing.vsync_back_porch = 16;
  video.video_timing.vsync_front_porch = 12;
  esp_lcd_panel_handle_t panel = nullptr;
  ESP_ERROR_CHECK(esp_lcd_new_panel_dpi(bus, &video, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
  return panel;
}

esp_err_t framebuffer(esp_lcd_panel_handle_t panel, void** pixels) {
  return esp_lcd_dpi_panel_get_frame_buffer(panel, 1, pixels);
}
}  // namespace eth2ro
#endif
