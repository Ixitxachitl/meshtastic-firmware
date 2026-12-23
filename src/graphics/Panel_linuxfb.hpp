#pragma once

// LovyanGFX's own Panel_fb is compiled out of Arduino-framework builds, so BaseUI carries its own.
#if ARCH_PORTDUINO && defined(__linux__)
#include <LovyanGFX.hpp>
#include <lgfx/v1/panel/Panel_FrameBufferBase.hpp>
#include <linux/fb.h>
#include <vector>

namespace lgfx
{
inline namespace v1
{

/// Draws into an RGB565 shadow buffer and copies what changed to a Linux framebuffer device (16 or 32 bpp).
struct Panel_linuxfb : public Panel_FrameBufferBase {
  public:
    explicit Panel_linuxfb(const char *devicePath = "/dev/fb0") : _device_path(devicePath) {}
    virtual ~Panel_linuxfb(void);

    bool init(bool use_reset) override;
    color_depth_t setColorDepth(color_depth_t depth) override;
    void endTransaction(void) override { flush(); }
    void display(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h) override;

  private:
    bool openDevice();
    void flush();
    void resetDirty();

    const char *_device_path;
    int _fd = -1;
    uint8_t *_map = nullptr;
    size_t _map_size = 0;
    fb_var_screeninfo _var = {};
    fb_fix_screeninfo _fix = {};
    std::vector<uint8_t> _shadow;
    std::vector<uint8_t *> _lines;
};

} // namespace v1
} // namespace lgfx
#endif
