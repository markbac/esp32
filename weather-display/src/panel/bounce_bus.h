/**
 * @file    bounce_bus.h
 * @brief   Screen bus that feeds the RGB panel through small buffers in internal RAM.
 *
 * @details LovyanGFX's own bus reads straight from PSRAM, which can't keep up
 *          above about 16 MHz: the picture slips and scrolls. Espressif's RGB
 *          driver copies a few lines ahead into internal RAM, so the refresh
 *          can be fast enough not to flicker. LovyanGFX still does the drawing.
 *
 *          Measured on the panel, late refills a minute (each a wrong strip for
 *          one refresh): 24 MHz thousands, 20 MHz 100, 18 MHz 46, 16 MHz 2.
 *          They come in bursts while Wi-Fi is busy. See lateRefills in
 *          /api/panel.json before raising the clock.
 */
#pragma once

#include <LovyanGFX.hpp>
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp32s3/rom/cache.h>
#include <lgfx/v1/platforms/esp32s3/Bus_RGB.hpp>

class BounceBus : public lgfx::Bus_RGB {
  esp_lcd_panel_handle_t panel_ = nullptr;
  uint8_t *fb_ = nullptr;
  volatile uint32_t refreshes_ = 0, late_ = 0, worst_ = 0;
  uint32_t allowed_ = 1;  ///< CPU cycles one buffer lasts on the screen.
  int size_ = 0;  ///< Bytes in a picture.
  volatile uint32_t copy_ = 0;
  volatile bool stopping_ = false;
  uint32_t due_ = 0;      ///< When the last buffer should have run out.
  static constexpr int LINES = 20;  ///< Per buffer; there are two.

  void setAllowed(uint32_t hz) {
    const config_t &c = config();
    const uint32_t line = c.panel->width() + c.hsync_pulse_width + c.hsync_back_porch + c.hsync_front_porch;
    allowed_ = static_cast<uint64_t>(line) * LINES * ESP.getCpuFreqMHz() * 1000000ULL / hz;
  }

  /** @brief Refill the buffer that has just been shown. It must be done before the other one runs out. */
  static bool onEmpty(esp_lcd_panel_handle_t, void *to, int pos, int len, void *self) {
    auto *bus = static_cast<BounceBus *>(self);
    if (bus->stopping_) return false;
    const uint32_t start = esp_cpu_get_cycle_count();
    memcpy(to, bus->fb_ + pos * 2, len);
    const uint32_t end = esp_cpu_get_cycle_count();
    // Fetch the next lines into the cache meanwhile, so the next copy doesn't wait for PSRAM.
    int next = pos * 2 + len;
    if (next >= bus->size_) next = 0;
    Cache_Start_DCache_Preload(reinterpret_cast<uint32_t>(bus->fb_) + next, len, 0);
    bus->copy_ = end - start;
    // Buffers run out at a steady pace, except around the start of a frame: begin again there.
    bus->due_ += bus->allowed_;
    if (pos < 4 * len / 2 || static_cast<int32_t>(start - bus->due_) < 0) bus->due_ = start;
    if (pos >= 4 * len / 2) {
      const uint32_t used = end - bus->due_;
      if (used > bus->worst_) bus->worst_ = used;
      if (used > bus->allowed_) bus->late_ = bus->late_ + 1;
    }
    return false;
  }

  static bool onVsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *self) {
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
    p.num_fbs = 0;
    p.bounce_buffer_size_px = p.timings.h_res * LINES;
    p.dma_burst_size = 64;
    p.hsync_gpio_num = c.pin_hsync;
    p.vsync_gpio_num = c.pin_vsync;
    p.de_gpio_num = c.pin_henable;
    p.pclk_gpio_num = c.pin_pclk;
    p.disp_gpio_num = -1;
    for (int i = 0; i < 16; ++i) p.data_gpio_nums[i ^ 8] = c.pin_data[i];  // LovyanGFX keeps pixels byte-swapped.
    p.flags.no_fb = 1;  // The picture is ours, so the refills can be timed.
    esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
    callbacks.on_vsync = onVsync;
    callbacks.on_bounce_empty = onEmpty;
    setAllowed(c.freq_write);
    size_ = p.timings.h_res * p.timings.v_res * 2;
    fb_ = static_cast<uint8_t *>(heap_caps_aligned_calloc(64, p.timings.h_res * p.timings.v_res, 2, MALLOC_CAP_SPIRAM));
    if (!fb_) return false;
    if (esp_lcd_new_rgb_panel(&p, &panel_) != ESP_OK) return false;
    if (esp_lcd_rgb_panel_register_event_callbacks(panel_, &callbacks, this) != ESP_OK ||
        esp_lcd_panel_reset(panel_) != ESP_OK ||
        esp_lcd_panel_init(panel_) != ESP_OK) {
      return false;
    }
    return true;
  }

  void release() override {}  ///< The screen stays on for as long as the panel runs.
  uint8_t *getDMABuffer(uint32_t) override { return fb_; }

  /**
   * @brief Stop feeding the screen, for good. Call before a restart.
   * @details Otherwise the chip hangs while it switches the cache off, until a watchdog resets it. That looks like a
   *          crash, and ESP Fleet's trial then undoes the update that was just installed.
   */
  void stop() {
    if (!panel_ || stopping_) return;
    stopping_ = true;
    delay(3);  // Longer than one buffer lasts, so a copy that had begun is over.
    for (int i = 0; i < 20 && !Cache_DCache_Preload_Done(); ++i) delay(1);
    esp_lcd_panel_del(panel_);
    panel_ = nullptr;
  }

  /** @brief Change the pixel clock from the next refresh on. */
  bool setPixelClock(uint32_t hz) {
    if (!panel_ || esp_lcd_rgb_panel_set_pclk(panel_, hz) != ESP_OK) return false;
    setAllowed(hz);
    return true;
  }

  /** @brief Late refills since the last call, and the slowest as a percentage of the time allowed. */
  uint32_t lateRefills(uint32_t &worstPercent) {
    worstPercent = static_cast<uint64_t>(worst_) * 100 / allowed_;
    const uint32_t n = late_;
    late_ = 0;
    worst_ = 0;
    return n;
  }

  /** @brief Share of the time allowed that the last copy took, in percent. */
  uint32_t copyPercent() const { return static_cast<uint64_t>(copy_) * 100 / allowed_; }

  /** @brief Screen refreshes since start. */
  uint32_t refreshes() const { return refreshes_; }
};
