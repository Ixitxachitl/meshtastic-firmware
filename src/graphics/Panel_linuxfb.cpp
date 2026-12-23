#include "configuration.h"
#if ARCH_PORTDUINO && defined(__linux__)
#include "Panel_linuxfb.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace lgfx
{
inline namespace v1
{

Panel_linuxfb::~Panel_linuxfb(void)
{
    if (_map)
        munmap(_map, _map_size);
    if (_fd >= 0)
        close(_fd);
}

bool Panel_linuxfb::init(bool use_reset)
{
    // The shadow comes first: callers draw even after a failed init, and it must be there to draw into.
    if (_lines.empty()) {
        const size_t stride = _cfg.panel_width * sizeof(uint16_t);
        _shadow.assign(stride * _cfg.panel_height, 0);
        _lines.resize(_cfg.panel_height);
        for (size_t y = 0; y < _lines.size(); ++y)
            _lines[y] = &_shadow[y * stride];
        _lines_buffer = _lines.data();
    }
    setColorDepth(rgb565_2Byte);

    const bool opened = _map || openDevice();
    return Panel_FrameBufferBase::init(use_reset) && opened;
}

bool Panel_linuxfb::openDevice()
{
    _fd = open(_device_path, O_RDWR | O_CLOEXEC);
    if (_fd < 0) {
        LOG_ERROR("Can't open %s: %s", _device_path, strerror(errno));
        return false;
    }
    if (ioctl(_fd, FBIOGET_VSCREENINFO, &_var) || ioctl(_fd, FBIOGET_FSCREENINFO, &_fix)) {
        LOG_ERROR("Can't query %s: %s", _device_path, strerror(errno));
        return false;
    }
    if (_var.bits_per_pixel != 16 && _var.bits_per_pixel != 32) {
        LOG_ERROR("%s is %u bpp, only 16 and 32 are supported", _device_path, _var.bits_per_pixel);
        return false;
    }
    const size_t visibleEnd = (size_t)(_var.yoffset + _var.yres) * _fix.line_length;
    if (_fix.smem_len < visibleEnd) {
        LOG_ERROR("%s reports less memory than its visible area", _device_path);
        return false;
    }
    void *map = mmap(nullptr, _fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, _fd, 0);
    if (map == MAP_FAILED) {
        LOG_ERROR("Can't map %s: %s", _device_path, strerror(errno));
        return false;
    }
    _map = static_cast<uint8_t *>(map);
    _map_size = _fix.smem_len;
    LOG_INFO("Framebuffer %s: %ux%u, %u bpp", _device_path, _var.xres, _var.yres, _var.bits_per_pixel);
    if (_var.xres != _cfg.panel_width || _var.yres != _cfg.panel_height)
        LOG_WARN("Display is configured as %ux%u, picture will be cropped or padded", _cfg.panel_width, _cfg.panel_height);
    return true;
}

color_depth_t Panel_linuxfb::setColorDepth(color_depth_t)
{
    // The shadow is always RGB565; flush() converts to whatever the device uses.
    return Panel_FrameBufferBase::setColorDepth(rgb565_2Byte);
}

void Panel_linuxfb::display(uint_fast16_t, uint_fast16_t, uint_fast16_t, uint_fast16_t)
{
    // Every write already marked what it touched, so the requested area adds nothing.
    flush();
}

void Panel_linuxfb::resetDirty()
{
    _range_mod.top = INT16_MAX;
    _range_mod.left = INT16_MAX;
    _range_mod.right = 0;
    _range_mod.bottom = 0;
}

void Panel_linuxfb::flush()
{
    if (!_map || _range_mod.empty())
        return;

    const int left = std::max<int>(0, _range_mod.left);
    const int top = std::max<int>(0, _range_mod.top);
    const int right = std::min<int>({(int)_range_mod.right, (int)_cfg.panel_width - 1, (int)_var.xres - 1});
    const int bottom = std::min<int>({(int)_range_mod.bottom, (int)_cfg.panel_height - 1, (int)_var.yres - 1});
    resetDirty();

    for (int y = top; y <= bottom; ++y) {
        // LovyanGFX keeps RGB565 big-endian; the framebuffer wants host order.
        const uint16_t *src = reinterpret_cast<const uint16_t *>(_lines[y]);
        uint8_t *row = _map + (size_t)(y + _var.yoffset) * _fix.line_length;
        if (_var.bits_per_pixel == 16) {
            uint16_t *dst = reinterpret_cast<uint16_t *>(row) + _var.xoffset;
            for (int x = left; x <= right; ++x)
                dst[x] = __builtin_bswap16(src[x]);
        } else {
            uint32_t *dst = reinterpret_cast<uint32_t *>(row) + _var.xoffset;
            for (int x = left; x <= right; ++x) {
                const uint16_t c = __builtin_bswap16(src[x]);
                const uint32_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
                dst[x] = ((r << 3 | r >> 2) << _var.red.offset) | ((g << 2 | g >> 4) << _var.green.offset) |
                         ((b << 3 | b >> 2) << _var.blue.offset);
            }
        }
    }
}

void Panel_linuxfb::setBrightness(uint8_t brightness)
{
    std::error_code error;
    const std::filesystem::directory_iterator device(_backlight_root, error);
    if (error || device == std::filesystem::directory_iterator())
        return; // no backlight to control, such as HDMI

    const std::filesystem::path dir = device->path();
    int level = 0;
    std::ifstream(dir / "brightness") >> level;
    if ((level > 0) == (brightness > 0))
        return;

    if (brightness == 0) {
        _backlight_level = level;
    } else if (_backlight_level == 0) { // it was already off when we started
        int maximum = 0;
        std::ifstream(dir / "max_brightness") >> maximum;
        _backlight_level = std::max(1, maximum * 3 / 4);
    }
    std::ofstream file(dir / "brightness");
    file << (brightness ? _backlight_level : 0) << std::endl;
    if (!file)
        LOG_ERROR("Can't set %s/brightness: %s", dir.c_str(), strerror(errno));
}

} // namespace v1
} // namespace lgfx
#endif
