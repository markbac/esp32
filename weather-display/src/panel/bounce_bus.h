/**
 * @file    bounce_bus.h
 * @brief   Screen bus that feeds the RGB panel through small buffers in internal RAM.
 *
 * @details LovyanGFX's own bus reads straight from PSRAM, which can't keep up
 *          above about 16 MHz: the picture slips and scrolls. Espressif's RGB
 *          driver copies a few lines ahead into internal RAM, so the refresh
 *          can be fast enough not to flicker. LovyanGFX still does the drawing.
 */
#pragma once

#include <LovyanGFX.hpp>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>

class BounceBus : public lgfx::Bus_RGB {
  esp_lcd_panel_handle_t panel_ = nullptr;
  uint8_t *fb_ = nullptr;
  volatile uint32_t refreshes_ = 0;

  static bool IRAM_ATTR onVsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *self) {
    auto *bus = static_cast<BounceBus *>(self);
    bus->refreshes_ = bus->refreshes_ + 1;
    return false;
  }

 public:
  bool init() override {
    if (panel_) return true;
    const config_t &c = config();
    esp_lcd_rgb_panel_config_t p = {};
    p.clk_src = LCD_CLK_SRC_DEFAULT;
    p.timings.pclk_hz = c.freq_write;
    p.timings.h_res = c.panel->width();
    p.timings.v_res = c.panel->height();
    p.timings.hsync_pulse_width = c.hsync_pulse_width;
    p.timings.hsync_back_porch = c.hsync_back_porch;
    p.timings.hsync_front_porch = c.hsync_front_porch;
    p.timings.vsync_pulse_width = c.vsync_pulse_width;
    p.timings.vsync_back_porch = c.vsync_back_porch;
    p.timings.vsync_front_porch = c.vsync_front_porch;
    p.timings.flags.hsync_idle_low = !c.hsync_polarity;
    p.timings.flags.vsync_idle_low = !c.vsync_polarity;
    p.timings.flags.de_idle_high = c.de_idle_high;
    p.timings.flags.pclk_active_neg = c.pclk_idle_high;  // LovyanGFX takes the clock edge from this field.
    p.data_width = 16;
    p.bits_per_pixel = 16;
    p.num_fbs = 1;
    p.bounce_buffer_size_px = p.timings.h_res * CP_BOUNCE_LINES;
    p.dma_burst_size = 64;
    p.hsync_gpio_num = c.pin_hsync;
    p.vsync_gpio_num = c.pin_vsync;
    p.de_gpio_num = c.pin_henable;
    p.pclk_gpio_num = c.pin_pclk;
    p.disp_gpio_num = -1;
    for (int i = 0; i < 16; ++i) p.data_gpio_nums[i ^ 8] = c.pin_data[i];  // LovyanGFX keeps pixels byte-swapped.
    p.flags.fb_in_psram = 1;
    esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
    callbacks.on_vsync = onVsync;
    void *fb = nullptr;
    if (esp_lcd_new_rgb_panel(&p, &panel_) != ESP_OK) return false;
    if (esp_lcd_rgb_panel_register_event_callbacks(panel_, &callbacks, this) != ESP_OK ||
        esp_lcd_rgb_panel_get_frame_buffer(panel_, 1, &fb) != ESP_OK || esp_lcd_panel_reset(panel_) != ESP_OK ||
        esp_lcd_panel_init(panel_) != ESP_OK) {
      return false;
    }
    fb_ = static_cast<uint8_t *>(fb);
    return true;
  }

  void release() override {}  ///< The screen stays on for as long as the panel runs.
  uint8_t *getDMABuffer(uint32_t) override { return fb_; }

  /** @brief Change the pixel clock from the next refresh on. */
  bool setPixelClock(uint32_t hz) { return panel_ && esp_lcd_rgb_panel_set_pclk(panel_, hz) == ESP_OK; }

  /** @brief Screen refreshes since start. */
  uint32_t refreshes() const { return refreshes_; }
};
