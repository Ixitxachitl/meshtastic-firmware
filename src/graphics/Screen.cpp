/*
BaseUI

Developed and Maintained By:
- Ronald Garcia (HarukiToreda) - Lead development and implementation.
- JasonP (Xaositek)  - Screen layout and icon design, UI improvements and testing.
- TonyG (Tropho) - Project management, structural planning, and testing

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.

*/
#include "Screen.h"
#include "NodeDB.h"
#include "PowerFSM.h"
#include "PowerMon.h"
#include "ScreenMirror.h"
#include "Throttle.h"
#include "UptimeClock.h"
#include "configuration.h"
#include "meshUtils.h"
#if HAS_SCREEN
#include "EInkParallelDisplay.h"
#include <OLEDDisplay.h>
#if defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD)
// Provided by each niche-enabled variant's nicheGraphics.h (defined once, in the main.cpp TU).
extern NicheGraphics::BaseUIEInkDisplay *setupNicheGraphicsBaseUI();
#endif
#if defined(USE_HUB75)
#include "graphics/HUB75Display.h" // ESP32 HUB75 (I2S-DMA)
#endif
#if defined(HAS_HUB75_NATIVE)
#include "HUB75Native.h" // native/Portduino HUB75 (rpi-rgb-led-matrix), from variants/native/portduino
#endif

#include "DisplayFormatters.h"
#include "TimeFormatters.h"
#include "draw/ClockRenderer.h"
#include "draw/DebugRenderer.h"
#include "draw/MapNavigation.h"
#include "draw/MapRenderer.h"
#include "draw/MenuHandler.h"
#include "draw/MessageRenderer.h"
#include "draw/NodeListRenderer.h"
#include "draw/NotificationRenderer.h"
#include "draw/PowerBankPage.h"
#include "draw/UIRenderer.h"
#include "graphics/TFTColorRegions.h"
#if BASEUI_NATIVE_RGB565
#include "graphics/TFTDisplay.h"
#endif
#include "modules/CannedMessageModule.h"
#if HAS_TELEMETRY && HAS_SENSOR && !MESHTASTIC_EXCLUDE_ENVIRONMENTAL_SENSOR
#include "modules/Telemetry/EnvironmentTelemetry.h"
#endif
#include "security/LockdownDisplay.h"

#if !MESHTASTIC_EXCLUDE_GPS
#include "GPS.h"
#include "buzz.h"
#endif
#include "FSCommon.h"
#include "MeshService.h"
#include "MessageStore.h"
#include "RadioLibInterface.h"
#include "SPILock.h"
#include "error.h"
#include "gps/GeoCoord.h"
#include "gps/RTC.h"
#include "graphics/Backlight.h"
#include "graphics/ScreenFonts.h"
#include "graphics/SharedUIDisplay.h"
#include "graphics/TFTPalette.h"
#include "graphics/emotes.h"
#include "graphics/images.h"
#include "input/TouchHaptics.h"
#include "input/TouchScreenImpl1.h"
#include "main.h"
#include "mesh-pb-constants.h"
#include "mesh/Channels.h"
#include "mesh/Default.h"
#include "mesh/generated/meshtastic/deviceonly.pb.h"
#include "modules/ExternalNotificationModule.h"
#if BASEUI_HAS_GAMES
#include "modules/games/GamesModule.h"
#endif
#include "modules/WaypointModule.h"
#include "sleep.h"
#include "target_specific.h"
extern MessageStore messageStore;

#if HAS_WIFI && !defined(ARCH_PORTDUINO)
#include "mesh/wifi/WiFiAPClient.h"
#endif

#ifdef ARCH_ESP32
#endif

#if ARCH_PORTDUINO
#include "graphics/VirtualDisplay.h"
#include "modules/StoreForwardModule.h"
#include "platform/portduino/PortduinoGlue.h"
#endif

// KB backlight control
#include "input/cardKbI2cImpl.h"

using namespace meshtastic; /** @todo remove */

namespace graphics
{

// This means the *visible* area (sh1106 can address 132, but shows 128 for example)
#define IDLE_FRAMERATE 1 // in fps
#ifndef COMPASS_ACTIVE_FRAMERATE
#define COMPASS_ACTIVE_FRAMERATE 20 // while a compass frame is shown; variants may raise it
#endif
#ifndef MAP_LIVE_FRAMERATE
#define MAP_LIVE_FRAMERATE 15 // the map while navigating with Follow Me on; a 3D frame is paced by its own cost below this
#endif

// DEBUG
#if BASEUI_HAS_GAMES
#define NUM_EXTRA_FRAMES 4 // text message, debug frame, and the always-present games frame
#else
#define NUM_EXTRA_FRAMES 3 // text message and debug frame
#endif
// if defined a pixel will blink to show redraws
// #define SHOW_REDRAWS
#define ASCII_BELL '\x07'
// A text message frame + debug frame + all the node infos
FrameCallback *normalFrames;
static uint32_t targetFramerate = IDLE_FRAMERATE;

#if BASEUI_LOCKSCREEN
// lock_icon: 16x16, 158 of 256 pixels opaque
#define lock_icon_width 16
#define lock_icon_height 16
#if BASEUI_NATIVE_RGB565
static const uint16_t lock_icon_rgb565[] PROGMEM = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
    0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000,
    0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000,
    0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF,
    0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF,
    0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF,
    0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000,
};
static const uint8_t lock_icon_mask[] PROGMEM = {
    0xC0, 0x03, 0xE0, 0x07, 0xF0, 0x0F, 0x38, 0x1C, 0x38, 0x1C, 0xF8, 0x1F, 0xFC, 0x3F, 0xFC, 0x3F,
    0xFC, 0x3F, 0xFC, 0x3F, 0xFC, 0x3F, 0xFC, 0x3F, 0xFC, 0x3F, 0xFC, 0x3F, 0xFC, 0x3F, 0xF8, 0x1F,
};
#else
static const uint8_t lock_icon_xbm[] PROGMEM = {
    0x00, 0x00, 0xC0, 0x03, 0x20, 0x04, 0x10, 0x08, 0x10, 0x08, 0x10, 0x08, 0xF8, 0x1F, 0x78, 0x1E,
    0x38, 0x1C, 0x38, 0x1C, 0x38, 0x1C, 0x78, 0x1E, 0x78, 0x1E, 0x78, 0x1E, 0xF8, 0x1F, 0x00, 0x00,
};
#endif

// The lock icon, centred in the header's empty title slot so it sits directly over the clock.
static void drawLockIcon(OLEDDisplay *display, int16_t x)
{
    const int16_t left = x + (display->getWidth() - lock_icon_width) / 2;
    const int16_t top = 1 + BASEUI_HEADER_MARGIN + (FONT_HEIGHT_SMALL - lock_icon_height) / 2;
#if BASEUI_NATIVE_RGB565
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    const int16_t maskRowBytes = (lock_icon_width + 7) / 8;
    for (int16_t row = 0; row < lock_icon_height; ++row) {
        for (int16_t col = 0; col < lock_icon_width; ++col) {
            if (!(pgm_read_byte(lock_icon_mask + row * maskRowBytes + (col >> 3)) & (1U << (col & 7))))
                continue;
            const uint16_t color = pgm_read_word(lock_icon_rgb565 + row * lock_icon_width + col);
            panel->drawRGB565(left + col, top + row, 1, 1, &color);
        }
    }
#else
    display->setColor(WHITE);
    display->drawXbm(left, top, lock_icon_width, lock_icon_height, lock_icon_xbm);
#endif
}

// Two dots under the clock: the first fills on the tap, the second on the hold that follows it.
static void drawUnlockDots(OLEDDisplay *display, int16_t x, uint8_t step)
{
    const int16_t r = std::max<int16_t>(3, FONT_HEIGHT_SMALL / 4);
    const int16_t cy = graphics::ClockRenderer::belowClockRowY();
    const int16_t cx = x + display->getWidth() / 2;
    display->setColor(WHITE);
    for (int i = 0; i < 2; ++i) {
        const int16_t dx = cx + (i == 0 ? -2 * r : 2 * r);
        if (step > i)
            display->fillCircle(dx, cy, r);
        else
            display->drawCircle(dx, cy, r);
    }
}

// The wake lockscreen is the clock frame exactly as configured, drawn over the solid canvas
// armLockscreen() switches on and with the nav bar overlay taken away, plus the lock and the unlock progress.
static void drawLockscreenFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    if (uiconfig.is_clockface_analog)
        graphics::ClockRenderer::drawAnalogClockFrame(display, state, x, y);
    else
        graphics::ClockRenderer::drawDigitalClockFrame(display, state, x, y);
    drawLockIcon(display, x);
    drawUnlockDots(display, x, screen ? screen->getLockUnlockStep() : 0);
}
#endif

#if GRAPHICS_TFT_COLORING_ENABLED
static inline void prepareFrameColorRegions()
{
#if GRAPHICS_TFT_COLORING_ENABLED
    resetTFTColorRegions(screen->getWidth(), screen->getHeight());
#endif
}
#endif

#ifdef MESHTASTIC_LOCKDOWN
// Static lock screen drawn in place of normal frames when
// meshtastic_security::shouldRedactDisplay() returns true. Renders centered
// "LOCKED" plus battery so the operator can see the device is alive and
// charged without leaking any node/channel/message/position content.
// Draw the LOCKED frame into the host-side framebuffer. Does NOT commit
// to the panel - the caller is responsible for calling display->display()
// once it has composited any overlays on top. Committing here would cause
// visible flicker between "just LOCKED" and "LOCKED + banner overlay" when
// the pairing-PIN special-case in updateUiFrame paints the overlay after
// this returns.
static void drawLockdownLockScreenIntoBuffer(OLEDDisplay *display)
{
    display->clear();

    const int w = display->getWidth();
    const int h = display->getHeight();

    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->setFont(FONT_LARGE);
    display->drawString(w / 2, h / 2 - FONT_HEIGHT_LARGE, "LOCKED");

    display->setFont(FONT_SMALL);
    char status[32] = "Connect to unlock";
    if (powerStatus && powerStatus->getHasBattery()) {
        int pct = powerStatus->getBatteryChargePercent();
        snprintf(status, sizeof(status), "Battery %d%%", pct);
    }
    display->drawString(w / 2, h / 2 + 2, status);
}

// Convenience wrapper for callers that want the LOCKED frame committed
// to the panel immediately and have no overlay to compose on top.
static void drawLockdownLockScreen(OLEDDisplay *display)
{
    drawLockdownLockScreenIntoBuffer(display);
    display->display();
}
#endif

// Timed arrow-key slide, applied around each redraw; defined with the nav transition settings.
static void navSlideBeforeUpdate(OLEDDisplayUi *ui);
static void navSlideAfterUpdate(OLEDDisplayUi *ui);
// Menu backdrop (BASEUI_MENU_BACKDROP), applied inside the slide's bracket.
static void menuBackdropBeforeUpdate(OLEDDisplayUi *ui);
static void menuBackdropAfterUpdate();

// Hands ScreenMirror the committed framebuffer; a no-op unless a client is armed.
static inline void screenMirrorCapture()
{
#if HAS_SCREEN_MIRROR
    if (screen)
        screenMirror.onRendered(screen->getDisplayDevice());
#endif
}

static inline void updateUiFrame(OLEDDisplayUi *ui)
{
#ifdef MESHTASTIC_LOCKDOWN
    if (meshtastic_security::shouldRedactDisplay() && screen != nullptr) {
        OLEDDisplay *display = screen->getDisplayDevice();
        // Paint LOCKED into the framebuffer WITHOUT committing. We commit
        // exactly once at the bottom - after any overlay has been composed
        // on top - so the panel never visibly transitions from "just LOCKED"
        // to "LOCKED + overlay" mid-frame. Committing twice per cycle was
        // the source of the H13 flicker.
        drawLockdownLockScreenIntoBuffer(display);
        // Special-case the BLE pairing PIN banner. The PIN is needed to
        // complete first-pair against a locked device, but the lockdown
        // short-circuit would otherwise hide the PIN entirely. The PIN is
        // a per-attempt ephemeral pair-handshake artifact, not operator
        // content, so compositing it over the LOCKED frame is safe.
        //
        // Calling ui->update() here would be wrong: it redraws the current
        // carousel frame (the dashboard) into the framebuffer before the
        // overlay paints, leaving operator content visible underneath the
        // banner. Instead we invoke the banner overlay callback directly,
        // which paints only the banner box on top of the LOCKED pixels we
        // already have in the framebuffer.
        if (NotificationRenderer::current_notification_type == notificationTypeEnum::pairing_pin) {
            NotificationRenderer::drawBannercallback(display, ui->getUiState());
        }
        display->display();
        screenMirrorCapture(); // the locked frame, matching the panel's redaction
        return;
    }
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
    prepareFrameColorRegions();
#endif
    navSlideBeforeUpdate(ui);
    menuBackdropBeforeUpdate(ui);
    ui->update();
    menuBackdropAfterUpdate();
    navSlideAfterUpdate(ui);
    screenMirrorCapture();
}
// Global variables for alert banner - explicitly define with extern "C" linkage to prevent optimization

uint32_t logo_timeout = 5000; // 4 seconds for EACH logo

// Threshold values for the GPS lock accuracy bar display
uint32_t dopThresholds[5] = {2000, 1000, 500, 200, 100};

// At some point, we're going to ask all of the modules if they would like to display a screen frame
// we'll need to hold onto pointers for the modules that can draw a frame.
std::vector<MeshModule *> moduleFrames;

#if HAS_GPS
// GeoCoord object for the screen
GeoCoord geoCoord;
#endif

#ifdef SHOW_REDRAWS
static bool heartbeat = false;
#endif

#include "graphics/ScreenFonts.h"
#include <Throttle.h>
#include <cmath>

// Usage: int stringWidth = formatDateTime(datetimeStr, sizeof(datetimeStr), rtc_sec, display);
// End Functions to write date/time to the screen

extern bool hasUnreadMessage;

static inline float wrapHeading360(float heading)
{
    if (heading < 0.0f) {
        heading += 360.0f;
    } else if (heading >= 360.0f) {
        heading -= 360.0f;
    }
    return heading;
}

static inline float wrapDelta180(float delta)
{
    if (delta > 180.0f) {
        delta -= 360.0f;
    } else if (delta < -180.0f) {
        delta += 360.0f;
    }
    return delta;
}

void Screen::setHeading(float heading)
{
    const float wrappedHeading = wrapHeading360(heading);

    if (!hasCompass) {
        hasCompass = true;
        compassHeading = wrappedHeading;
        return;
    }

    // Interpolate using shortest-path angular delta to avoid jumps around 0/360.
    float delta = wrapDelta180(wrappedHeading - compassHeading);

    // Adaptive filtering:
    // - Strong damping for tiny deltas (jitter)
    // - Faster response for larger turns
    const float absDelta = (delta >= 0.0f) ? delta : -delta;
    if (absDelta >= 1.0f) {
        float alpha = 0.35f;
        if (absDelta > 25.0f) {
            alpha = 0.85f;
        } else if (absDelta > 10.0f) {
            alpha = 0.65f;
        }

        float step = delta * alpha;
        const float maxStep = 12.0f;
        if (step > maxStep) {
            step = maxStep;
        } else if (step < -maxStep) {
            step = -maxStep;
        }

        compassHeading = wrapHeading360(compassHeading + step);
    }
}

// ==============================
// Overlay Alert Banner Renderer
// ==============================
// Displays a temporary centered banner message (e.g., warning, status, etc.)
// The banner appears in the center of the screen and disappears after the specified duration

void Screen::showSimpleBanner(const char *message, uint32_t durationMs)
{
    BannerOverlayOptions options;
    options.message = message;
    options.durationMs = durationMs;
    options.notificationType = notificationTypeEnum::text_banner;
    showOverlayBanner(options);
}

// Called to trigger a banner with custom message and duration
void Screen::showOverlayBanner(const BannerOverlayOptions &banner_overlay_options)
{
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Skip full refresh for all overlay menus
#endif
    // Store the message and set the expiration timestamp
    strncpy(NotificationRenderer::alertBannerMessage, banner_overlay_options.message, 255);
    NotificationRenderer::parseBannerMessageWithFonts(NotificationRenderer::alertBannerMessage);
    NotificationRenderer::alertBannerMessage[255] = '\0'; // Ensure null termination
    NotificationRenderer::alertBannerUntil =
        (banner_overlay_options.durationMs == 0) ? 0 : Time::timerEndsAtMillis(banner_overlay_options.durationMs);
    NotificationRenderer::optionsArrayPtr = banner_overlay_options.optionsArrayPtr;
    NotificationRenderer::optionsEnumPtr = banner_overlay_options.optionsEnumPtr;
    NotificationRenderer::alertBannerOptions = banner_overlay_options.optionsCount;
    NotificationRenderer::alertBannerCallback = banner_overlay_options.bannerCallback;
    NotificationRenderer::curSelected = banner_overlay_options.InitialSelected;
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::current_notification_type = banner_overlay_options.notificationType;
    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

// Called to trigger a banner with custom message and duration
void Screen::showNodePicker(const char *message, uint32_t durationMs, std::function<void(uint32_t)> bannerCallback)
{
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Skip full refresh for all overlay menus
#endif
    nodeDB->pause_sort(true);
    // Store the message and set the expiration timestamp
    strncpy(NotificationRenderer::alertBannerMessage, message, 255);
    NotificationRenderer::alertBannerMessage[255] = '\0'; // Ensure null termination
    NotificationRenderer::alertBannerUntil = (durationMs == 0) ? 0 : Time::timerEndsAtMillis(durationMs);
    NotificationRenderer::alertBannerCallback = bannerCallback;
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::curSelected = 0;
    NotificationRenderer::current_notification_type = notificationTypeEnum::node_picker;

    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

// Called to trigger a banner with custom message and duration
void Screen::showNumberPicker(const char *message, uint32_t durationMs, uint8_t digits, bool useBase16,
                              std::function<void(uint32_t)> bannerCallback)
{
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Skip full refresh for all overlay menus
#endif
    // Store the message and set the expiration timestamp
    strncpy(NotificationRenderer::alertBannerMessage, message, 255);
    NotificationRenderer::alertBannerMessage[255] = '\0'; // Ensure null termination
    NotificationRenderer::alertBannerUntil = (durationMs == 0) ? 0 : Time::timerEndsAtMillis(durationMs);
    NotificationRenderer::alertBannerCallback = bannerCallback;
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::curSelected = 0;
    if (useBase16)
        NotificationRenderer::current_notification_type = notificationTypeEnum::hex_picker;
    else
        NotificationRenderer::current_notification_type = notificationTypeEnum::number_picker;
    NotificationRenderer::numDigits = digits;
    NotificationRenderer::currentNumber = 0;

    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

// Called to trigger an arcade-style initials picker (see showNumberPicker for the sibling flow).
void Screen::showAlphanumericPicker(const char *message, const char *initialText, uint32_t durationMs, uint8_t length,
                                    std::function<void(const std::string &)> bannerCallback)
{
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Skip full refresh for all overlay menus
#endif
    if (length >= sizeof(NotificationRenderer::alphanumericValue))
        length = sizeof(NotificationRenderer::alphanumericValue) - 1;

    strncpy(NotificationRenderer::alertBannerMessage, message, 255);
    NotificationRenderer::alertBannerMessage[255] = '\0'; // Ensure null termination
    NotificationRenderer::alertBannerUntil = (durationMs == 0) ? 0 : Time::timerEndsAtMillis(durationMs);
    NotificationRenderer::textInputCallback = bannerCallback;
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::curSelected = 0;
    NotificationRenderer::current_notification_type = notificationTypeEnum::alphanumeric_picker;
    NotificationRenderer::numDigits = length;

    // Seed each position from initialText (uppercased & filtered to A-Z/0-9), defaulting to 'A'.
    const size_t seedLen = initialText ? strnlen(initialText, length) : 0;
    for (uint8_t i = 0; i < length; i++) {
        char c = (i < seedLen) ? initialText[i] : 'A';
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            c = 'A';
        NotificationRenderer::alphanumericValue[i] = c;
    }
    NotificationRenderer::alphanumericValue[length] = '\0';

    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

void Screen::showTextPrompt(const char *title, const char *initialText, uint8_t maxLength,
                            std::function<void(const std::string &)> callback, std::function<void()> onCancel,
                            std::function<void(const std::string &)> onChange, std::function<void(int)> onPickSuggestion)
{
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST);
#endif
    strncpy(NotificationRenderer::alertBannerMessage, (title && title[0]) ? title : "Enter text", 255);
    NotificationRenderer::alertBannerMessage[255] = '\0';
    NotificationRenderer::alertBannerUntil = Time::timerEndsAtMillis(300000); // idle for five minutes: gone
    NotificationRenderer::textInputCallback = callback;
    NotificationRenderer::textPromptCancelCallback = onCancel;
    NotificationRenderer::textPromptChangedCallback = onChange;
    NotificationRenderer::textPromptPickCallback = onPickSuggestion;
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::current_notification_type = notificationTypeEnum::text_prompt;
    NotificationRenderer::startTextPrompt(initialText, maxLength);

    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

void Screen::showTextInput(const char *header, const char *initialText, uint32_t durationMs,
                           std::function<void(const std::string &)> textCallback)
{
    LOG_INFO("showTextInput header='%s', durationMs=%d", header ? header : "NULL", durationMs);
#ifdef USE_EINK
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Show the keyboard at once, like the overlay menus
#endif

    // Start OnScreenKeyboardModule session (non-touch variant)
    OnScreenKeyboardModule::instance().start(header, initialText, durationMs, textCallback);
    NotificationRenderer::textInputCallback = textCallback;

    // Store the message and set the expiration timestamp (use same pattern as other notifications)
    strncpy(NotificationRenderer::alertBannerMessage, header ? header : "Text Input", 255);
    NotificationRenderer::alertBannerMessage[255] = '\0';
    NotificationRenderer::alertBannerUntil = (durationMs == 0) ? 0 : Time::timerEndsAtMillis(durationMs);
    NotificationRenderer::pauseBanner = false;
    NotificationRenderer::current_notification_type = notificationTypeEnum::text_input;

    // Set the overlay using the same pattern as other notification types
    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);
    ui->setTargetFPS(60);
    updateUiFrame(ui);
}

static void drawModuleFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    // state->currentFrame names the outgoing frame for the whole of a transition, so it can't be
    // used directly to pick the module - see frameIndexFor().
    const uint8_t module_frame = graphics::frameIndexFor(state, screen ? screen->frameCount : 0);

    // moduleFrames is padded with nullptr up to the first module slot and ends before whatever
    // frames follow the module region, so an index that isn't a live module is both reachable and
    // fatal: .at() throws past the end, and a padding entry dereferences to null. Neither could
    // happen while transitions were disabled, because this INCOMING branch never ran.
    if (module_frame >= moduleFrames.size())
        return;
    MeshModule *pi = moduleFrames[module_frame];
    if (!pi)
        return;
    pi->drawFrame(display, state, x, y);
}

#if BASEUI_HAS_GAMES
// The games frame is a dedicated, always-present frame (unlike generic module frames it is placed
// at a fixed position right after home), so it draws through its own trampoline rather than the
// moduleFrames lockstep used by drawModuleFrame.
static void drawGamesFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    if (gamesModule)
        gamesModule->drawFrame(display, state, x, y);
}
#endif

/**
 * Given a recent lat/lon return a guess of the heading the user is walking on.
 *
 * We keep a series of "after you've gone 10 meters, what is your heading since
 * the last reference point?"
 */
float Screen::estimatedHeading(double lat, double lon)
{
    static double oldLat, oldLon;
    static float b = NAN;
    static uint32_t lastHeadingAtMs = 0;
    const uint32_t now = Time::stampMillis();
    const uint32_t gpsUpdateIntervalSecs =
        Default::getConfiguredOrDefault(config.position.gps_update_interval, default_gps_update_interval);
    uint32_t effectiveUpdateIntervalSecs = gpsUpdateIntervalSecs;
    if (config.position.position_broadcast_smart_enabled) {
        const uint32_t smartMinIntervalSecs = Default::getConfiguredOrDefault(
            config.position.broadcast_smart_minimum_interval_secs, default_broadcast_smart_minimum_interval_secs);
        if (smartMinIntervalSecs > effectiveUpdateIntervalSecs) {
            effectiveUpdateIntervalSecs = smartMinIntervalSecs;
        }
    }
    // Two expected update windows; keep arithmetic 32-bit to avoid pulling in larger 64-bit helpers.
    const uint32_t headingStaleMs =
        (effectiveUpdateIntervalSecs > (UINT32_MAX / 2000U)) ? UINT32_MAX : (effectiveUpdateIntervalSecs * 2000U);

    if (oldLat == 0) {
        // Need at least two position points before we can infer heading.
        oldLat = lat;
        oldLon = lon;

        return b;
    }

    float d = GeoCoord::latLongToMeter(oldLat, oldLon, lat, lon);
    if (d < 10) { // haven't moved enough, keep previous heading (invalid until first real movement)
        if (lastHeadingAtMs != 0 && (now - lastHeadingAtMs) >= headingStaleMs) {
            // Heading is stale after prolonged no-movement; force reacquire.
            b = NAN;
            oldLat = lat;
            oldLon = lon;
        }
        return b;
    }

    b = GeoCoord::bearing(oldLat, oldLon, lat, lon) * RAD_TO_DEG;
    oldLat = lat;
    oldLon = lon;
    lastHeadingAtMs = now;

    return b;
}

/// We will skip one node - the one for us, so we just blindly loop over all
/// nodes
static int8_t prevFrame = -1;

// Combined dynamic node list frame cycling through LastHeard, HopSignal, and Distance modes
// Uses a single frame and changes data every few seconds (E-Ink variant is separate)

#if defined(ESP_PLATFORM) && (defined(USE_ST7789) || defined(USE_ST7796))
SPIClass SPI1(HSPI);
#endif

Screen::Screen(ScanI2C::DeviceAddress address, meshtastic_Config_DisplayConfig_OledType screenType, OLEDDISPLAY_GEOMETRY geometry)
    : concurrency::OSThread("Screen"), address_found(address), model(screenType), geometry(geometry), cmdQueue(32)
{
    graphics::normalFrames = new FrameCallback[MAX_NUM_NODES + NUM_EXTRA_FRAMES];

#if defined(USE_SH1106) || defined(USE_SH1107) || defined(USE_SH1107_128_64)
    dispdev = new SH1106Wire(address.address, -1, -1, geometry,
                             (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
    isI2cScreen = true;
#elif defined(USE_ST7789)
#ifdef ESP_PLATFORM
    dispdev = new ST7789Spi(&SPI1, ST7789_RESET, ST7789_RS, ST7789_NSS, GEOMETRY_RAWMODE, TFT_WIDTH, TFT_HEIGHT, ST7789_SDA,
                            ST7789_MISO, ST7789_SCK);
#else
    dispdev = new ST7789Spi(&SPI1, ST7789_RESET, ST7789_RS, ST7789_NSS, GEOMETRY_RAWMODE, TFT_WIDTH, TFT_HEIGHT);
#endif
#elif defined(USE_ST7796)
#ifdef ESP_PLATFORM
    dispdev = new ST7796Spi(&SPI1, ST7796_RESET, ST7796_RS, ST7796_NSS, GEOMETRY_RAWMODE, TFT_WIDTH, TFT_HEIGHT, ST7796_SDA,
                            ST7796_MISO, ST7796_SCK, TFT_SPI_FREQUENCY);
#else
    dispdev = new ST7796Spi(&SPI1, ST7796_RESET, ST7796_RS, ST7796_NSS, GEOMETRY_RAWMODE, TFT_WIDTH, TFT_HEIGHT);
#endif
#elif defined(USE_HUB75)
    dispdev = new HUB75Display(address.address, -1, -1, GEOMETRY_RAWMODE, HW_I2C::I2C_ONE);
#elif defined(USE_SSD1306)
    dispdev = new SSD1306Wire(address.address, -1, -1, geometry,
                              (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
#if defined(OLED_Y_OFFSET_PAGES)
    // Shift writes to the panel's visible GDDRAM pages.
    static_cast<SSD1306Wire *>(dispdev)->setYOffset(OLED_Y_OFFSET_PAGES);
#endif
    isI2cScreen = true;
#elif defined(USE_SPISSD1306)
    dispdev = new SSD1306Spi(SSD1306_RESET, SSD1306_RS, SSD1306_NSS, GEOMETRY_64_48);
    if (!dispdev->init()) {
        LOG_DEBUG("SSD1306 not detected");
    } else {
        static_cast<SSD1306Spi *>(dispdev)->setHorizontalOffset(32);
        LOG_INFO("SSD1306 init success");
    }
#elif ARCH_PORTDUINO

    // HUB75 RGB matrix (hzeller/rpi-rgb-led-matrix) is a BaseUI framebuffer panel, selected at
    // runtime via config.yaml Display: Panel: HUB75.
    if (portduino_config.displayPanel == hub75) {
#if defined(HAS_HUB75_NATIVE)
        LOG_DEBUG("Make HUB75Native");
        dispdev = new HUB75Native(address.address, -1, -1, GEOMETRY_RAWMODE, HW_I2C::I2C_ONE);
#else
        LOG_ERROR("HUB75 panel requested but rpi-rgb-led-matrix not compiled in");
#endif
    } else if (config.display.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_COLOR) {
        if (portduino_config.displayPanel == virtual_screen) {
            uint32_t w = portduino_config.displayWidth > 0 ? portduino_config.displayWidth : 128;
            uint32_t h = portduino_config.displayHeight > 0 ? portduino_config.displayHeight : 64;
            // BaseUI's navigation needs the 64x48 class at least, and OLEDDisplay sizes its buffer in 16 bits
            if (w < 64 || h < 48 || w * ((h + 7) / 8) > UINT16_MAX) {
                LOG_ERROR("Virtual display %ux%u is unsupported, using 128x64", (unsigned)w, (unsigned)h);
                w = 128;
                h = 64;
            }
            LOG_DEBUG("Make VirtualDisplay %ux%u", (unsigned)w, (unsigned)h);
            dispdev = new VirtualDisplay(w, h);
        } else if (portduino_config.displayPanel != no_screen) {
            LOG_DEBUG("Make TFTDisplay");
            dispdev = new TFTDisplay(address.address, -1, -1, geometry,
                                     (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
        } else {
            dispdev = new AutoOLEDWire(address.address, -1, -1, geometry,
                                       (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
            isAUTOOled = true;
            isI2cScreen = true;
        }
    }
#elif USE_TFTDISPLAY
    LOG_DEBUG("Make TFTDisplay");
    dispdev = new TFTDisplay(address.address, -1, -1, geometry,
                             (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
#elif defined(USE_EINK) && defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD)
    // NicheGraphics-backed BaseUI E-Ink path. Variant provides setupNicheGraphicsBaseUI() in its nicheGraphics.h.
    dispdev = setupNicheGraphicsBaseUI();
#elif defined(USE_EINK) && !defined(USE_EINK_DYNAMICDISPLAY) && !defined(USE_EINK_PARALLELDISPLAY)
    dispdev = new EInkDisplay(address.address, -1, -1, geometry,
                              (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
#elif defined(USE_EINK) && defined(USE_EINK_DYNAMICDISPLAY)
    dispdev = new EInkDynamicDisplay(address.address, -1, -1, geometry,
                                     (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
#elif defined(USE_EINK_PARALLELDISPLAY)
    dispdev = new EInkParallelDisplay(EPD_WIDTH, EPD_HEIGHT, EInkParallelDisplay::EPD_ROT_PORTRAIT);
#elif defined(USE_ST7567)
    dispdev = new ST7567Wire(address.address, -1, -1, geometry,
                             (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
    isI2cScreen = true;
#else
    dispdev = new AutoOLEDWire(address.address, -1, -1, geometry,
                               (address.port == ScanI2C::I2CPort::WIRE1) ? HW_I2C::I2C_TWO : HW_I2C::I2C_ONE);
    isAUTOOled = true;
    isI2cScreen = true;
#endif

#if defined(USE_ST7789)
    // Keep firmware and ST7789 driver region structs layout-compatible:
    // we pass `graphics::colorRegions` through a type cast below.
    static_assert(sizeof(graphics::TFTColorRegion) == sizeof(::TFTColorRegion),
                  "graphics::TFTColorRegion layout must match ST7789 TFTColorRegion");
    static_cast<ST7789Spi *>(dispdev)->setRGB(TFTPalette::White, (::TFTColorRegion *)colorRegions);
#elif defined(USE_ST7796)
    static_cast<ST7796Spi *>(dispdev)->setRGB(TFTPalette::White);
#endif

    ui = new OLEDDisplayUi(dispdev);
    cmdQueue.setReader(this);
}

Screen::~Screen()
{
    delete[] graphics::normalFrames;
    // Owned by the constructor; Screen is genuinely destroyed on the portduino reboot path
    // (screen = nullptr in Power.cpp), which previously leaked the display and UI objects.
    delete ui;
    delete dispdev;
}

/**
 * Prepare the display for the unit going to the lowest power mode possible.  Most screens will just
 * poweroff, but eink screens will show a "I'm sleeping" graphic, possibly with a QR code
 */
void Screen::doDeepSleep()
{
#ifdef USE_EINK
    setOn(false, graphics::UIRenderer::drawDeepSleepFrame);
#else
    // Without E-Ink display:
    setOn(false);
#endif
}

void Screen::handleSetOn(bool on, FrameCallback einkScreensaver)
{
    if (!useDisplay)
        return;

#if BASEUI_LOCKSCREEN
    // Every wake lands on the lockscreen, so the panel has to come up from dark rather than flash
    // the frame it still holds. The boot splash is not a wake, and the lock does not take the
    // screen off a modal module or the composer's keyboard - setFrames() could not give it back.
    const bool lockOnWake = on && !screenOn && !isShowingBootScreen() && !hasModalModule() &&
                            NotificationRenderer::current_notification_type != notificationTypeEnum::text_input;
#endif

    if (on != screenOn) {
        // Here rather than in setOn(): turning on is queued, and a later off can overtake it
        if (cardKbI2cImpl)
            cardKbI2cImpl->toggleBacklight(on);
        if (on) {
            LOG_INFO("Turn on screen");
            powerMon->setState(meshtastic_PowerMon_State_Screen_On);
#if defined(T_WATCH_S3) || defined(T_WATCH_ULTRA)
            if (PMU) // cleared when both AXP init attempts failed
                PMU->enablePowerOutput(XPOWERS_ALDO2);
#endif

// some screens seem to need a kick in the pants to turn back on
#if defined(MUZI_BASE) || defined(M5STACK_CARDPUTER_ADV) || defined(TFT_RESET_AFTER_SLEEP)
            dispdev->init();
            dispdev->setBrightness(brightness);
            dispdev->flipScreenVertically();
            dispdev->resetDisplay();
#ifdef SCREEN_12V_ENABLE
            digitalWrite(SCREEN_12V_ENABLE, HIGH);
#endif
            delay(100);
#endif
#if !ARCH_PORTDUINO
#if defined(USE_ST7789) && defined(VTFT_CTRL)
            // Ensure panel power rail is enabled before sending wake commands.
            pinMode(VTFT_CTRL, OUTPUT);
            digitalWrite(VTFT_CTRL, LOW);
#endif
            dispdev->displayOn();
#endif

#if HAS_BACKLIGHT
            graphics::backlightOn();
#endif

#if defined(ST7789_CS) &&                                                                                                        \
    !defined(M5STACK) // set display brightness when turning on screens. Just moved function from TFTDisplay to here.
#if BASEUI_LOCKSCREEN
            static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(lockOnWake ? 0 : brightness);
#else
            static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(brightness);
#endif
#endif

            dispdev->displayOn();
#if defined(HELTEC_TRACKER_V1_X) || defined(HELTEC_WIRELESS_TRACKER_V2)
            ui->init();
#endif
#if defined(USE_ST7789) && defined(VTFT_LEDA)
            ui->init();
#ifdef ESP_PLATFORM
            analogWrite(VTFT_LEDA, BRIGHTNESS_DEFAULT);
#else
            pinMode(VTFT_LEDA, OUTPUT);
            digitalWrite(VTFT_LEDA, TFT_BACKLIGHT_ON);
#endif
#endif
#ifdef USE_ST7796
            ui->init();
#ifdef ESP_PLATFORM
            analogWrite(VTFT_LEDA, BRIGHTNESS_DEFAULT);
#else
            pinMode(VTFT_LEDA, OUTPUT);
            digitalWrite(VTFT_LEDA, TFT_BACKLIGHT_ON);
#endif
#endif
            enabled = true;
            setInterval(0); // Draw ASAP
            runASAP = true;
#if defined(OLED_COMPACT_UI)
            if (graphics::isCompactPanel(dispdev))
                graphics::UIRenderer::notifyScreenWoke();
#endif
        } else {
            powerMon->clearState(meshtastic_PowerMon_State_Screen_On);
#ifdef USE_EINK
            // eInkScreensaver parameter is usually NULL (default argument), default frame used instead
            setScreensaverFrames(einkScreensaver);
#endif

#ifdef MESHTASTIC_LOCKDOWN
            // M19: before turning the panel off, paint a safe frame into the
            // OLED's GDDRAM. The panel retains whatever was last written even
            // while powered down, so when displayOn() is called later the
            // screen would otherwise flash the previous frame's content for
            // 16-50 ms before the next ui->update() lands. Painting the
            // LOCKED frame now ensures the only thing the operator (or
            // someone over their shoulder) can see on wake is the redacted
            // view. Gated on lockdown - non-lockdown builds keep the
            // previous frame as a UX cue that the display is just dimmed.
            // dispdev is dereferenced unguarded throughout this file (incl.
            // displayOff() just below), so no null check here.
            drawLockdownLockScreen(dispdev);
#endif

#if HAS_BACKLIGHT
            graphics::backlightOff();
#endif

            dispdev->displayOff();

#ifdef SCREEN_12V_ENABLE
            digitalWrite(SCREEN_12V_ENABLE, LOW);
#endif
#ifdef USE_ST7789
            SPI1.end();
            // Keep TFT control pins in deterministic states while timed-off.
            // Floating/default pin states can corrupt panel edge rows on wake.
#ifdef VTFT_LEDA
            pinMode(VTFT_LEDA, OUTPUT);
            digitalWrite(VTFT_LEDA, !TFT_BACKLIGHT_ON);
#endif
#ifdef VTFT_CTRL
            pinMode(VTFT_CTRL, OUTPUT);
            digitalWrite(VTFT_CTRL, HIGH);
#endif
            pinMode(ST7789_RESET, OUTPUT);
            digitalWrite(ST7789_RESET, HIGH);
            pinMode(ST7789_RS, OUTPUT);
            digitalWrite(ST7789_RS, HIGH);
            pinMode(ST7789_NSS, OUTPUT);
            digitalWrite(ST7789_NSS, HIGH);
#endif
#ifdef USE_ST7796
            SPI1.end();
#if defined(ARCH_ESP32)
            pinMode(VTFT_LEDA, OUTPUT);
            digitalWrite(VTFT_LEDA, LOW);
            pinMode(ST7796_RESET, ANALOG);
            pinMode(ST7796_RS, ANALOG);
            pinMode(ST7796_NSS, ANALOG);
#else
            nrf_gpio_cfg_default(VTFT_LEDA);
            nrf_gpio_cfg_default(ST7796_RESET);
            nrf_gpio_cfg_default(ST7796_RS);
            nrf_gpio_cfg_default(ST7796_NSS);
#endif
#endif

#if defined(T_WATCH_S3) // on T_WATCH_ULTRA, powering down this pin seems to goober the i2c bus.
            PMU->disablePowerOutput(XPOWERS_ALDO2);
#endif
            enabled = false;
        }
        screenOn = on;
#ifdef CPU_FAST_WHILE_SCREEN_ON
        setCPUFast(on); // 240MHz while the UI is on screen, back to 80MHz when it goes dark
#endif
        if (on) {
            // Wake lands on IDLE_FRAMERATE, so the first frame after it - drawn before the frame's data
            // has caught up - sat on screen for a full second before anything filled it in. Run fast for
            // a moment instead; runOnce() drops back to idle on its own once the frame settles.
            setFastFramerate();
        } else {
            screenOffAtMs = millis();
        }
    }

#if BASEUI_LOCKSCREEN
    if (lockOnWake)
        armLockscreen();
    else if (!on)
        clearLockscreenState();
#endif
}

void Screen::setup()
{

    // Enable display rendering
    useDisplay = true;

#if HAS_BACKLIGHT
    // Settles uiconfig.screen_brightness for GPIO backlights, so read it only after this
    graphics::backlightInit();
#endif

    // Load saved brightness from UI config
    // For OLED displays (SSD1306), default brightness is 255 if not set
    if (uiconfig.screen_brightness == 0) {
#if defined(USE_OLED) || defined(USE_SSD1306) || defined(USE_SH1106) || defined(USE_SH1107)
        brightness = 255; // Default for OLED
#else
        brightness = BRIGHTNESS_DEFAULT;
#endif
    } else {
        brightness = uiconfig.screen_brightness;
    }

    // Restore which frames the user has hidden (persisted across reboots).
    // Must happen before the first setFrames().
    loadFrameVisibility();

    // Detect OLED subtype (if supported by board variant)
#ifdef AutoOLEDWire_h
    if (isAUTOOled)
        static_cast<AutoOLEDWire *>(dispdev)->setDetected(model);
#endif

#if defined(USE_SH1107_128_64) || defined(USE_SH1107)
    static_cast<SH1106Wire *>(dispdev)->setSubtype(7);
#endif

#if defined(USE_ST7789)
    static_assert(sizeof(graphics::TFTColorRegion) == sizeof(::TFTColorRegion),
                  "graphics::TFTColorRegion layout must match ST7789 TFTColorRegion");
    static_cast<ST7789Spi *>(dispdev)->setRGB(TFTPalette::White, (::TFTColorRegion *)colorRegions);
#endif
#if defined(MUZI_BASE)
    dispdev->delayPoweron = true;
#endif
#if defined(USE_ST7796)
    static_cast<ST7796Spi *>(dispdev)->setRGB(TFTPalette::White);
#endif

    // Initialize display and UI system
    ui->init();
    displayWidth = dispdev->width();
    displayHeight = dispdev->height();

    // Snap by default. A non-zero transition time is what makes OLEDDisplayUi's IN_TRANSITION state
    // render at all (at 0, tick() completes the transition before drawFrame() runs, so the
    // two-frames-sliding branch never executes) - and that is only wanted for touch, where the
    // slide is feedback for a gesture that will shortly be dragging frames directly. Button and
    // keyboard navigation opts back out per-event in handleInputEvent().
    ui->setTimePerTransition(0);
    ui->setIndicatorPosition(BOTTOM);      // Not used (indicators disabled below)
    ui->setIndicatorDirection(LEFT_RIGHT); // Not used (indicators disabled below)
    ui->setFrameAnimation(SLIDE_LEFT);     // Used only when indicators are active
    ui->disableAllIndicators();            // Disable page indicator dots
    ui->getUiState()->userData = this;     // Allow static callbacks to access Screen instance

    // Apply loaded brightness
#if defined(ST7789_CS) || defined(TFT_NV3031B)
    static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(brightness);
#elif defined(USE_OLED) || defined(USE_SSD1306) || defined(USE_SH1106) || defined(USE_SH1107) || defined(USE_SPISSD1306)
    dispdev->setBrightness(brightness);
#endif
    LOG_INFO("Applied screen brightness: %d", brightness);

#if TFT_HAS_PANEL_VCOM
    // A stored VCOM beats the compiled-in ST7789_VCOMS: the value that stops this panel ghosting is a
    // property of the individual unit. connect() has already sent the built-in one by now, so this is a
    // second write rather than a substitution - harmless, and it keeps the ordering obvious.
    if (uiconfig.has_panel_vcom) {
        TFTDisplay::setPanelVcom((uint8_t)uiconfig.panel_vcom);
    }
#endif

#if defined(MESHTASTIC_LOCKDOWN) && defined(USE_EINK)
    // M20: e-ink panels physically retain the last-rendered image without
    // power, so a power-cycled lockdown handheld would keep showing
    // operator-identifying content (position, messages, node info) until
    // the firmware's first natural refresh - which on e-ink can be seconds
    // into boot. Force a full refresh to the LOCKED frame here, immediately
    // after the display is initialised and before any other rendering, so
    // the persistent pixels are wiped to the redacted view before an
    // observer can see them.
    if (meshtastic_security::shouldRedactDisplay()) {
        drawLockdownLockScreen(dispdev);
#if defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD)
        static_cast<NicheGraphics::BaseUIEInkDisplay *>(dispdev)->forceDisplay();
#elif defined(USE_EINK_PARALLELDISPLAY)
        // Parallel-display variants drive refresh through a different path;
        // a bare drawLockdownLockScreen above lands the frame into the
        // panel buffer and the next ui->update() commits it as normal.
#else
        static_cast<EInkDisplay *>(dispdev)->forceDisplay();
#endif
    }
#endif

    // Set custom overlay callbacks
    static OverlayCallback overlays[] = {
        graphics::drawConnectionFooterOverlay,  // API link indicator, under everything else
        graphics::UIRenderer::drawNavigationBar // Custom indicator icons for each frame
    };
    ui->setOverlays(overlays, 2);

    // Enable UTF-8 to display mapping
    dispdev->setFontTableLookupFunction(customFontTableLookup);

#ifdef USERPREFS_OEM_TEXT
    logo_timeout *= 2; // Give more time for branded boot logos
#endif

    // Configure alert frames (e.g., "Resuming..." or region name)
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Skip slow refresh
    alertFrames[0] = [this](OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y) {
#ifdef ARCH_ESP32
        if (wakeCause == ESP_SLEEP_WAKEUP_TIMER || wakeCause == ESP_SLEEP_WAKEUP_EXT1)
            graphics::UIRenderer::drawFrameText(display, state, x, y, "Resuming...");
        else
#endif
        {
            const char *region = myRegion ? myRegion->name : nullptr;
            graphics::UIRenderer::drawBootIconScreen(region, display, state, x, y);
        }
    };
    ui->setFrames(alertFrames, 1);
    ui->disableAutoTransition(); // Require manual navigation between frames

    // Log buffer for on-screen logs (3 lines max)
    dispdev->setLogBuffer(3, 32);

    // Optional screen mirroring or flipping (e.g. for T-Beam orientation)
#ifdef SCREEN_MIRROR
    dispdev->mirrorScreen();
#else
    if (!config.display.flip_screen) {
#if USE_TFTDISPLAY && !ARCH_PORTDUINO
        static_cast<TFTDisplay *>(dispdev)->flipScreenVertically();
#elif defined(USE_ST7789)
        static_cast<ST7789Spi *>(dispdev)->flipScreenVertically();
#elif defined(USE_ST7796)
        static_cast<ST7796Spi *>(dispdev)->mirrorScreen();
#elif !defined(M5STACK_UNITC6L)
        dispdev->flipScreenVertically();
#endif
    }
#endif

    // Generate device ID from MAC address
    uint8_t dmac[6];
    getMacAddr(dmac);
    snprintf(screen->ourId, sizeof(screen->ourId), "%02x%02x", dmac[4], dmac[5]);

#if ARCH_PORTDUINO
    handleSetOn(false); // Ensure proper init for Arduino targets
#endif

    //  Turn on display and trigger first draw
    handleSetOn(true);
    graphics::currentResolution = graphics::determineScreenResolution(dispdev->height(), dispdev->width());
    updateUiFrame(ui);
#ifndef USE_EINK
    updateUiFrame(ui); // Some SSD1306 clones drop the first draw, so run twice
#endif
    serialSinceMsec = millis();

#if ARCH_PORTDUINO
    if (config.display.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_COLOR) {
        // The x11/SDL sim window has no hardware touchscreenModule, but Panel_sdl feeds
        // mouse events through tft->getTouch() (wired via Touch_sdl), so enable touch there too.
        // The Virtual panel has no TFTDisplay behind it to read touch from.
        if (portduino_config.displayPanel != virtual_screen &&
            (portduino_config.touchscreenModule || portduino_config.displayPanel == x11 ||
             portduino_config.displayPanel == sdl)) {
            touchScreenImpl1 =
                new TouchScreenImpl1(dispdev->getWidth(), dispdev->getHeight(), static_cast<TFTDisplay *>(dispdev)->getTouch);
            touchScreenImpl1->init();
        }
    }
#elif HAS_TOUCHSCREEN && !defined(USE_EINK) && !VARIANT_TOUCHSCREEN
    touchScreenImpl1 =
        new TouchScreenImpl1(dispdev->getWidth(), dispdev->getHeight(), static_cast<TFTDisplay *>(dispdev)->getTouch);
    touchScreenImpl1->init();
#endif

    // Subscribe to device status updates
    powerStatusObserver.observe(&powerStatus->onNewStatus);
    gpsStatusObserver.observe(&gpsStatus->onNewStatus);
    nodeStatusObserver.observe(&nodeStatus->onNewStatus);

#if !MESHTASTIC_EXCLUDE_ADMIN
    adminMessageObserver.observe(adminModule);
#endif
    if (inputBroker)
        inputObserver.observe(inputBroker);
#if HAS_POWERBANK
    if (powerBank && powerBank->hasDetail())
        powerBankObserver.observe(&powerBank->attentionRequested);
#endif

    // Load persisted messages into RAM
    messageStore.loadFromFlash();
    LOG_INFO("MessageStore loaded from flash");

    // Notify modules that support UI events
    MeshModule::observeUIEvents(&uiFrameEventObserver);
}

void Screen::setOn(bool on, FrameCallback einkScreensaver)
{
    if (!on) {
#ifdef MESHTASTIC_LOCKDOWN
        // Screen powering off (idle timeout, shutdown, deep sleep) latches
        // the screen-lock. Next time the display wakes it shows the LOCKED
        // frame until a client authenticates with the passphrase.
        meshtastic_security::lockScreen();
#endif
        // We handle off commands immediately, because they might be called because the CPU is shutting down
        handleSetOn(false, einkScreensaver);
    } else
        enqueueCmd(ScreenCmd{.cmd = Cmd::SET_ON});
}

void Screen::forceDisplay(bool forceUiUpdate)
{
    // Nasty hack to force epaper updates for 'key' frames.  FIXME, cleanup.
#ifdef USE_EINK
    // If requested, make sure queued commands are run, and UI has rendered a new frame
    if (forceUiUpdate) {
        // Force a display refresh, in addition to the UI update
        // Changing the GPS status bar icon apparently doesn't register as a change in image
        // (False negative of the image hashing algorithm used to skip identical frames)
        EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST);

        // No delay between UI frame rendering
        setFastFramerate();

        // Make sure all CMDs have run first
        while (!cmdQueue.isEmpty())
            runOnce();

        // Ensure at least one frame has drawn
        uint64_t startUpdate;
        do {
            startUpdate = millis(); // Handle impossibly unlikely corner case of a millis() overflow..
            delay(10);
            updateUiFrame(ui);
        } while (ui->getUiState()->lastUpdate < startUpdate);

        // Return to normal frame rate
        targetFramerate = IDLE_FRAMERATE;
        ui->setTargetFPS(targetFramerate);
    }

    // Tell EInk class to update the display
#if defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD)
    static_cast<NicheGraphics::BaseUIEInkDisplay *>(dispdev)->forceDisplay();
#elif defined(USE_EINK_PARALLELDISPLAY)
    static_cast<EInkParallelDisplay *>(dispdev)->forceDisplay();
#elif defined(USE_EINK)
    static_cast<EInkDisplay *>(dispdev)->forceDisplay();
#endif
#else
    // No delay between UI frame rendering
    if (forceUiUpdate) {
        setFastFramerate();
    }
#endif
}

static uint32_t lastScreenTransition;

// Framerate used while a transition is running. Kept outside the touch-drag block below: the drag
// driver calls setTargetFPS() with it, but so does setFastFramerate() further down, which every
// screen build compiles. A variant may override it in variant.h.
#ifndef SCREEN_TRANSITION_FRAMERATE
#define SCREEN_TRANSITION_FRAMERATE 30 // fps
#endif

// Opt-in: page frames with a slide when a left/right press navigates, instead of snapping straight
// to the new frame. Off by default - the animation is only worth its added latency on a panel that
// can actually draw it, so variants ask for it with -D SCREEN_ANIMATE_FRAME_NAV=1.
#ifndef SCREEN_ANIMATE_FRAME_NAV
#define SCREEN_ANIMATE_FRAME_NAV 0
#endif
// With SCREEN_ANIMATE_FRAME_NAV: button presses page with the slide too, not only left/right. For boards whose
// only way to page frames is a button, which would otherwise never see the animation.
#ifndef SCREEN_ANIMATE_BUTTON_NAV
#define SCREEN_ANIMATE_BUTTON_NAV 0
#endif

// What setTargetFPS(SCREEN_TRANSITION_FRAMERATE) stores as updateInterval, and so the length of one
// transition tick.
#define SCREEN_TRANSITION_UPDATE_INTERVAL (1000 / SCREEN_TRANSITION_FRAMERATE)

#if SCREEN_ANIMATE_FRAME_NAV
// Arrow-key slide length. Progress is taken from elapsed time, so this holds however slow a redraw
// is; the framerate only sets how many frames fill it. The default keeps the old five-redraw feel.
#ifndef SCREEN_NAV_TRANSITION_MS
#define SCREEN_NAV_TRANSITION_MS (5 * SCREEN_TRANSITION_UPDATE_INTERVAL)
#endif
#endif

#if BASEUI_HAS_TOUCH_DRAG || SCREEN_ANIMATE_FRAME_NAV
// Denominator the nav bar animates its slide against. ticksPerTransition is private (see the note
// on the drag driver below), so whoever pins the scale publishes it here; 0 means "not ours", and
// callers should fall back to snapping rather than guessing.
static uint16_t sTransitionTicks = 0;

uint16_t frameTransitionTicks()
{
    return sTransitionTicks;
}
#else
// No animated transition in this build, but frameTransitionProgress() in SharedUIDisplay.h calls
// this unconditionally, so the symbol has to exist for every screen build. 0 is the header's
// documented "scale unknown", which makes callers snap instead of animate.
uint16_t frameTransitionTicks()
{
    return 0;
}
#endif

#if SCREEN_ANIMATE_FRAME_NAV
// ---- Arrow-key slide ----------------------------------------------------------------------------
// Both frames are drawn once when the slide starts and then moved, like pre-built tiles, instead of
// being re-run twice per redraw. Progress comes from elapsed time, so slow redraws drop frames.

// displayBufferSize is protected in OLEDDisplay; a member pointer formed in a derived class reads it.
struct OLEDBufferSize : OLEDDisplay {
    static uint16_t of(const OLEDDisplay *display) { return display->*(&OLEDBufferSize::displayBufferSize); }
};

// A native RGB565 frame already carries its colours, so only the 1-bit path replays regions.
#define NAV_SLIDE_REPLAYS_REGIONS (GRAPHICS_TFT_COLORING_ENABLED && !BASEUI_NATIVE_RGB565)

struct NavSlideSnapshot {
    uint8_t *pixels = nullptr; // the 1-bit frame; in native mode, its lit mask
#if BASEUI_NATIVE_RGB565
    uint16_t *rgb = nullptr;         // the frame's colours
    uint8_t *explicitBits = nullptr; // where a pen or image chose the colour
#endif
    FrameCallback original; // the real frame this slot held before the slide
#if NAV_SLIDE_REPLAYS_REGIONS
    TFTColorRegion *regions = nullptr;
    uint8_t regionCount = 0;
#endif
};

static struct NavSlideState {
    bool armed = false;   // a timed slide is running
    bool swapped = false; // normalFrames holds the snapshot stand-ins
    uint32_t startMs = 0;
    uint16_t ticks = 0; // the library's ticksPerTransition for this slide
    uint16_t bufferSize = 0;
    uint8_t outIndex = 0;
    uint8_t inIndex = 0;
    NavSlideSnapshot out;
    NavSlideSnapshot in;
} sNavSlide;

#ifdef UI_PERF_DEBUG
// Where a heavy frame can still cost a slide: the start-of-slide captures, the redraws the slide got, and the
// first real redraw once it has landed.
static struct {
    uint32_t updateStartMs = 0;
    uint16_t ticksAtUpdate = 0;
    uint16_t redraws = 0;
    bool timeNextRedraw = false;
} sNavSlidePerf;
#endif

// ticksPerTransition exactly as OLEDDisplayUi derives it, so the progress written below lines up.
static uint16_t navSlideTicks()
{
    const uint16_t updateInterval = static_cast<uint16_t>(((float)1.0 / (float)SCREEN_TRANSITION_FRAMERATE) * 1000);
    return updateInterval ? static_cast<uint16_t>(SCREEN_NAV_TRANSITION_MS) / updateInterval : 0;
}

static void navSlideRestore()
{
    if (sNavSlide.swapped) {
        normalFrames[sNavSlide.outIndex] = sNavSlide.out.original;
        normalFrames[sNavSlide.inIndex] = sNavSlide.in.original;
        sNavSlide.out.original = nullptr;
        sNavSlide.in.original = nullptr;
        sNavSlide.swapped = false;
    }
#if BASEUI_NATIVE_RGB565
    if (screen)
        static_cast<TFTDisplay *>(screen->getDisplayDevice())->setClearCovered(false);
#endif
    sNavSlide.armed = false;
}

static bool navSlideAllocate(NavSlideSnapshot &snap, OLEDDisplay *display)
{
    if (!snap.pixels)
        snap.pixels = static_cast<uint8_t *>(malloc(sNavSlide.bufferSize));
#if BASEUI_NATIVE_RGB565
    if (!snap.rgb)
        snap.rgb = static_cast<uint16_t *>(malloc(sizeof(uint16_t) * display->width() * display->height()));
    if (!snap.explicitBits)
        snap.explicitBits = static_cast<uint8_t *>(malloc(sNavSlide.bufferSize));
    return snap.pixels && snap.rgb && snap.explicitBits && static_cast<TFTDisplay *>(display)->nativePixels();
#elif NAV_SLIDE_REPLAYS_REGIONS
    (void)display;
    if (!snap.regions)
        snap.regions = static_cast<TFTColorRegion *>(malloc(sizeof(TFTColorRegion) * MAX_TFT_COLOR_REGIONS));
    return snap.pixels && snap.regions;
#else
    (void)display;
    return snap.pixels != nullptr;
#endif
}

// Draws one frame at the origin and keeps its pixels and color regions.
static void navSlideCapture(OLEDDisplay *display, OLEDDisplayUiState &state, uint8_t index, NavSlideSnapshot &snap)
{
    state.currentFrame = index;
    // Regions reset before clear(), as in a real redraw: native clear() paints against what is registered,
    // so clearing pixels first baked the previous capture's regions (message bubbles) into this frame.
#if BASEUI_NATIVE_RGB565 && GRAPHICS_TFT_COLORING_ENABLED
    prepareFrameColorRegions();
#elif GRAPHICS_TFT_COLORING_ENABLED
    clearTFTColorRegions();
#endif
    display->clear();
    normalFrames[index](display, &state, 0, 0);
    memcpy(snap.pixels, display->buffer, sNavSlide.bufferSize);
#if BASEUI_NATIVE_RGB565
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    memcpy(snap.rgb, panel->nativePixels(), sizeof(uint16_t) * display->width() * display->height());
    memcpy(snap.explicitBits, panel->explicitMask(), sNavSlide.bufferSize);
#elif NAV_SLIDE_REPLAYS_REGIONS
    snap.regionCount = getTFTColorRegionCount();
    memcpy(snap.regions, colorRegions, sizeof(TFTColorRegion) * snap.regionCount);
#endif
}

// Stands in for a frame during the slide: blits its snapshot at the offset the library passes and
// replays its color regions shifted to match. The buffer is page-major, so a column shift is a copy.
static FrameCallback navSlideCompositor(NavSlideSnapshot &snap)
{
    return [&snap](OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y) {
        if (y != 0) { // vertical slides are not cached
#if BASEUI_NATIVE_RGB565
            static_cast<TFTDisplay *>(display)->setClearCovered(false); // the real frame paints its own background
#endif
            if (snap.original)
                snap.original(display, state, x, y);
            return;
        }
        clearForFrame(display, state);
        const int32_t width = display->width();
        if (x > -width && x < width) {
            // Columns still on screen, where they come from in the snapshot and where they land.
            const int32_t keep = width - (x >= 0 ? x : -x);
            const int32_t srcX = x >= 0 ? 0 : -x;
            const int32_t dstX = x >= 0 ? x : 0;
            const uint16_t pages = sNavSlide.bufferSize / width;
            for (uint16_t p = 0; p < pages; p++)
                memcpy(display->buffer + p * width + dstX, snap.pixels + p * width + srcX, keep);
#if BASEUI_NATIVE_RGB565
            TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
            for (uint16_t p = 0; p < pages; p++)
                memcpy(panel->explicitMask() + p * width + dstX, snap.explicitBits + p * width + srcX, keep);
            const int32_t height = display->height();
            for (int32_t row = 0; row < height; row++)
                panel->copySlideRow(row, snap.rgb + row * width, srcX, dstX, keep);
#endif
        }
#if NAV_SLIDE_REPLAYS_REGIONS
        for (uint8_t i = 0; i < snap.regionCount; i++) {
            const TFTColorRegion &r = snap.regions[i];
            registerTFTColorRegionBe(r.x + x, r.y, r.width, r.height, r.onColorBe, r.offColorBe);
        }
#endif
    };
}

// Called from showFrame() while the UI is still FIXED on the frame being left.
static void navSlideArm(OLEDDisplayUi *ui, OLEDDisplay *display, size_t frameCount, bool forward, bool cacheFrames)
{
    navSlideRestore();
    sNavSlide.ticks = navSlideTicks();
    if (sNavSlide.ticks == 0)
        return; // shorter than one redraw: the library snaps, so there is nothing to time

    const uint16_t size = OLEDBufferSize::of(display);
    if (sNavSlide.bufferSize == 0)
        sNavSlide.bufferSize = size;
    if (cacheFrames && frameCount >= 2 && size == sNavSlide.bufferSize && navSlideAllocate(sNavSlide.out, display) &&
        navSlideAllocate(sNavSlide.in, display)) {
        // A copy: frames that read the state see the frame they are, and the live state is untouched.
        OLEDDisplayUiState state = *ui->getUiState();
        state.frameState = FIXED;
        state.transitionFrameRelationship = TransitionRelationship_NONE;
        const uint8_t cur = state.currentFrame;
        const uint8_t next = static_cast<uint8_t>(forward ? (cur + 1) % frameCount : (cur + frameCount - 1) % frameCount);
#ifdef UI_PERF_DEBUG
        const uint32_t captureStartMs = millis();
#endif
        // Incoming first, so the buffer is left holding the frame already on screen.
        navSlideCapture(display, state, next, sNavSlide.in);
        navSlideCapture(display, state, cur, sNavSlide.out);
#ifdef UI_PERF_DEBUG
        LOG_INFO("Nav slide: captured frames %u -> %u in %u ms", (unsigned)cur, (unsigned)next,
                 (unsigned)(millis() - captureStartMs));
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
        clearTFTColorRegions();
#endif
        sNavSlide.outIndex = cur;
        sNavSlide.inIndex = next;
        sNavSlide.out.original = normalFrames[cur];
        sNavSlide.in.original = normalFrames[next];
        normalFrames[cur] = navSlideCompositor(sNavSlide.out);
        normalFrames[next] = navSlideCompositor(sNavSlide.in);
        sNavSlide.swapped = true;
    }
    // Stamped after the capture, which can itself take a redraw or two, so the slide starts at zero.
    sNavSlide.startMs = millis();
    sNavSlide.armed = true;
#ifdef UI_PERF_DEBUG
    sNavSlidePerf.redraws = 0;
#endif
}

static void navSlideBeforeUpdate(OLEDDisplayUi *ui)
{
#ifdef UI_PERF_DEBUG
    sNavSlidePerf.updateStartMs = millis();
    sNavSlidePerf.ticksAtUpdate = ui->getUiState()->ticks;
#endif
    if (!sNavSlide.armed)
        return;
    OLEDDisplayUiState *state = ui->getUiState();
    if (state->frameState != IN_TRANSITION) {
#ifdef UI_PERF_DEBUG
        LOG_INFO("Nav slide: %u redraws over %u ms", (unsigned)sNavSlidePerf.redraws, (unsigned)(millis() - sNavSlide.startMs));
        sNavSlidePerf.timeNextRedraw = sNavSlide.swapped;
#endif
        navSlideRestore(); // landed on the snapshot last redraw, or cut short by a snap: the real frames go back
        return;
    }
    // tick() adds one before drawing and completes the slide when that reaches ticks. Even that last redraw
    // comes from the snapshot: the real frame can be slow (map tiles, message layout), and drawing it there
    // held the slide's final step. It goes back in on the next redraw, once nothing is moving.
    const uint64_t raw = (uint64_t)(millis() - sNavSlide.startMs) * sNavSlide.ticks / SCREEN_NAV_TRANSITION_MS;
    if (raw >= sNavSlide.ticks)
        state->ticksSinceLastStateSwitch = sNavSlide.ticks - 1;
    else
        state->ticksSinceLastStateSwitch = raw > 0 ? static_cast<uint16_t>(raw - 1) : 0; // tick() adds the one back
#if BASEUI_NATIVE_RGB565
    if (sNavSlide.swapped) // the snapshots cover every pixel, so this redraw's clears need not paint
        static_cast<TFTDisplay *>(screen->getDisplayDevice())->setClearCovered(true);
#endif
}

static void navSlideAfterUpdate(OLEDDisplayUi *ui)
{
#if BASEUI_NATIVE_RGB565
    if (screen)
        static_cast<TFTDisplay *>(screen->getDisplayDevice())->setClearCovered(false);
#endif
#ifdef UI_PERF_DEBUG
    if (ui->getUiState()->ticks != sNavSlidePerf.ticksAtUpdate) {
        if (sNavSlide.armed)
            sNavSlidePerf.redraws++;
        if (sNavSlidePerf.timeNextRedraw) {
            sNavSlidePerf.timeNextRedraw = false;
            LOG_INFO("Nav slide: first real redraw after landing took %u ms", (unsigned)(millis() - sNavSlidePerf.updateStartMs));
        }
    }
#else
    (void)ui;
#endif
}
#else
static void navSlideBeforeUpdate(OLEDDisplayUi *ui)
{
    (void)ui;
}

static void navSlideAfterUpdate(OLEDDisplayUi *ui)
{
    (void)ui;
}
#endif

#if BASEUI_MENU_BACKDROP
// ---- Menu backdrop --------------------------------------------------------------------------
//
// A menu step changes only the menu, but a redraw rebuilds the whole frame under it - the map, the message list.
// The panel keeps that frame (with the footer and nav bar) from the menu's first draw, and later redraws stand a
// restore of the bands the menu covered in for the frame. Dropped whenever the frame could have moved on.
static struct {
    bool valid = false;  // the panel holds the frame under the current menu
    bool frozen = false; // this redraw restores it instead of drawing the frame
    uint8_t frame = 0;
    uint32_t capturedMs = 0;
    uint32_t framesGen = 0; // setFrames() count at the swap, so a rebuilt frame list is never overwritten
    FrameCallback original;
} sMenuBackdrop;
static uint32_t sFramesGen = 0;
#ifdef UI_PERF_DEBUG
// Why the backdrop was or wasn't used, reported once a second while a menu is involved.
static struct {
    uint16_t captures, captureFailed, frozen, ineligible, frameChanged, expired, rebuilt, refused;
    uint8_t refusedType, refusedFrameState, refusedSlide; // the last menu turned away, and why
    uint32_t lastReportMs;
} sBackdropPerf;
static void menuBackdropReport()
{
    auto &p = sBackdropPerf;
    if (!Throttle::hasElapsed(p.lastReportMs, 1000))
        return;
    if (p.captures || p.captureFailed || p.frozen || p.frameChanged || p.expired || p.rebuilt)
        LOG_INFO("Menu backdrop: %u captures (%u failed), %u frozen redraws; dropped: %u ineligible, %u frame changed, %u "
                 "expired, %u setFrames",
                 p.captures, p.captureFailed, p.frozen, p.ineligible, p.frameChanged, p.expired, p.rebuilt);
    if (p.refused)
        LOG_INFO("Menu backdrop: %u menu draws refused (type %u, frameState %u, nav slide %u)", p.refused, p.refusedType,
                 p.refusedFrameState, p.refusedSlide);
    const uint32_t now = millis();
    p = {};
    p.lastReportMs = now;
}
#define BACKDROP_PERF(field) (sBackdropPerf.field++)
#else
#define BACKDROP_PERF(field) ((void)0)
#endif
// A menu times out after 30 s anyway. Refreshing sooner redrew the frame under it - mid-navigation, a full map rebuild of
// over a second - and stalled the menu each time.
static constexpr uint32_t kMenuBackdropMaxAgeMs = 30000;

static bool menuBackdropEligible(const OLEDDisplayUiState *state)
{
    if (!NotificationRenderer::isOverlayBannerShowing() || NotificationRenderer::pauseBanner || state->frameState != FIXED)
        return false;
#if SCREEN_ANIMATE_FRAME_NAV
    if (sNavSlide.armed)
        return false;
#endif
    switch (NotificationRenderer::current_notification_type) {
    case notificationTypeEnum::text_banner:
        // Most menus are text banners with options; without options it is a timed notification, which may sit over a
        // live frame such as the map following us.
        return NotificationRenderer::alertBannerOptions > 0;
    case notificationTypeEnum::selection_picker:
    case notificationTypeEnum::node_picker:
    case notificationTypeEnum::number_picker:
    case notificationTypeEnum::hex_picker:
    case notificationTypeEnum::alphanumeric_picker:
    case notificationTypeEnum::text_prompt:
        return true; // waiting on the user, so nothing under them needs to move
    default:
        return false;
    }
}

static void menuBackdropBeforeUpdate(OLEDDisplayUi *ui)
{
    const OLEDDisplayUiState *state = ui->getUiState();
#ifdef UI_PERF_DEBUG
    menuBackdropReport();
#endif
    if (sMenuBackdrop.valid) {
        if (!menuBackdropEligible(state)) {
            BACKDROP_PERF(ineligible);
            sMenuBackdrop.valid = false;
        } else if (state->currentFrame != sMenuBackdrop.frame) {
            BACKDROP_PERF(frameChanged);
            sMenuBackdrop.valid = false;
        } else if (Throttle::hasElapsed(sMenuBackdrop.capturedMs, kMenuBackdropMaxAgeMs)) {
            BACKDROP_PERF(expired);
            sMenuBackdrop.valid = false;
        }
    }
    if (!sMenuBackdrop.valid)
        return;
    BACKDROP_PERF(frozen);
    sMenuBackdrop.frozen = true;
    sMenuBackdrop.framesGen = sFramesGen;
    sMenuBackdrop.original = normalFrames[sMenuBackdrop.frame];
    normalFrames[sMenuBackdrop.frame] = [](OLEDDisplay *display, OLEDDisplayUiState *, int16_t, int16_t) {
        static_cast<TFTDisplay *>(display)->restoreBackdrop();
    };
    static_cast<TFTDisplay *>(screen->getDisplayDevice())->setClearCovered(true); // the restore covers what clear() would
}

static void menuBackdropAfterUpdate()
{
    if (!sMenuBackdrop.frozen)
        return;
    if (sMenuBackdrop.framesGen == sFramesGen)
        normalFrames[sMenuBackdrop.frame] = sMenuBackdrop.original;
    sMenuBackdrop.original = nullptr;
    sMenuBackdrop.frozen = false;
    static_cast<TFTDisplay *>(screen->getDisplayDevice())->setClearCovered(false);
}

bool menuBackdropFrozen()
{
    return sMenuBackdrop.frozen;
}

bool menuBackdropBeginBanner(OLEDDisplay *display, const OLEDDisplayUiState *state)
{
    if (!menuBackdropEligible(state)) {
#ifdef UI_PERF_DEBUG
        sBackdropPerf.refused++;
        sBackdropPerf.refusedType = static_cast<uint8_t>(NotificationRenderer::current_notification_type);
        sBackdropPerf.refusedFrameState = static_cast<uint8_t>(state->frameState);
#if SCREEN_ANIMATE_FRAME_NAV
        sBackdropPerf.refusedSlide = sNavSlide.armed;
#endif
#endif
        return false;
    }
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    if (!sMenuBackdrop.frozen) {
        // Everything under the menu is drawn by now; keep it before the menu goes on top.
        sMenuBackdrop.valid = panel->captureBackdrop();
        if (sMenuBackdrop.valid)
            BACKDROP_PERF(captures);
        else
            BACKDROP_PERF(captureFailed);
        sMenuBackdrop.frame = state->currentFrame;
        sMenuBackdrop.capturedMs = millis();
    }
    panel->beginBackdropCover();
    return true;
}

void menuBackdropEndBanner(OLEDDisplay *display)
{
    static_cast<TFTDisplay *>(display)->endBackdropCover();
}
#else
static void menuBackdropBeforeUpdate(OLEDDisplayUi *ui)
{
    (void)ui;
}

static void menuBackdropAfterUpdate() {}
#endif

#if BASEUI_HAS_TOUCH_DRAG
// Nominal transition length for touch-initiated frame changes. Not milliseconds on screen:
// ticksPerTransition = time / updateInterval, updateInterval starts at 33ms but drops to 16ms once
// any banner or picker has called setTargetFPS(60), and the redraw cadence during a transition is
// ~30fps. Net result is roughly this many ms on a fresh boot and about double that afterwards.
#ifndef SCREEN_TOUCH_TRANSITION_TIME
#define SCREEN_TOUCH_TRANSITION_TIME 150
#endif

// ---- Finger-following frame transitions -------------------------------------------------------
//
// A drag steers the transition directly instead of deciding a page turn on release. The frames are
// already drawn at an offset by OLEDDisplayUi::drawFrame(), driven entirely by
//     progress = ticksSinceLastStateSwitch / ticksPerTransition
// so following the finger just means writing that counter from the finger's displacement.
//
// ticksPerTransition is private, so rather than read it we make it deterministic: setTargetFPS()
// fixes updateInterval, and setTimePerTransition() then derives ticksPerTransition from it, so
// calling them in that order gives a tick count we know. Both are re-applied on every drag report
// because Screen changes the target framerate on its own as the frame state changes.
#define SCREEN_DRAG_HOLD_TIME 33000 // nominal, while the finger is down
#define SCREEN_DRAG_TICKS (SCREEN_DRAG_HOLD_TIME / SCREEN_TRANSITION_UPDATE_INTERVAL)

// Travel before the gesture commits to an axis. Vertical drags are then left entirely alone, so the
// swipe the touch layer still classifies on release reaches games, menus and list scrolling as
// before - this only ever claims horizontal movement.
#define SCREEN_DRAG_AXIS_LOCK_PX 10

// Fraction of the screen the finger must cover for a released drag to settle on the new frame
// rather than springing back.
#define SCREEN_DRAG_COMMIT_FRACTION 0.35f

// ...or this much absolute travel, whichever comes first. Matches the distance the touch layer
// uses to call a gesture a swipe (TOUCH_THRESHOLD_X), so a short decisive flick pages the frame
// exactly as it did before drag tracking existed. Without this, whether a flick paged depended on
// whether it happened to last long enough to produce a drag sample: too quick and the release-time
// swipe paged it, slow enough to track and it snapped back instead.
#ifndef SCREEN_DRAG_COMMIT_PX
#define SCREEN_DRAG_COMMIT_PX 30
#endif

static uint16_t dragAnchorX = 0;
static uint16_t dragAnchorY = 0;
static bool dragAnchorValid = false;
static uint32_t dragAnchorMs = 0;
static int8_t dragAxis = 0; // 0 undecided, 1 horizontal (ours), -1 vertical (not ours)
static bool dragTransitionActive = false;
static int8_t dragDirection = 0; // +1 advancing, -1 going back - latched with the transition

// A drag we anchored can end somewhere we never see - a module can start intercepting input
// mid-gesture - so treat a report arriving long after the previous one as a new gesture.
#define DRAG_ANCHOR_STALE_MS 1000

// Steer the in-progress transition from the finger's displacement.
static void screenDragUpdate(OLEDDisplayUi *ui, const InputEvent *event, int16_t frameWidth)
{
    const uint32_t now = millis();
    if (!dragAnchorValid || (now - dragAnchorMs) > DRAG_ANCHOR_STALE_MS) {
        dragAnchorX = event->touchX;
        dragAnchorY = event->touchY;
        dragAnchorValid = true;
        dragAxis = 0;
        dragTransitionActive = false;
        dragDirection = 0;
    }
    dragAnchorMs = now;

    const int32_t dx = (int32_t)event->touchX - (int32_t)dragAnchorX;
    const int32_t dy = (int32_t)event->touchY - (int32_t)dragAnchorY;

    if (dragAxis == 0) {
        if (abs(dx) < SCREEN_DRAG_AXIS_LOCK_PX && abs(dy) < SCREEN_DRAG_AXIS_LOCK_PX)
            return; // too early to tell which way this gesture is going
        dragAxis = (abs(dx) > abs(dy)) ? 1 : -1;
    }
    if (dragAxis < 0)
        return; // vertical: not ours, the release-time swipe still handles it

    // Frames follow the finger - dragging left pulls the next frame in from the right, dragging
    // right pulls the previous one in from the left. Deliberately the opposite of the old swipe,
    // where a left-to-right gesture advanced.
    const int8_t want = (dx < 0) ? 1 : -1;

    // The incoming frame is chosen when the transition begins and cannot be swapped mid-flight, so
    // a reversal past the anchor means abandoning this one and opening a fresh transition.
    if (dragTransitionActive && want != dragDirection) {
        ui->getUiState()->frameState = FIXED;
        ui->getUiState()->ticksSinceLastStateSwitch = 0;
        dragTransitionActive = false;
    }

    if (!dragTransitionActive && ui->getUiState()->frameState != FIXED)
        return; // something else is already transitioning - don't fight it, and don't restretch its
                // transition time on the way out

    // Re-applied every report: Screen changes the target framerate on its own as the frame state
    // changes, and ticksPerTransition is derived from it - so pin both together to keep the tick
    // count that the progress below is scaled against predictable.
    ui->setTargetFPS(SCREEN_TRANSITION_FRAMERATE);
    ui->setTimePerTransition(SCREEN_DRAG_HOLD_TIME);
    sTransitionTicks = SCREEN_DRAG_TICKS;

    if (!dragTransitionActive) {
        // Point the direction at where we are going before opening the transition.
        // OLEDDisplayUi::nextFrame() fills transitionFrameTarget from getNextFrameNumber(),
        // which reads frameTransitionDirection - and only sets that field afterwards. A
        // transition opened straight after one going the other way (a spring-back, or a finger
        // reversing past the anchor, both of which land here with the old direction still set)
        // therefore targeted the frame on the wrong side. tick() recomputes it correctly when
        // the transition completes, so the frame itself landed right; it was everything reading
        // transitionFrameTarget mid-flight - the navigation bar especially - that was one out
        // for the length of the gesture and then snapped straight.
        ui->getUiState()->frameTransitionDirection = want;
        if (want > 0)
            ui->nextFrame();
        else
            ui->previousFrame();
        dragDirection = want;
        dragTransitionActive = true;
    }

    float progress = (frameWidth > 0) ? ((float)abs(dx) / (float)frameWidth) : 0.0f;
    if (progress > 0.999f)
        progress = 0.999f; // 1.0 would let tick() complete the transition out from under the finger
    ui->getUiState()->ticksSinceLastStateSwitch = (uint16_t)(progress * SCREEN_DRAG_TICKS);
}

// Finger lifted: settle on the new frame or spring back to the old one.
static void screenDragEnd(OLEDDisplayUi *ui, const InputEvent *event, int16_t frameWidth)
{
    const int32_t dx = (int32_t)event->touchX - (int32_t)dragAnchorX;
    const bool wasDriving = dragTransitionActive;

    dragAnchorValid = false;
    dragAxis = 0;
    dragTransitionActive = false;
    dragDirection = 0;

    if (!wasDriving)
        return; // never claimed this gesture (too short, or vertical) - leave it entirely alone

    float progress = (frameWidth > 0) ? ((float)abs(dx) / (float)frameWidth) : 0.0f;
    ui->setTargetFPS(SCREEN_TRANSITION_FRAMERATE);
    ui->setTimePerTransition(SCREEN_TOUCH_TRANSITION_TIME);

    if (progress >= SCREEN_DRAG_COMMIT_FRACTION || abs(dx) > SCREEN_DRAG_COMMIT_PX) {
        // Carry on from where the finger left off rather than restarting the slide.
        const uint16_t ticks = SCREEN_TOUCH_TRANSITION_TIME / SCREEN_TRANSITION_UPDATE_INTERVAL;
        sTransitionTicks = ticks;
        if (progress > 0.999f)
            progress = 0.999f;
        ui->getUiState()->ticksSinceLastStateSwitch = (uint16_t)(progress * ticks);
    } else {
        // Not far enough. currentFrame never advanced, so returning to FIXED is the whole snap-back
        // - the library only ever drives a transition forwards, so there is no reverse animation to
        // run and this lands immediately.
        ui->getUiState()->frameState = FIXED;
        ui->getUiState()->ticksSinceLastStateSwitch = 0;
    }
}

#if BASEUI_HAS_MAP
// ---- Finger-tracked map panning ---------------------------------------------------------------
//
// Pan Mode moves the map with the finger instead of stepping a fixed fraction of the view per
// classified swipe. Unlike the frame transitions above this never commits to an axis: panning is
// two-dimensional, so both components of every drag report are used.
//
// Only the delta between consecutive reports is applied, never the offset from where the finger
// landed. That keeps the map tracking the finger exactly even though the first report already
// arrives some pixels into the gesture (TOUCH_DRAG_START_THRESHOLD), which an absolute offset
// would show up as a jump on the first move.
static bool mapPanAnchorValid = false;
static uint16_t mapPanLastX = 0;
static uint16_t mapPanLastY = 0;
static uint32_t mapPanLastMs = 0;

static void mapPanDragUpdate(const InputEvent *event)
{
    const uint32_t now = millis();
    // Same staleness reasoning as the frame drag above - a gesture can end somewhere we never see.
    if (!mapPanAnchorValid || (now - mapPanLastMs) > DRAG_ANCHOR_STALE_MS) {
        mapPanAnchorValid = true;
        mapPanLastX = event->touchX;
        mapPanLastY = event->touchY;
        mapPanLastMs = now;
        return; // this report only establishes where the finger currently is
    }

    const float dx = (float)((int32_t)event->touchX - (int32_t)mapPanLastX);
    const float dy = (float)((int32_t)event->touchY - (int32_t)mapPanLastY);
    mapPanLastX = event->touchX;
    mapPanLastY = event->touchY;
    mapPanLastMs = now;

    graphics::MapRenderer::panByFingerDelta(dx, dy);
}

static void mapPanDragEnd()
{
    mapPanAnchorValid = false;
}
#endif // BASEUI_HAS_MAP

// ---- Finger-tracked list scrolling ------------------------------------------------------------
//
// Unlike the map, a scrolling list shares its frame with normal left/right paging, so this has to
// commit to an axis exactly as screenDragUpdate() does and claim only the vertical half. The two
// are complementary: a drag locked vertical here is one screenDragUpdate() would drop anyway.
// One tracker per list, so a gesture begun on one frame is never continued by the next.
struct ListScrollDrag {
    bool anchorValid = false;
    uint16_t anchorX = 0;
    uint16_t anchorY = 0;
    uint16_t lastY = 0;
    uint32_t lastMs = 0;
    int8_t axis = 0; // 0 undecided, 1 vertical (ours), -1 horizontal (not ours)

    // Returns true if this report belongs to the list, false to leave it for the frame transition.
    bool update(const InputEvent *event, void (*scrollBy)(float))
    {
        const uint32_t now = millis();
        if (!anchorValid || (now - lastMs) > DRAG_ANCHOR_STALE_MS) {
            anchorValid = true;
            anchorX = event->touchX;
            anchorY = event->touchY;
            lastY = event->touchY;
            lastMs = now;
            axis = 0;
            return false; // this report only establishes where the finger started
        }
        lastMs = now;

        if (axis == 0) {
            const int32_t dx = (int32_t)event->touchX - (int32_t)anchorX;
            const int32_t dy = (int32_t)event->touchY - (int32_t)anchorY;
            if (abs(dx) < SCREEN_DRAG_AXIS_LOCK_PX && abs(dy) < SCREEN_DRAG_AXIS_LOCK_PX)
                return false; // too early to tell which way this gesture is going
            axis = (abs(dy) > abs(dx)) ? 1 : -1;
        }
        if (axis < 0)
            return false; // horizontal: the frame transition owns it

        const float dy = (float)((int32_t)event->touchY - (int32_t)lastY);
        lastY = event->touchY;
        scrollBy(dy);
        return true;
    }

    bool end()
    {
        const bool claimed = anchorValid && axis > 0;
        anchorValid = false;
        axis = 0;
        return claimed;
    }

    // Still steering, so runOnce() must not demote the framerate out from under the gesture.
    bool steering(uint32_t now) const { return anchorValid && (now - lastMs) <= DRAG_ANCHOR_STALE_MS; }
};

static ListScrollDrag messageScrollDrag;
static ListScrollDrag waypointScrollDrag;

// A drag that starts on the message screen's tab strip scrolls the strip sideways, and nothing else.
struct TabStripDrag {
    bool active = false;
    uint16_t lastX = 0;
    uint32_t lastMs = 0;

    bool steering(uint32_t now) const { return active && (now - lastMs) <= DRAG_ANCHOR_STALE_MS; }
};
static TabStripDrag tabStripDrag;
static ListScrollDrag menuScrollDrag;
// The last menu gesture was a finger scroll, so the swipe classified from its release must not step too.
static bool menuSwipeFollowsDrag = false;

// True while a finger is steering something that owns the framerate - a frame transition, a map
// pan, or the message list. runOnce() uses this to leave the framerate alone mid-gesture.
//
// Deliberately derived from how recently a drag report arrived, rather than from a flag set on drag
// start and cleared on drag end. A gesture can end somewhere we never see - a module can begin
// intercepting input mid-drag, which is why the anchors already carry a staleness timeout - and a
// flag left stuck true would pin the screen at the transition framerate indefinitely. That is a
// battery leak rather than a cosmetic bug, so this self-heals instead.
static bool screenDragOwnsFramerate()
{
    const uint32_t now = millis();
    if (dragAnchorValid && (now - dragAnchorMs) <= DRAG_ANCHOR_STALE_MS)
        return true;
#if BASEUI_HAS_MAP
    // Panning never starts a frame transition, so frameState stays FIXED for the whole gesture and
    // the demote in runOnce() would otherwise fire on every single drag report - dropping the
    // framerate to idle between one report and the next.
    if (mapPanAnchorValid && (now - mapPanLastMs) <= DRAG_ANCHOR_STALE_MS)
        return true;
#endif
    // Scrolling a list starts no transition either, so it needs the same protection.
    if (messageScrollDrag.steering(now) || waypointScrollDrag.steering(now) || menuScrollDrag.steering(now) ||
        tabStripDrag.steering(now))
        return true;
    // As does the emote picker's grid, whose drag is driven from inside CannedMessageModule -
    // a module sees input before the screen does, so that one cannot live here with the rest.
    if (isEmoteScrollFingerSteering())
        return true;
    // Same for the on-screen keyboard's horizontal pan, which is driven from the same module.
    if (isKeyboardPanFingerSteering())
        return true;
    return false;
}
#endif // BASEUI_HAS_TOUCH_DRAG

#if BASEUI_SELECT_LONG_SLEEPS
// Longer than TrackballInterruptBase::LONG_PRESS_REPEAT_INTERVAL, so every repeat of one hold falls
// inside it and only a genuinely new press falls outside.
static constexpr uint32_t kSelectLongPressGapMs = 700;
#endif

#if BASEUI_LOCKSCREEN
// One backlight step per ~60Hz tick. runOnce() drops to IDLE_FRAMERATE once the frame is fixed,
// so the ramp asks to be called back itself rather than riding the frame rate.
static constexpr uint32_t kLockFadeStepMs = 16;
// The hold has to land this soon after the tap. Covers the gap between presses plus the keypad's own ~700ms hold.
static constexpr uint32_t kLockGestureWindowMs = 2000;
// Both dots stay filled this long before the unlock, so the second one is seen to fill.
static constexpr uint32_t kLockUnlockBeatMs = 250;

void Screen::setPanelBrightness(uint8_t level)
{
#if (defined(ST7789_CS) && !defined(M5STACK)) || defined(TFT_NV3031B)
    static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(level, true);
#else
    (void)level; // no brightness control: the lockscreen simply appears and disappears
#endif
}

void Screen::clearLockscreenState()
{
    lockPhase = LockPhase::None;
    lockUnlockStep = 0;
#if BASEUI_NATIVE_RGB565
    static_cast<TFTDisplay *>(dispdev)->setCanvasOverride(false);
#endif
}

void Screen::armLockscreen()
{
    lockPhase = LockPhase::FadeIn;
    lockPhaseStartedMs = millis();
    lockReturnFrame = ui->getUiState()->currentFrame;
    lockDeferredFocus = FOCUS_PRESERVE;
    setPanelBrightness(0);
#if BASEUI_NATIVE_RGB565
    static_cast<TFTDisplay *>(dispdev)->setCanvasOverride(true, TFTPalette::Black);
#endif

    // Its own frame array, so an alert the screen slept on is still there to return to.
    static FrameCallback lockscreenFrames[] = {drawLockscreenFrame};
    showingNormalScreen = false;
    NotificationRenderer::pauseBanner = true;
    ui->setOverlays(NULL, 0); // no nav bar over the lock; setFrames() puts it back on unlock
    setFrameImmediateDraw(lockscreenFrames);
}

void Screen::handleUnlock()
{
    clearLockscreenState();
    setPanelBrightness(brightness);
    NotificationRenderer::pauseBanner = false;
    // setFrames() takes FOCUS_PRESERVE from the live frame index, which the lock's one-frame set
    // reset to 0 - so put the real frameset and index back before asking it to rebuild.
    ui->setFrames(normalFrames, framesetInfo.frameCount);
    ui->switchToFrame(lockReturnFrame);
    setFrames(lockDeferredFocus);
    lockDeferredFocus = FOCUS_PRESERVE;
    setFastFramerate();
}

bool Screen::tickLockscreen()
{
    if (lockPhase == LockPhase::None)
        return false;

    if (lockUnlockStep == 2 && Throttle::hasElapsed(lockStepAtMs, kLockUnlockBeatMs)) {
        unlockScreen();
        return true;
    }
    if (lockUnlockStep == 1 && Throttle::hasElapsed(lockStepAtMs, kLockGestureWindowMs)) {
        lockUnlockStep = 0; // the hold never came; empty the first dot again
        setFastFramerate();
    }

    const uint32_t elapsed = millis() - lockPhaseStartedMs;
    switch (lockPhase) {
    case LockPhase::FadeIn:
        if (elapsed >= BASEUI_LOCKSCREEN_FADE_MS) {
            setPanelBrightness(brightness);
            lockPhase = LockPhase::Held;
            lockPhaseStartedMs = millis();
        } else {
            setPanelBrightness((uint8_t)((uint32_t)brightness * elapsed / BASEUI_LOCKSCREEN_FADE_MS));
        }
        break;
    case LockPhase::Held:
        if (elapsed >= BASEUI_LOCKSCREEN_TIMEOUT_MS) {
            lockPhase = LockPhase::FadeOut;
            lockPhaseStartedMs = millis();
        }
        break;
    case LockPhase::FadeOut:
        if (elapsed >= BASEUI_LOCKSCREEN_FADE_MS) {
            clearLockscreenState();
            // PowerFSM stays in ON; its stateON self-transition on EVENT_INPUT wakes us again.
            setOn(false);
            return false;
        }
        setPanelBrightness((uint8_t)((uint32_t)brightness * (BASEUI_LOCKSCREEN_FADE_MS - elapsed) / BASEUI_LOCKSCREEN_FADE_MS));
        break;
    default:
        break;
    }
    return true;
}
#endif // BASEUI_LOCKSCREEN

bool Screen::screenOffForAtLeast(uint32_t ms) const
{
    return useDisplay && !screenOn && Throttle::hasElapsed(screenOffAtMs, ms);
}

bool Screen::isLockscreenShowing() const
{
#if BASEUI_LOCKSCREEN
    // Gates all input, so like the boot splash it must never stick: a dark panel means no lock.
    return useDisplay && screenOn && lockPhase != LockPhase::None;
#else
    return false;
#endif
}

void Screen::extendLockscreen()
{
#if BASEUI_LOCKSCREEN
    if (lockPhase == LockPhase::None || lockPhase == LockPhase::FadeIn)
        return;
    lockPhase = LockPhase::Held;
    lockPhaseStartedMs = millis();
    setPanelBrightness(brightness); // a press caught mid-fade-out brings the panel straight back
#endif
}

uint8_t Screen::getLockUnlockStep() const
{
#if BASEUI_LOCKSCREEN
    return lockUnlockStep;
#else
    return 0;
#endif
}

void Screen::lockscreenInput(const InputEvent &ev)
{
#if BASEUI_LOCKSCREEN
    if (lockPhase == LockPhase::None || lockUnlockStep == 2) // unlocking already; tickLockscreen() finishes it
        return;
    extendLockscreen();

    // Touch reports a tap as USER_PRESS and a press-and-hold as SELECT; a finger sliding about is neither.
    const bool touch = inputEventIsTouch(&ev);
    if (touch && (ev.inputEvent == INPUT_BROKER_TOUCH_DRAG || ev.inputEvent == INPUT_BROKER_TOUCH_DRAG_END))
        return;
    const input_broker_event tap = touch ? INPUT_BROKER_USER_PRESS : INPUT_BROKER_SELECT;
    const input_broker_event hold = touch ? INPUT_BROKER_SELECT : INPUT_BROKER_SELECT_LONG;

    const uint8_t before = lockUnlockStep;
    const bool tapLive = lockUnlockStep == 1 && !Throttle::hasElapsed(lockStepAtMs, kLockGestureWindowMs);
    if (ev.inputEvent == tap) {
        lockUnlockStep = 1; // a tap; a repeat tap restarts the window from itself
        lockStepAtMs = millis();
    } else if (ev.inputEvent == hold && tapLive) {
        lockUnlockStep = 2;
        lockStepAtMs = millis();
#if BASEUI_SELECT_LONG_SLEEPS
        // This press never reaches handleInputEvent (InputBroker hands it here instead), but its repeats
        // will once the lock is gone - so stamp it here as well, and they read as the same hold.
        lastSelectLongMs = lockStepAtMs;
#endif
    } else {
        lockUnlockStep = 0; // a lone hold, or any other key, resets the gesture
    }
    if (lockUnlockStep != before)
        setFastFramerate();
#else
    (void)ev;
#endif
}

void Screen::unlockScreen()
{
#if BASEUI_LOCKSCREEN
    if (lockPhase == LockPhase::None)
        return;
    lockPhase = LockPhase::None; // stops the fade now; the queued command restores the frames
    enqueueCmd(ScreenCmd{.cmd = Cmd::UNLOCK_SCREEN});
#endif
}

bool Screen::isShowingBootScreen() const
{
    // This gates all input, so it must never stick: no display means no splash, and the splash's own duration
    // caps it even if runOnce() never runs far enough to clear the flag.
    return useDisplay && showingBootScreen && !Throttle::hasElapsed(serialSinceMsec, logo_timeout);
}

void Screen::applyQuarterTurns()
{
#if HAS_SCREEN_AUTO_ROTATE && USE_TFTDISPLAY
    const int8_t turns = pendingQuarterTurns.exchange(-1);
    if (turns < 0)
        return;
    auto *tft = static_cast<TFTDisplay *>(dispdev);
    if (tft->getQuarterTurns() == turns)
        return;
    tft->setQuarterTurns(turns);
    displayWidth = dispdev->width();
    displayHeight = dispdev->height();
    graphics::currentResolution = graphics::determineScreenResolution(displayHeight, displayWidth);
    // Messages are wrapped to the old width
    graphics::MessageRenderer::clearMessageCache();
#if HAS_TOUCHSCREEN
    // A finger down during the turn moved between frames: no swipe from it
    if (touchScreenImpl1)
        touchScreenImpl1->ignoreCurrentContact();
#endif
    setFastFramerate();
#endif
}

int32_t Screen::runOnce()
{
    // How long the last frame took. Read below to pace this thread; the destructor updates it after
    // the return value has been computed, so what is read is always the previous frame's cost.
    static uint32_t sLastFrameMs = 0;
    struct FrameTimer {
        uint32_t start = millis();
        uint32_t *out;
        explicit FrameTimer(uint32_t *o) : out(o) {}
        ~FrameTimer() { *out = millis() - start; }
    } frameTimer(&sLastFrameMs);

#ifdef UI_PERF_DEBUG
    // How often the scheduler actually gets here, against how often we ask it to. Paired with the
    // frame count TFTDisplay reports, this separates "nothing is calling us" from "we are called
    // but OLEDDisplayUi::update() declines to redraw" - the two have nothing in common as fixes.
    static uint32_t sBusyMs = 0;
    // Time spent inside runOnce, which is where the frame callbacks actually draw. TFTDisplay's own
    // counter starts after spiLock is taken - i.e. after all the drawing - so it reports the push and
    // conversion only. The difference between the two is the cost of building the frame, and on a large
    // panel that is the part worth knowing about.
    struct BusyTimer {
        uint32_t start;
        uint32_t *acc;
        explicit BusyTimer(uint32_t *a) : start(millis()), acc(a) {}
        ~BusyTimer() { *acc += millis() - start; }
    } busyTimer(&sBusyMs);
    {
        static uint32_t calls = 0, lastReportMs = 0;
        calls++;
        const uint32_t now = millis();
        if (now - lastReportMs >= 1000) {
            LOG_INFO("Screen::runOnce: %u calls in %u ms, %u ms busy, targetFps=%u frameState=%d", (unsigned)calls,
                     (unsigned)(now - lastReportMs), (unsigned)sBusyMs, (unsigned)targetFramerate,
                     (int)ui->getUiState()->frameState);
            calls = 0;
            sBusyMs = 0;
            lastReportMs = now;
        }
    }
#endif

    // If we don't have a screen, don't ever spend any CPU for us.
    if (!useDisplay) {
        textMessageFrameShown = false;
        enabled = false;
        return RUN_SAME;
    }

    if (displayHeight == 0) {
        displayHeight = dispdev->getHeight();
    }

    // Detect frame transitions and clear message cache when leaving text message screen
    {
        static int8_t lastFrameIndex = -1;
        int8_t currentFrameIndex = ui->getUiState()->currentFrame;
        int8_t textMsgIndex = framesetInfo.positions.textMessage;

        if (lastFrameIndex != -1 && currentFrameIndex != lastFrameIndex) {

            if (lastFrameIndex == textMsgIndex && currentFrameIndex != textMsgIndex) {
                graphics::MessageRenderer::clearMessageCache();
            }
        }

        lastFrameIndex = currentFrameIndex;
    }

    // Map searches and the saved-destinations read finish on the fetch task. Polled here, before queued menus open, so
    // the menu they queue is not cleared by a menu switch already under way, and a frozen map is no obstacle.
#if BASEUI_MAP_ADDRESS_SEARCH
    MapNavigation::pollAddressSearch();
    MapNavigation::pollAddressSuggestions();
#endif
#if BASEUI_MAP_ROUTING
    MapNavigation::pollSavedRoutes();
#endif
#if HAS_SCREEN_AUTO_ROTATE && USE_TFTDISPLAY
    applyQuarterTurns();
#endif

    menuHandler::handleMenuSwitch(dispdev);

    // Show boot screen for first logo_timeout seconds, then switch to normal operation.
    // serialSinceMsec adjusts for additional serial wait time during nRF52 bootup
    if (showingBootScreen && Throttle::hasElapsed(serialSinceMsec, logo_timeout)) {
        LOG_INFO("Done with boot screen");
        stopBootScreen();
        showingBootScreen = false;
    }

#ifdef USERPREFS_OEM_TEXT
    static bool showingOEMBootScreen = true;
    if (showingOEMBootScreen && Throttle::hasElapsed(serialSinceMsec, logo_timeout / 2)) {
        LOG_INFO("Switch to OEM screen...");
        // Change frames.
        static FrameCallback bootOEMFrames[] = {graphics::UIRenderer::drawOEMBootScreen};
        static const int bootOEMFrameCount = sizeof(bootOEMFrames) / sizeof(bootOEMFrames[0]);
        ui->setFrames(bootOEMFrames, bootOEMFrameCount);
        updateUiFrame(ui);
#ifndef USE_EINK
        updateUiFrame(ui);
#endif
        showingOEMBootScreen = false;
    }
#endif

#ifndef DISABLE_WELCOME_UNSET
    bool suppressRegionOnboard = false;
#ifdef MESHTASTIC_LOCKDOWN
    // While lockdown is active and storage is still locked, config.lora.region
    // is a deliberate UNSET placeholder - the real region lives in encrypted
    // storage and is restored on unlock (see NodeDB's locked-boot path). Don't
    // pop the region picker over the lock screen: it would trap input, and the
    // operator can't set a region until they unlock anyway.
    suppressRegionOnboard = meshtastic_security::shouldRedactDisplay();
#endif
    if (!suppressRegionOnboard && !NotificationRenderer::isOverlayBannerShowing() &&
        config.lora.region == meshtastic_Config_LoRaConfig_RegionCode_UNSET) {
#if defined(OLED_TINY)
        menuHandler::LoraRegionPicker();
#else
        menuHandler::OnboardMessage();
#endif
    }
#endif
    if (!NotificationRenderer::isOverlayBannerShowing() && rebootAtMsec != 0 && !suppressRebootBanner) {
        showSimpleBanner("Rebooting...", 0);
    }

    // Process incoming commands.
    for (;;) {
        ScreenCmd cmd;
        if (!cmdQueue.dequeue(&cmd, 0)) {
            break;
        }
        switch (cmd.cmd) {
        case Cmd::SET_ON:
            handleSetOn(true);
            break;
        case Cmd::SET_OFF:
            handleSetOn(false);
            break;
        case Cmd::ON_PRESS:
            if (NotificationRenderer::current_notification_type != notificationTypeEnum::text_input) {
                showFrame(FrameDirection::NEXT);
            }
            break;
        case Cmd::SHOW_PREV_FRAME:
            if (NotificationRenderer::current_notification_type != notificationTypeEnum::text_input) {
                showFrame(FrameDirection::PREVIOUS);
            }
            break;
        case Cmd::SHOW_NEXT_FRAME:
            if (NotificationRenderer::current_notification_type != notificationTypeEnum::text_input) {
                showFrame(FrameDirection::NEXT);
            }
            break;
        case Cmd::START_ALERT_FRAME: {
            showingBootScreen = false; // this should avoid the edge case where an alert triggers before the boot screen goes away
            showingNormalScreen = false;
            NotificationRenderer::pauseBanner = true;
            alertFrames[0] = alertFrame;
#ifdef USE_EINK
            EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Use fast-refresh for next frame, no skip please
            EINK_ADD_FRAMEFLAG(dispdev, BLOCKING);    // Edge case: if this frame is promoted to COSMETIC, wait for update
            handleSetOn(true); // Ensure power-on to receive deep-sleep screensaver (PowerFSM should handle?)
#endif
            setFrameImmediateDraw(alertFrames);
            break;
        }
        case Cmd::START_FIRMWARE_UPDATE_SCREEN:
            handleStartFirmwareUpdateScreen();
            break;
        case Cmd::STOP_ALERT_FRAME:
            // Cleared even while a module holds the screen: START_ALERT_FRAME set it and nothing
            // else would, so swallowing it here would leave banners suppressed for good.
            NotificationRenderer::pauseBanner = false;
            if (hasModalModule())
                break; // only the owning module may take the screen back off its own frame
            // Return from one-off alert mode back to regular frames.
            if (!showingNormalScreen && NotificationRenderer::current_notification_type != notificationTypeEnum::text_input) {
                setFrames(alertReturnFocus);
            }
            alertReturnFocus = FOCUS_DEFAULT;
            break;
        case Cmd::STOP_BOOT_SCREEN:
            EINK_ADD_FRAMEFLAG(dispdev, COSMETIC); // E-Ink: Explicitly use full-refresh for next frame
            if (NotificationRenderer::current_notification_type != notificationTypeEnum::text_input) {
                setFrames();
            }
            break;
        case Cmd::UNLOCK_SCREEN:
#if BASEUI_LOCKSCREEN
            handleUnlock();
#endif
            break;
        case Cmd::NOOP:
            break;
        default:
            LOG_ERROR("Invalid screen cmd");
        }
    }

#if BASEUI_LOCKSCREEN
    // May turn the screen off, so it has to run before the check below rather than after it.
    const bool lockOwnsPanel = tickLockscreen();
#endif

    if (!screenOn) { // If we didn't just wake and the screen is still off, then
                     // stop updating until it is on again
#ifdef MESHTASTIC_LOCKDOWN
        // the last committed frame may predate the lock
        if (!meshtastic_security::shouldRedactDisplay())
#endif
            screenMirrorCapture(); // a request while off still gets the last committed frame
        textMessageFrameShown = false;
        enabled = false;
        return 0;
    }

    // this must be before the frameState == FIXED check, because we always
    // want to draw at least one FIXED frame before doing forceDisplay
    updateUiFrame(ui);

    // Switch to a low framerate (to save CPU) when we are not in transition
    // but we should only call setTargetFPS when framestate changes, because
    // otherwise that breaks animations.

    uint32_t desiredFramerate = IDLE_FRAMERATE;
#if HAS_GPS && !defined(USE_EINK)
    if (showingNormalScreen && hasCompass) {
        const uint8_t currentFrame = ui->getUiState()->currentFrame;
        if ((framesetInfo.positions.gps != 255 && currentFrame == framesetInfo.positions.gps) ||
            (framesetInfo.positions.waypoint != 255 && currentFrame == framesetInfo.positions.waypoint) ||
            (framesetInfo.positions.firstFavorite != 255 && currentFrame >= framesetInfo.positions.firstFavorite &&
             currentFrame <= framesetInfo.positions.lastFavorite)) {
            desiredFramerate = COMPASS_ACTIVE_FRAMERATE;
        }
    }
#endif

#if BASEUI_HAS_MAP
    // Navigating with Follow Me on, the map turns with the compass and moves with every fix: at the idle rate it
    // would lag each of them by up to a second and then jump.
    if (showingNormalScreen && framesetInfo.positions.map != 255 &&
        ui->getUiState()->currentFrame == framesetInfo.positions.map && graphics::MapRenderer::wantsLiveFramerate())
        desiredFramerate = MAP_LIVE_FRAMERATE;
#endif

    // An interactive overlay - a banner, a menu, a picker, text entry - has to animate and answer keys,
    // not repaint once a second. showOverlayBanner() raises the UI object's own FPS, but it is this
    // function's return value that paces the screen thread, so without this the thread still sleeps a
    // full IDLE_FRAMERATE second between iterations and every menu feels a beat behind.
    if (NotificationRenderer::current_notification_type != notificationTypeEnum::none)
        desiredFramerate = SCREEN_TRANSITION_FRAMERATE;

#if BASEUI_MAP_ONSCREEN_CONTROLS
    // A tapped map control is drawn inverted for a moment. Holding the framerate up for that long is what
    // makes the frame that clears it happen: the reset below drops straight back to IDLE_FRAMERATE once
    // the frame is FIXED, so the icon would sit in its pressed state until the next idle redraw a second
    // later - and for a latched control, which only takes its inverted state after the flash, that looks
    // like the toggle did nothing at all.
    if (showingNormalScreen && framesetInfo.positions.map != 255 &&
        ui->getUiState()->currentFrame == framesetInfo.positions.map && graphics::MapRenderer::controlFlashActive())
        desiredFramerate = SCREEN_TRANSITION_FRAMERATE;
#endif

#if BASEUI_HAS_TOUCH_DRAG
    // A finger steering a transition owns the framerate. Without this the reset below fires during
    // the first few pixels of a drag - before SCREEN_DRAG_AXIS_LOCK_PX commits an axis there is no
    // transition yet, so frameState is still FIXED - and it does more than slow the thread down:
    // it calls setTargetFPS(), which OLEDDisplayUi turns into updateInterval, so update() then
    // refuses to redraw at all until a full second has passed.
    const bool dragOwnsFramerate = screenDragOwnsFramerate();
#else
    const bool dragOwnsFramerate = false;
#endif

    if (targetFramerate != desiredFramerate && ui->getUiState()->frameState == FIXED && !dragOwnsFramerate) {
        // oldFrameState = ui->getUiState()->frameState;
        targetFramerate = desiredFramerate;

        ui->setTargetFPS(targetFramerate);
        forceDisplay();
    }

    // While showing the bootscreen or Bluetooth pair screen all of our
    // standard screen switching is stopped.
    if (showingNormalScreen) {
        // standard screen loop handling here
        if (config.display.auto_screen_carousel_secs > 0 && !hasModalModule() &&
            NotificationRenderer::current_notification_type != notificationTypeEnum::text_input &&
            !Throttle::isWithinTimespanMs(lastScreenTransition, config.display.auto_screen_carousel_secs * 1000)) {

            // If an E-Ink display struggles with fast refresh, force carousel to use full refresh instead
            // Carousel is potentially a major source of E-Ink display wear
            // (NicheGraphics BaseUI variants leave this to the shared DisplayHealth model instead)
#if !defined(EINK_BACKGROUND_USES_FAST) && !defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS)
            EINK_ADD_FRAMEFLAG(dispdev, COSMETIC);
#endif

            LOG_DEBUG("LastScreenTransition exceeded %ums, next frame", (millis() - lastScreenTransition));
            handleOnPress();
        }
    }

    textMessageFrameShown = showingNormalScreen && framesetInfo.positions.textMessage != 255 && ui &&
                            ui->getUiState()->currentFrame == framesetInfo.positions.textMessage;

    // LOG_DEBUG("want fps %d, fixed=%d", targetFramerate,
    // ui->getUiState()->frameState); If we are scrolling we need to be called
    // soon, otherwise just 1 fps (to save CPU) We also ask to be called twice
    // as fast as we really need so that any rounding errors still result with
    // the correct framerate
#if BASEUI_LOCKSCREEN
    // The block above drops to IDLE_FRAMERATE once the frame is fixed, which is far too slow to
    // ramp the backlight and would overshoot the unlock deadline by up to a second.
    if (lockOwnsPanel)
        return lockPhase == LockPhase::Held ? 100 : (int32_t)kLockFadeStepMs;
#endif

#if SCREEN_ANIMATE_FRAME_NAV
    // Mid-transition, wake when the next frame is due - not a full interval after this one finished.
    if (ui->getUiState()->frameState == IN_TRANSITION) {
        const uint32_t sinceFrame = millis() - static_cast<uint32_t>(ui->getUiState()->lastUpdate);
        const uint32_t interval = 1000 / targetFramerate;
        return sinceFrame >= interval ? 0 : static_cast<int32_t>(interval - sinceFrame);
    }
#endif
    // Never ask to be run again sooner than the last frame took. ThreadController::runOrDelay() stamps
    // millis() once per pass and then walks its threads in order, so a thread that overruns its own
    // interval is due again the moment the pass ends - and every thread behind it, the touch panel
    // included, gets exactly one run per frame however short an interval it asked for. At half a second
    // a frame that starved the panel to roughly one sample per gesture, which is no gesture at all: the
    // swipe never tracked, whatever the redraw after it cost. Yielding for as long as the frame took
    // gives the input threads their own cadence back, at the price of halving an already slow framerate.
    const int32_t paced = (int32_t)(1000 / targetFramerate);
    return (int32_t)sLastFrameMs > paced ? (int32_t)sLastFrameMs : paced;
}

/* show a message that the SSL cert is being built
 * it is expected that this will be used during the boot phase */
void Screen::setSSLFrames()
{
    if (address_found.address) {
        // LOG_DEBUG("Show SSL frames");
        static FrameCallback sslFrames[] = {NotificationRenderer::drawSSLScreen};
        ui->setFrames(sslFrames, 1);
        updateUiFrame(ui);
    }
}

#ifdef USE_EINK
/// Determine which screensaver frame to use, then set the FrameCallback
void Screen::setScreensaverFrames(FrameCallback einkScreensaver)
{
    // Retain specified frame / overlay callback beyond scope of this method
    static FrameCallback screensaverFrame;
    static OverlayCallback screensaverOverlay;

#if (defined(HAS_EINK_ASYNCFULL) && defined(USE_EINK_DYNAMICDISPLAY)) ||                                                         \
    (defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD))
    // Join (await) a currently running async refresh, then run the post-update code.
    // Avoid skipping of screensaver frame. Would otherwise be handled by NotifiedWorkerThread.
    EINK_JOIN_ASYNCREFRESH(dispdev);
#endif

    // If: one-off screensaver frame passed as argument. Handles doDeepSleep()
    if (einkScreensaver != NULL) {
        screensaverFrame = einkScreensaver;
        ui->setFrames(&screensaverFrame, 1);

        // Hide the nav bar before the sleep / shutdown screen is rendered
        static OverlayCallback screensaverOverlays[] = {NotificationRenderer::drawBannercallback};
        ui->setOverlays(screensaverOverlays, 1);
    }

    // Else, display the usual "overlay" screensaver
    else {
        screensaverOverlay = graphics::UIRenderer::drawScreensaverOverlay;
        ui->setOverlays(&screensaverOverlay, 1);
    }

    // Request new frame, ASAP
    setFastFramerate();
    uint64_t startUpdate;
    do {
        startUpdate = millis(); // Handle impossibly unlikely corner case of a millis() overflow..
        delay(1);
        updateUiFrame(ui);
    } while (ui->getUiState()->lastUpdate < startUpdate);

#if defined(MESHTASTIC_INCLUDE_NICHE_GRAPHICS) && !defined(MESHTASTIC_INCLUDE_INKHUD)
    static_cast<NicheGraphics::BaseUIEInkDisplay *>(dispdev)->forceDisplay(0);
#elif defined(USE_EINK_PARALLELDISPLAY)
    static_cast<EInkParallelDisplay *>(dispdev)->forceDisplay(0);
#elif defined(USE_EINK) && !defined(USE_EINK_DYNAMICDISPLAY)
    // Old EInkDisplay class
    static_cast<EInkDisplay *>(dispdev)->forceDisplay(0); // Screen::forceDisplay(), but override rate-limit
#endif

    // Prepare now for next frame, shown when display wakes
    ui->setOverlays(NULL, 0);  // Clear overlay
    setFrames(FOCUS_PRESERVE); // Return to normal display updates, showing same frame as before screensaver, ideally

    // Pick a refresh method, for when display wakes
#ifdef EINK_HASQUIRK_GHOSTING
    EINK_ADD_FRAMEFLAG(dispdev, COSMETIC); // Really ugly to see ghosting from "screen paused"
#else
    EINK_ADD_FRAMEFLAG(dispdev, RESPONSIVE); // Really nice to wake screen with a fast-refresh
#endif
}
#endif

// Regenerate the normal set of frames, focusing a specific frame if requested
// Called when a frame should be added / removed, or custom frames should be cleared
// No-op on other boards, so this costs them no flash/RAM.
#if defined(OLED_COMPACT_UI)
#define PUSH_FRAME_TITLE(x) frameTitles.push_back(x)
#define CLEAR_FRAME_TITLES() frameTitles.clear()
#else
#define PUSH_FRAME_TITLE(x)
#define CLEAR_FRAME_TITLES()
#endif

void Screen::setFrames(FrameFocus focus)
{
#if BASEUI_MENU_BACKDROP
    sFramesGen++; // a menu's restore stand-in must not be written back over the rebuilt list
    if (sMenuBackdrop.valid)
        BACKDROP_PERF(rebuilt);
    sMenuBackdrop.valid = false;
#endif
    // Block setFrames calls when virtual keyboard is active to prevent overlay interference
    if (NotificationRenderer::current_notification_type == notificationTypeEnum::text_input) {
        return;
    }
#if BASEUI_LOCKSCREEN
    // The lock owns the panel, so a frame change from anywhere else waits for the unlock.
    if (isLockscreenShowing()) {
        lockDeferredFocus = focus;
        return;
    }
#endif
#if SCREEN_ANIMATE_FRAME_NAV
    navSlideRestore(); // the rebuild below rewrites normalFrames, so a slide's stand-ins go back first
#endif

    const FramesetInfo previousFramesetInfo = framesetInfo;
    uint8_t originalPosition = ui->getUiState()->currentFrame;
    uint8_t previousFrameCount = framesetInfo.frameCount;
    FramesetInfo fsi; // Location of specific frames, for applying focus parameter

    graphics::UIRenderer::rebuildFavoritedNodes();

    LOG_DEBUG("Show standard frames");
    showingNormalScreen = true;

    indicatorIcons.clear();
    CLEAR_FRAME_TITLES();

    size_t numframes = 0;

    // If we have a critical fault, show it first
    fsi.positions.fault = numframes;
    if (error_code) {
        normalFrames[numframes++] = NotificationRenderer::drawCriticalFaultFrame;
        indicatorIcons.push_back(icon_error);
        PUSH_FRAME_TITLE("Alert");
        focus = FOCUS_FAULT; // Change our "focus" parameter, to ensure we show the fault frame
    }

#if defined(DISPLAY_CLOCK_FRAME)
    if (!hiddenFrames.clock) {
        fsi.positions.clock = numframes;
#if defined(OLED_COMPACT_UI)
        normalFrames[numframes++] = graphics::ClockRenderer::drawDigitalClockFrame;
#elif defined(OLED_TINY)
        normalFrames[numframes++] = graphics::ClockRenderer::drawAnalogClockFrame;
#else
        normalFrames[numframes++] = uiconfig.is_clockface_analog ? graphics::ClockRenderer::drawAnalogClockFrame
                                                                 : graphics::ClockRenderer::drawDigitalClockFrame;
#endif
        indicatorIcons.push_back(digital_icon_clock);
        PUSH_FRAME_TITLE("Clock");
    }
#endif

    if (!hiddenFrames.home) {
        fsi.positions.home = numframes;
        normalFrames[numframes++] = graphics::UIRenderer::drawDeviceFocused;
        indicatorIcons.push_back(icon_home);
        PUSH_FRAME_TITLE("Home");
    }

#if BASEUI_HAS_GAMES
    // Games frame: always present (even with no game running), positioned directly after home.
    if (gamesModule) {
        fsi.positions.games = numframes;
        normalFrames[numframes++] = drawGamesFrame;
        indicatorIcons.push_back(joystick_small);
        PUSH_FRAME_TITLE("Games");
    }
#endif

    fsi.positions.textMessage = numframes;
    normalFrames[numframes++] = graphics::MessageRenderer::drawTextMessageFrame;
    indicatorIcons.push_back(icon_mail);
    PUSH_FRAME_TITLE("Messages");

#if !BASEUI_EINK_LAYOUT
    if (!hiddenFrames.nodelist_nodes) {
        fsi.positions.nodelist_nodes = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawDynamicListScreen_Nodes;
        indicatorIcons.push_back(icon_nodes);
        PUSH_FRAME_TITLE("Nodes");
    }
    if (!hiddenFrames.nodelist_location) {
        fsi.positions.nodelist_location = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawDynamicListScreen_Location;
        indicatorIcons.push_back(icon_list);
        PUSH_FRAME_TITLE("Node List");
    }
#endif

// Show detailed node views only on E-Ink builds
#if BASEUI_EINK_LAYOUT
    if (!hiddenFrames.nodelist_lastheard) {
        fsi.positions.nodelist_lastheard = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawLastHeardScreen;
        indicatorIcons.push_back(icon_nodes);
        PUSH_FRAME_TITLE("Nodes");
    }
    if (!hiddenFrames.nodelist_hopsignal) {
        fsi.positions.nodelist_hopsignal = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawHopSignalScreen;
        indicatorIcons.push_back(icon_signal);
        PUSH_FRAME_TITLE("Signal");
    }
    if (!hiddenFrames.nodelist_distance) {
        fsi.positions.nodelist_distance = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawDistanceScreen;
        indicatorIcons.push_back(icon_distance);
        PUSH_FRAME_TITLE("Distance");
    }
#endif
#if HAS_GPS
#if BASEUI_EINK_LAYOUT
    if (!hiddenFrames.nodelist_bearings) {
        fsi.positions.nodelist_bearings = numframes;
        normalFrames[numframes++] = graphics::NodeListRenderer::drawNodeListWithCompasses;
        indicatorIcons.push_back(icon_list);
        PUSH_FRAME_TITLE("Bearings");
    }
#endif
    if (!hiddenFrames.gps) {
        fsi.positions.gps = numframes;
        normalFrames[numframes++] = graphics::UIRenderer::drawCompassAndLocationScreen;
        indicatorIcons.push_back(icon_compass);
        PUSH_FRAME_TITLE("GPS");
    }
#endif
    // Map doesn't need local GPS - without a fix it centres on our saved location, then other nodes, then
    // the whole LoRa region. Opt-in via -DBASEUI_HAS_MAP=1, which also
    // enforces a color-TFT-or-E-Ink display and somewhere to store a basemap (see configuration.h).
#if BASEUI_HAS_MAP
    if (!hiddenFrames.map) {
        fsi.positions.map = numframes;
        normalFrames[numframes++] = graphics::MapRenderer::drawMapFrame;
        indicatorIcons.push_back(icon_map);
    }
#endif
    if (RadioLibInterface::instance && !hiddenFrames.lora) {
        fsi.positions.lora = numframes;
        normalFrames[numframes++] = graphics::DebugRenderer::drawLoRaFocused;
        indicatorIcons.push_back(icon_radio);
        PUSH_FRAME_TITLE("LoRa");
    }
    if (!hiddenFrames.system) {
        fsi.positions.system = numframes;
        normalFrames[numframes++] = graphics::DebugRenderer::drawSystemScreen;
        indicatorIcons.push_back(icon_system);
        PUSH_FRAME_TITLE("System");
    }
#if HAS_POWERBANK
    if (powerBank && powerBank->hasDetail()) {
        fsi.positions.powerBank = numframes;
#if USE_POWER_BANK_GRAPHIC_PAGE
        normalFrames[numframes++] = graphics::PowerBankPage::drawGraphicFrame;
#else
        normalFrames[numframes++] = graphics::PowerBankPage::drawFrame;
#endif
        indicatorIcons.push_back(icon_power_bank);
        PUSH_FRAME_TITLE("Power");
    }
#endif
#if !defined(DISPLAY_CLOCK_FRAME)
    if (!hiddenFrames.clock) {
        fsi.positions.clock = numframes;
#if defined(OLED_COMPACT_UI)
        normalFrames[numframes++] = graphics::ClockRenderer::drawDigitalClockFrame;
#else
        normalFrames[numframes++] = uiconfig.is_clockface_analog ? graphics::ClockRenderer::drawAnalogClockFrame
                                                                 : graphics::ClockRenderer::drawDigitalClockFrame;
#endif
        indicatorIcons.push_back(digital_icon_clock);
        PUSH_FRAME_TITLE("Clock");
    }
#endif
    if (!hiddenFrames.chirpy) {
        fsi.positions.chirpy = numframes;
        normalFrames[numframes++] = graphics::DebugRenderer::drawChirpy;
        indicatorIcons.push_back(chirpy_small);
        PUSH_FRAME_TITLE("Chirpy");
    }

#if HAS_WIFI && !defined(ARCH_PORTDUINO)
    // With the network menu, the frame shows as soon as WiFi is on, even before it has a network: that's where one
    // is picked.
    if (!hiddenFrames.wifi && (isWifiAvailable() || (BASEUI_WIFI_MANAGER && config.network.wifi_enabled))) {
        fsi.positions.wifi = numframes;
        normalFrames[numframes++] = graphics::DebugRenderer::drawFrameWiFi;
        indicatorIcons.push_back(icon_wifi);
        PUSH_FRAME_TITLE("WiFi");
    }
#endif

    // Beware of what changes you make in this code!
    // We pass numframes into GetMeshModulesWithUIFrames() which is highly important!
    // Inside of that callback, goes over to MeshModule.cpp and we run
    // modulesWithUIFrames.resize(startIndex, nullptr), to insert nullptr
    // entries until we're ready to start building the matching entries.
    // We are doing our best to keep the normalFrames vector
    // and the moduleFrames vector in lock step.
    moduleFrames = MeshModule::GetMeshModulesWithUIFrames(numframes);
    LOG_DEBUG("Show %d module frames", moduleFrames.size());

    for (auto i = moduleFrames.begin(); i != moduleFrames.end(); ++i) {
        // Draw the module frame, using the hack described above
        if (*i != nullptr) {
            normalFrames[numframes] = drawModuleFrame;

            // Check if the module being drawn has requested focus
            // We will honor this request later, if setFrames was triggered by a UIFrameEvent
            MeshModule *m = *i;
            if (m && m->isRequestingFocus())
                fsi.positions.focusedModule = numframes;
            if (m && m == waypointModule)
                fsi.positions.waypoint = numframes;

            const bool isWaypointFrame = (m && m == waypointModule);
            indicatorIcons.push_back(isWaypointFrame ? icon_waypoint : icon_module);
            PUSH_FRAME_TITLE(isWaypointFrame ? "Waypoint" : "Module");
            numframes++;
        }
    }

    LOG_DEBUG("Added modules.  numframes: %d", numframes);

    // We don't show the node info of our node (if we have it yet - we should)
    size_t numMeshNodes = nodeDB->getNumMeshNodes();
    if (numMeshNodes > 0)
        numMeshNodes--;

    if (!hiddenFrames.show_favorites) {
        // Temporary array to hold favorite node frames
        std::vector<FrameCallback> favoriteFrames;

        for (size_t i = 0; i < nodeDB->getNumMeshNodes(); i++) {
            const meshtastic_NodeInfoLite *n = nodeDB->getMeshNodeByIndex(i);
            if (n && n->num != nodeDB->getNodeNum() && nodeInfoLiteIsFavorite(n)) {
                favoriteFrames.push_back(graphics::UIRenderer::drawFavoriteNode);
            }
        }

        // Insert favorite frames *after* collecting them all
        if (!favoriteFrames.empty()) {
            fsi.positions.firstFavorite = numframes;
            for (const auto &f : favoriteFrames) {
                normalFrames[numframes++] = f;
                indicatorIcons.push_back(icon_node);
                PUSH_FRAME_TITLE("Favorite");
            }
            fsi.positions.lastFavorite = numframes - 1;
        } else {
            fsi.positions.firstFavorite = 255;
            fsi.positions.lastFavorite = 255;
        }
    }

    fsi.frameCount = numframes;   // Total framecount is used to apply FOCUS_PRESERVE
    this->frameCount = numframes; // Save frame count for use in custom overlay
    LOG_DEBUG("Finished build frames. numframes: %d", numframes);

    ui->setFrames(normalFrames, numframes);
    ui->disableAllIndicators();

    // Add overlays: frame icons and alert banner)
    static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                         NotificationRenderer::drawBannercallback};
    ui->setOverlays(overlays, 3);

    prevFrame = -1; // Force drawFavoriteNode to pick a new node (because our list just changed)

    // Focus on a specific frame, in the frame set we just created
    switch (focus) {
    case FOCUS_DEFAULT:
        ui->switchToFrame(fsi.positions.deviceFocused);
        break;
    case FOCUS_FAULT:
        ui->switchToFrame(fsi.positions.fault);
        break;
    case FOCUS_MODULE:
        // Whichever frame was marked by MeshModule::requestFocus(), if any
        // If no module requested focus, will show the first frame instead
        ui->switchToFrame(fsi.positions.focusedModule);
        break;
    case FOCUS_CLOCK:
        // Whichever frame was marked by MeshModule::requestFocus(), if any
        // If no module requested focus, will show the first frame instead
        ui->switchToFrame(fsi.positions.clock);
        break;
    case FOCUS_SYSTEM:
        ui->switchToFrame(fsi.positions.system);
        break;
    case FOCUS_MAP:
        // The map frame is opt-in per variant (BASEUI_HAS_MAP) and absent from the frameset when
        // off, so fall back rather than switching to an index that was never built.
        ui->switchToFrame(fsi.positions.map != 255 ? fsi.positions.map : fsi.positions.deviceFocused);
        break;
    case FOCUS_TEXTMESSAGE:
        ui->switchToFrame(fsi.positions.textMessage);
        break;
    case FOCUS_GPS:
        // Absent on boards without GPS, and whenever the user has hidden the frame.
        ui->switchToFrame(fsi.positions.gps != 255 ? fsi.positions.gps : fsi.positions.deviceFocused);
        break;

    case FOCUS_PRESERVE:
        if (previousFramesetInfo.positions.waypoint == 255 && fsi.positions.waypoint != 255) {
            const uint8_t target = originalPosition >= fsi.positions.waypoint ? originalPosition + 1 : originalPosition;
            ui->switchToFrame(target);
        } else if (previousFramesetInfo.positions.waypoint != 255 && fsi.positions.waypoint == 255) {
            const uint8_t target = originalPosition > previousFramesetInfo.positions.waypoint
                                       ? originalPosition - 1
                                       : std::min<uint8_t>(originalPosition, fsi.frameCount - 1);
            ui->switchToFrame(target);
        } else if (previousFrameCount > fsi.frameCount) {
            ui->switchToFrame(originalPosition - 1);
        } else if (previousFrameCount < fsi.frameCount) {
            ui->switchToFrame(originalPosition + 1);
        } else {
            ui->switchToFrame(originalPosition);
        }
        break;
    }

    // Store the info about this frameset, for future setFrames calls
    this->framesetInfo = fsi;

#ifdef USERPREFS_UI_TEST_LOG
    logFrameChange("rebuild", ui->getUiState()->currentFrame);
#endif

    setFastFramerate(); // Draw ASAP
}

void Screen::setFrameImmediateDraw(FrameCallback *drawFrames)
{
    ui->disableAllIndicators();
    ui->setFrames(drawFrames, 1);
    setFastFramerate();
}

void Screen::toggleFrameVisibility(const std::string &frameName)
{
#if !BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_nodes") {
        hiddenFrames.nodelist_nodes = !hiddenFrames.nodelist_nodes;
    }
    if (frameName == "nodelist_location") {
        hiddenFrames.nodelist_location = !hiddenFrames.nodelist_location;
    }
#endif
#if BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_lastheard") {
        hiddenFrames.nodelist_lastheard = !hiddenFrames.nodelist_lastheard;
    }
    if (frameName == "nodelist_hopsignal") {
        hiddenFrames.nodelist_hopsignal = !hiddenFrames.nodelist_hopsignal;
    }
    if (frameName == "nodelist_distance") {
        hiddenFrames.nodelist_distance = !hiddenFrames.nodelist_distance;
    }
#endif
#if HAS_GPS
#if BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_bearings") {
        hiddenFrames.nodelist_bearings = !hiddenFrames.nodelist_bearings;
    }
#endif
    if (frameName == "gps") {
        hiddenFrames.gps = !hiddenFrames.gps;
    }
#endif
    if (frameName == "map") {
        hiddenFrames.map = !hiddenFrames.map;
    }
    if (frameName == "lora") {
        hiddenFrames.lora = !hiddenFrames.lora;
    }
    if (frameName == "clock") {
        hiddenFrames.clock = !hiddenFrames.clock;
    }
    if (frameName == "show_favorites") {
        hiddenFrames.show_favorites = !hiddenFrames.show_favorites;
    }
    if (frameName == "chirpy") {
        hiddenFrames.chirpy = !hiddenFrames.chirpy;
    }

    // Save the new visibility state so it survives a reboot.
    saveFrameVisibility();
}

bool Screen::isFrameHidden(const std::string &frameName) const
{
#if !BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_nodes")
        return hiddenFrames.nodelist_nodes;
    if (frameName == "nodelist_location")
        return hiddenFrames.nodelist_location;
#endif
#if BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_lastheard")
        return hiddenFrames.nodelist_lastheard;
    if (frameName == "nodelist_hopsignal")
        return hiddenFrames.nodelist_hopsignal;
    if (frameName == "nodelist_distance")
        return hiddenFrames.nodelist_distance;
#endif
#if HAS_GPS
#if BASEUI_EINK_LAYOUT
    if (frameName == "nodelist_bearings")
        return hiddenFrames.nodelist_bearings;
#endif
    if (frameName == "gps")
        return hiddenFrames.gps;
#endif
    if (frameName == "map")
        return hiddenFrames.map;
    if (frameName == "lora")
        return hiddenFrames.lora;
    if (frameName == "clock")
        return hiddenFrames.clock;
    if (frameName == "show_favorites")
        return hiddenFrames.show_favorites;
    if (frameName == "chirpy")
        return hiddenFrames.chirpy;

    return false;
}

// ---------------------------------------------------------------------------
// Frame visibility persistence
//
// The set of hideable frames varies by build (USE_EINK, HAS_GPS, ...), so we
// serialize to a fixed bitmask where each frame name owns a permanent bit
// position. Bits for frames that don't exist in the current build are simply
// left untouched, which keeps the saved file portable across firmware variants.
// ---------------------------------------------------------------------------
namespace
{
static const char *frameVisibilityFileName = "/prefs/framevis";
constexpr uint32_t FRAMEVIS_MAGIC = 0x53495646; // "FVIS" little-endian
constexpr uint8_t FRAMEVIS_VERSION = 1;

// Permanent bit assignments. Never renumber these; only append new ones.
enum FrameVisBit : uint8_t {
    FVBIT_TEXT_MESSAGE = 0,
    FVBIT_WAYPOINT = 1,
    FVBIT_WIFI = 2,
    FVBIT_SYSTEM = 3,
    FVBIT_HOME = 4,
    FVBIT_CLOCK = 5,
    FVBIT_NODELIST_NODES = 6,
    FVBIT_NODELIST_LOCATION = 7,
    FVBIT_NODELIST_LASTHEARD = 8,
    FVBIT_NODELIST_HOPSIGNAL = 9,
    FVBIT_NODELIST_DISTANCE = 10,
    FVBIT_NODELIST_BEARINGS = 11,
    FVBIT_GPS = 12,
    FVBIT_LORA = 13,
    FVBIT_SHOW_FAVORITES = 14,
    FVBIT_CHIRPY = 15,
    FVBIT_MAP = 16,
};

struct __attribute__((packed)) FrameVisFile {
    uint32_t magic;
    uint8_t version;
    uint32_t mask;
};

inline void setBit(uint32_t &mask, uint8_t bit, bool value)
{
    if (value)
        mask |= (1UL << bit);
    else
        mask &= ~(1UL << bit);
}

inline bool getBit(uint32_t mask, uint8_t bit)
{
    return (mask & (1UL << bit)) != 0;
}
} // namespace

uint32_t Screen::packHiddenFrames() const
{
    uint32_t mask = 0;
    setBit(mask, FVBIT_TEXT_MESSAGE, hiddenFrames.textMessage);
    setBit(mask, FVBIT_WAYPOINT, hiddenFrames.waypoint);
    setBit(mask, FVBIT_WIFI, hiddenFrames.wifi);
    setBit(mask, FVBIT_SYSTEM, hiddenFrames.system);
    setBit(mask, FVBIT_HOME, hiddenFrames.home);
    setBit(mask, FVBIT_CLOCK, hiddenFrames.clock);
#if !BASEUI_EINK_LAYOUT
    setBit(mask, FVBIT_NODELIST_NODES, hiddenFrames.nodelist_nodes);
    setBit(mask, FVBIT_NODELIST_LOCATION, hiddenFrames.nodelist_location);
#endif
#if BASEUI_EINK_LAYOUT
    setBit(mask, FVBIT_NODELIST_LASTHEARD, hiddenFrames.nodelist_lastheard);
    setBit(mask, FVBIT_NODELIST_HOPSIGNAL, hiddenFrames.nodelist_hopsignal);
    setBit(mask, FVBIT_NODELIST_DISTANCE, hiddenFrames.nodelist_distance);
#endif
#if HAS_GPS
#if BASEUI_EINK_LAYOUT
    setBit(mask, FVBIT_NODELIST_BEARINGS, hiddenFrames.nodelist_bearings);
#endif
    setBit(mask, FVBIT_GPS, hiddenFrames.gps);
#endif
    setBit(mask, FVBIT_MAP, hiddenFrames.map);
    setBit(mask, FVBIT_LORA, hiddenFrames.lora);
    setBit(mask, FVBIT_SHOW_FAVORITES, hiddenFrames.show_favorites);
    setBit(mask, FVBIT_CHIRPY, hiddenFrames.chirpy);
    return mask;
}

void Screen::applyHiddenFramesMask(uint32_t mask)
{
    hiddenFrames.textMessage = getBit(mask, FVBIT_TEXT_MESSAGE);
    hiddenFrames.waypoint = getBit(mask, FVBIT_WAYPOINT);
    hiddenFrames.wifi = getBit(mask, FVBIT_WIFI);
    hiddenFrames.system = getBit(mask, FVBIT_SYSTEM);
    hiddenFrames.home = getBit(mask, FVBIT_HOME);
    hiddenFrames.clock = getBit(mask, FVBIT_CLOCK);
#if !BASEUI_EINK_LAYOUT
    hiddenFrames.nodelist_nodes = getBit(mask, FVBIT_NODELIST_NODES);
    hiddenFrames.nodelist_location = getBit(mask, FVBIT_NODELIST_LOCATION);
#endif
#if BASEUI_EINK_LAYOUT
    hiddenFrames.nodelist_lastheard = getBit(mask, FVBIT_NODELIST_LASTHEARD);
    hiddenFrames.nodelist_hopsignal = getBit(mask, FVBIT_NODELIST_HOPSIGNAL);
    hiddenFrames.nodelist_distance = getBit(mask, FVBIT_NODELIST_DISTANCE);
#endif
#if HAS_GPS
#if BASEUI_EINK_LAYOUT
    hiddenFrames.nodelist_bearings = getBit(mask, FVBIT_NODELIST_BEARINGS);
#endif
    hiddenFrames.gps = getBit(mask, FVBIT_GPS);
#endif
    hiddenFrames.map = getBit(mask, FVBIT_MAP);
    hiddenFrames.lora = getBit(mask, FVBIT_LORA);
    hiddenFrames.show_favorites = getBit(mask, FVBIT_SHOW_FAVORITES);
    hiddenFrames.chirpy = getBit(mask, FVBIT_CHIRPY);
}

bool Screen::isShowingModuleFrame(const MeshModule *m) const
{
    if (!m || !showingNormalScreen)
        return false;
    // Same effective frame drawModuleFrame() picks: mid-transition the incoming frame is the one
    // being rendered, so comparing currentFrame would report false while the module is on screen.
    const uint8_t frame = graphics::frameIndexFor(ui->getUiState(), frameCount);
    return frame < moduleFrames.size() && moduleFrames.at(frame) == m;
}

void Screen::loadFrameVisibility()
{
#ifdef FSCom
    spiLock->lock();
    auto file = FSCom.open(frameVisibilityFileName, FILE_O_READ);
    if (file) {
        FrameVisFile data{};
        bool ok = file.read((uint8_t *)&data, sizeof(data)) == sizeof(data) && data.magic == FRAMEVIS_MAGIC &&
                  data.version == FRAMEVIS_VERSION;
        file.close();
        spiLock->unlock();
        if (ok) {
            applyHiddenFramesMask(data.mask);
            LOG_INFO("Loaded frame visibility (mask 0x%08x)", data.mask);
        } else {
            LOG_WARN("Frame visibility file invalid, keeping defaults");
        }
        return;
    }
    spiLock->unlock();
    LOG_DEBUG("No saved frame visibility, using defaults");
#endif
}

void Screen::saveFrameVisibility()
{
#ifdef FSCom
    spiLock->lock();
    FSCom.mkdir("/prefs");
    if (FSCom.exists(frameVisibilityFileName))
        FSCom.remove(frameVisibilityFileName);

    auto file = FSCom.open(frameVisibilityFileName, FILE_O_WRITE);
    if (file) {
        FrameVisFile data{};
        data.magic = FRAMEVIS_MAGIC;
        data.version = FRAMEVIS_VERSION;
        data.mask = packHiddenFrames();
        file.write((uint8_t *)&data, sizeof(data));
        file.flush();
        file.close();
        LOG_INFO("Saved frame visibility (mask 0x%08x)", data.mask);
    } else {
        LOG_WARN("Failed to open %s for writing", frameVisibilityFileName);
    }
    spiLock->unlock();
#endif
}

void Screen::handleStartFirmwareUpdateScreen()
{
    LOG_DEBUG("Show firmware screen");
    showingNormalScreen = false;
    EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // E-Ink: Explicitly use fast-refresh for next frame

    static FrameCallback frames[] = {graphics::NotificationRenderer::drawFrameFirmware};
    setFrameImmediateDraw(frames);
}

void Screen::increaseBrightness()
{
#if HAS_PWM_BACKLIGHT
    graphics::backlightStepUp();
    brightness = graphics::backlightGet();
#else
    brightness = ((brightness + 62) > 254) ? brightness : (brightness + 62);
#endif
#if defined(ST7789_CS) || defined(TFT_NV3031B)
    // run the setDisplayBrightness function. This works on t-decks
    static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(brightness);
#endif

    /* TO DO: add little popup in center of screen saying what brightness level it is set to*/
}

void Screen::applyBrightness(uint8_t level)
{
    brightness = level;
#if HAS_PWM_BACKLIGHT
    graphics::backlightSet(brightness);
#elif defined(HELTEC_MESH_NODE_T114) || defined(HELTEC_VISION_MASTER_T190)
    analogWrite(VTFT_LEDA, brightness);
#elif defined(ST7789_CS) || defined(ST7796_CS) || defined(TFT_NV3031B)
    static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(brightness);
#elif defined(USE_OLED) || defined(USE_SSD1306) || defined(USE_SH1106) || defined(USE_SH1107) || defined(USE_SPISSD1306)
    dispdev->setBrightness(brightness);
#endif
}

void Screen::decreaseBrightness()
{
#if HAS_PWM_BACKLIGHT
    graphics::backlightStepDown();
    brightness = graphics::backlightGet();
#else
    brightness = (brightness < 70) ? brightness : (brightness - 62);
#endif
#if defined(ST7789_CS) || defined(TFT_NV3031B)
    static_cast<TFTDisplay *>(dispdev)->setDisplayBrightness(brightness);
#endif

    /* TO DO: add little popup in center of screen saying what brightness level it is set to*/
}

void Screen::handleOnPress()
{
    // If screen was off, just wake it, otherwise advance to next frame
    // If we are in a transition, the press must have bounced, drop it.
    if (ui->getUiState()->frameState == FIXED) {
#if BASEUI_HAS_TOUCH_DRAG || SCREEN_ANIMATE_FRAME_NAV
        // Only reached by the auto-carousel, which is nobody's gesture - snap, and don't inherit an
        // animated transition time left behind by the last touch event or arrow press.
        ui->setTimePerTransition(0);
        sTransitionTicks = 0;
#endif
        ui->nextFrame();
        lastScreenTransition = millis();
        setFastFramerate();
    }
}

#ifdef USERPREFS_UI_TEST_LOG
void Screen::logFrameChange(const char *reason, uint8_t targetIdx)
{
    // Reverse-map an index to a stable name string keyed off FramePositions
    // field names - so the pytest harness can assert `name=nodelist_nodes`
    // without caring about how the positions were ordered this boot.
    const auto &p = framesetInfo.positions;
    const char *name = "unknown";
    if (targetIdx == p.home)
        name = "home";
    else if (targetIdx == p.deviceFocused)
        name = "deviceFocused";
    else if (targetIdx == p.textMessage)
        name = "textMessage";
    else if (targetIdx == p.nodelist_nodes)
        name = "nodelist_nodes";
    else if (targetIdx == p.nodelist_location)
        name = "nodelist_location";
    else if (targetIdx == p.nodelist_lastheard)
        name = "nodelist_lastheard";
    else if (targetIdx == p.nodelist_hopsignal)
        name = "nodelist_hopsignal";
    else if (targetIdx == p.nodelist_distance)
        name = "nodelist_distance";
    else if (targetIdx == p.nodelist_bearings)
        name = "nodelist_bearings";
    else if (targetIdx == p.system)
        name = "system";
    else if (targetIdx == p.powerBank)
        name = "powerBank";
    else if (targetIdx == p.gps)
        name = "gps";
    else if (targetIdx == p.lora)
        name = "lora";
    else if (targetIdx == p.clock)
        name = "clock";
    else if (targetIdx == p.chirpy)
        name = "chirpy";
    else if (targetIdx == p.fault)
        name = "fault";
    else if (targetIdx == p.waypoint)
        name = "waypoint";
    else if (targetIdx == p.focusedModule)
        name = "focusedModule";
    else if (targetIdx == p.log)
        name = "log";
    else if (targetIdx == p.settings)
        name = "settings";
    else if (targetIdx == p.wifi)
        name = "wifi";
    else if (p.firstFavorite != 255 && p.lastFavorite != 255 && targetIdx >= p.firstFavorite && targetIdx <= p.lastFavorite)
        name = "favorite";
    LOG_INFO("Screen: frame %u/%u name=%s reason=%s", (unsigned)targetIdx, (unsigned)framesetInfo.frameCount, name, reason);
}
#endif

void Screen::showFrame(FrameDirection direction, bool animate)
{
    // Only advance frames when UI is stable
    if (ui->getUiState()->frameState == FIXED) {

#ifdef USERPREFS_UI_TEST_LOG
        // Log the *intended* target before the (async) transition fires, so
        // tests see a deterministic record of what was requested.
        if (framesetInfo.frameCount > 0) {
            uint8_t curr = ui->getUiState()->currentFrame;
            uint8_t target = (direction == FrameDirection::NEXT)
                                 ? (uint8_t)((curr + 1) % framesetInfo.frameCount)
                                 : (uint8_t)((curr + framesetInfo.frameCount - 1) % framesetInfo.frameCount);
            logFrameChange(direction == FrameDirection::NEXT ? "next" : "prev", target);
        }
#endif

#if SCREEN_ANIMATE_FRAME_NAV
        // Pin the framerate before the transition time, not after: setTimePerTransition() derives
        // ticksPerTransition from the current updateInterval, so the count published here only
        // holds if both are set in that order (same reasoning as the drag driver above).
        if (animate) {
            ui->setTargetFPS(SCREEN_TRANSITION_FRAMERATE);
            ui->setTimePerTransition(SCREEN_NAV_TRANSITION_MS);
            sTransitionTicks = navSlideTicks();
            navSlideArm(ui, dispdev, frameCount, direction == FrameDirection::NEXT, showingNormalScreen);
        }
#else
        (void)animate;
#endif

        if (direction == FrameDirection::NEXT) {
            ui->nextFrame();
        } else {
            ui->previousFrame();
        }

        lastScreenTransition = millis();
        setFastFramerate();
    }
}

void Screen::setFastFramerate()
{
#if defined(OLED_TINY)
    dispdev->clear();
#if GRAPHICS_TFT_COLORING_ENABLED
    prepareFrameColorRegions();
#endif
    dispdev->display();
#endif
    // We are about to start a transition so speed up fps
    targetFramerate = SCREEN_TRANSITION_FRAMERATE;

    ui->setTargetFPS(targetFramerate);
    setInterval(0); // redraw ASAP
    runASAP = true;
}

int Screen::handleStatusUpdate(const meshtastic::Status *arg)
{
    switch (arg->getStatusType()) {
    case STATUS_TYPE_NODE:
        if (showingNormalScreen && nodeStatus->getLastNumTotal() != nodeStatus->getNumTotal()) {
            setFrames(FOCUS_PRESERVE); // Regen the list of screen frames (returning to same frame, if possible)
        }
        nodeDB->updateGUI = false;
        break;
    case STATUS_TYPE_POWER: {
        bool currentUSB = powerStatus->getHasUSB();
        if (currentUSB != lastPowerUSBState) {
            lastPowerUSBState = currentUSB;
            forceDisplay(true);
        }
        break;
    }
    }

    return 0;
}

// Triggered by MeshModules
int Screen::handleUIFrameEvent(const UIFrameEvent *event)
{
    // Block UI frame events when virtual keyboard is active
    if (NotificationRenderer::current_notification_type == notificationTypeEnum::text_input) {
        return 0;
    }

    if (showingNormalScreen) {
        // Regenerate the frameset, potentially honoring a module's internal requestFocus() call
        if (event->action == UIFrameEvent::Action::REGENERATE_FRAMESET) {
            setFrames(FOCUS_MODULE);
        }

        // Regenerate the frameset, while attempting to maintain focus on the current frame
        else if (event->action == UIFrameEvent::Action::REGENERATE_FRAMESET_BACKGROUND) {
            setFrames(FOCUS_PRESERVE);
        }

        // Don't regenerate the frameset, just re-draw whatever is on screen ASAP
        else if (event->action == UIFrameEvent::Action::REDRAW_ONLY) {
            setFastFramerate();
        }

        // Jump directly to the Text Message screen
        else if (event->action == UIFrameEvent::Action::SWITCH_TO_TEXTMESSAGE) {
            setFrames(FOCUS_PRESERVE); // preserve current frame ordering
            ui->switchToFrame(framesetInfo.positions.textMessage);
            setFastFramerate(); // force redraw ASAP
        }
    }

    return 0;
}

// Only the environmental telemetry frame answers SELECT with a menu. A module frame that has none
// must not claim the press, or every frame matched after it in the dispatch chain is unreachable.
static bool moduleFrameHasMenu(size_t frame)
{
#if HAS_TELEMETRY && HAS_SENSOR && !MESHTASTIC_EXCLUDE_ENVIRONMENTAL_SENSOR
    // moduleFrames bounds the module-frame region, before favorites are appended; its leading slots
    // are nullptr padding for the built-in frames, so only a non-null entry is a real module frame.
    const MeshModule *module = frame < moduleFrames.size() ? moduleFrames.at(frame) : nullptr;
    return module != nullptr && environmentTelemetryModule != nullptr && environmentTelemetryModule->ownsFrame(module);
#else
    (void)frame;
    return false;
#endif
}

int Screen::handleInputEvent(const InputEvent *event)
{
    LOG_INPUT("Screen Input event %u! kb %u", event->inputEvent, event->kbchar);
    if (!screenOn)
        return 0;

#if BASEUI_HAS_TOUCH_DRAG
    // Decide up front, before any of the branches below can page a frame, so every route to a
    // transition inherits the right answer for whatever kind of input caused it.
    ui->setTimePerTransition(inputEventIsTouch(event) ? SCREEN_TOUCH_TRANSITION_TIME : 0);
#elif SCREEN_ANIMATE_FRAME_NAV
    // Same up-front decision, but here only showFrame() ever asks for the slide - so every other
    // route to a transition (switchToFrame, the frame commands) starts from a snap rather than
    // inheriting the time the last arrow press left behind.
    ui->setTimePerTransition(0);
    sTransitionTicks = 0;
#endif

    // A text prompt takes the key now and redraws when the frame loop next runs, rather than drawing a whole frame
    // per key here - behind it may be a map that is slow to draw.
    if (NotificationRenderer::handleTextPromptInput(*event)) {
        if (event->inputEvent == INPUT_BROKER_USER_PRESS && inputEventIsTouch(event))
            touchHapticPulse(TouchHaptic::Activate);
        setFastFramerate();
        return 0;
    }

    // Handle text input notifications specially - pass input to virtual keyboard
    if (NotificationRenderer::current_notification_type == notificationTypeEnum::text_input) {
        if (event->inputEvent == INPUT_BROKER_USER_PRESS && inputEventIsTouch(event))
            touchHapticPulse(TouchHaptic::Activate);
        NotificationRenderer::inEvent = *event;
        static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                             NotificationRenderer::drawBannercallback};
        ui->setOverlays(overlays, 3);
        // E-Ink: each key press redraws the keyboard at once, with a fast refresh (no rate limit, no full refresh while
        // typing; the next frame after it takes the full refresh)
        EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST);
        setFastFramerate(); // Draw ASAP
        updateUiFrame(ui);
        return 0;
    }

#ifdef USE_EINK // the screen is the last input handler, so if an event makes it here, we can assume it will prompt a screen draw.
#if HAS_PWM_BACKLIGHT
    // A PWM backlight change leaves the frame identical, and the refresh is blocking.
    const bool backlightOnly =
        event->kbchar == INPUT_BROKER_MSG_BRIGHTNESS_UP || event->kbchar == INPUT_BROKER_MSG_BRIGHTNESS_DOWN;
    if (!backlightOnly)
#endif
    {
        EINK_ADD_FRAMEFLAG(dispdev, DEMAND_FAST); // Use fast-refresh for next frame, no skip please
        EINK_ADD_FRAMEFLAG(dispdev, BLOCKING);    // Edge case: if this frame is promoted to COSMETIC, wait for update
        handleSetOn(true);                        // Ensure power-on to receive deep-sleep screensaver (PowerFSM should handle?)
        setFastFramerate();                       // Draw ASAP
    }
#endif
    if (NotificationRenderer::isOverlayBannerShowing()) {
#if BASEUI_HAS_TOUCH_DRAG
        // No banner acts on drag reports, and passing each one on cost a full redraw per report, so they
        // stop here. A list follows the finger and redraws only when the selection moves.
        if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG || event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END) {
            if (NotificationRenderer::isScrollableList()) {
                const int16_t before = NotificationRenderer::curSelected;
                if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG) {
                    menuScrollDrag.update(event, NotificationRenderer::scrollByFingerDelta);
                } else if (menuScrollDrag.end()) {
                    NotificationRenderer::endFingerScroll();
                    menuSwipeFollowsDrag = true;
                }
                if (NotificationRenderer::curSelected != before) {
                    setFastFramerate();
                    updateUiFrame(ui);
                }
            }
            return 0;
        }
        const bool swallowSwipe = menuSwipeFollowsDrag && inputEventIsTouch(event) &&
                                  (event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN);
        menuSwipeFollowsDrag = false;
        if (swallowSwipe)
            return 0;
#endif
        // Every tap a banner option consumes passes through here, so one pulse covers them all.
        if (event->inputEvent == INPUT_BROKER_USER_PRESS && inputEventIsTouch(event))
            touchHapticPulse(TouchHaptic::Activate);
        NotificationRenderer::inEvent = *event;
        static OverlayCallback overlays[] = {graphics::drawConnectionFooterOverlay, graphics::UIRenderer::drawNavigationBar,
                                             NotificationRenderer::drawBannercallback};
        ui->setOverlays(overlays, 3);
        setFastFramerate(); // Draw ASAP
        updateUiFrame(ui);

        menuHandler::handleMenuSwitch(dispdev);
        return 0;
    }
    // UP/DOWN in message screen scrolls through message threads
    if (ui->getUiState()->currentFrame == framesetInfo.positions.textMessage) {
        // A tap on a conversation tab switches to it.
        if (event->inputEvent == INPUT_BROKER_USER_PRESS && inputEventIsTouch(event) &&
            graphics::MessageRenderer::tapTabStrip((int16_t)event->touchX, (int16_t)event->touchY)) {
            touchHapticPulse(TouchHaptic::Activate);
            setFastFramerate();
            return 0;
        }
#if BASEUI_HAS_TOUCH_DRAG
        // A drag begun on the tab strip scrolls the strip; one begun anywhere else keeps its own meaning.
        if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG) {
            const uint32_t now = millis();
            const bool otherDrag =
                messageScrollDrag.steering(now) || (dragAnchorValid && (now - dragAnchorMs) <= DRAG_ANCHOR_STALE_MS);
            if (tabStripDrag.steering(now) ||
                (!otherDrag && graphics::MessageRenderer::tabStripContains((int16_t)event->touchX, (int16_t)event->touchY))) {
                if (tabStripDrag.steering(now))
                    graphics::MessageRenderer::dragTabStrip((float)((int32_t)event->touchX - (int32_t)tabStripDrag.lastX));
                tabStripDrag.active = true;
                tabStripDrag.lastX = event->touchX;
                tabStripDrag.lastMs = now;
                setFastFramerate();
                return 0;
            }
        }
        if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END) {
            const bool ours = tabStripDrag.steering(millis());
            tabStripDrag.active = false;
            if (ours) {
                setFastFramerate();
                return 0;
            }
        }
        if (messageStore.hasVisibleMessages()) {
            // Only swallowed when the list claimed it; a horizontal drag falls through to page.
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG &&
                messageScrollDrag.update(event, graphics::MessageRenderer::scrollByFingerDelta)) {
                setFastFramerate();
                return 0;
            }
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END && messageScrollDrag.end()) {
                setFastFramerate();
                return 0;
            }
            // The list is finger-tracked, so the swipe classified on release must not scroll a step
            // on top of it - nor for a flick too quick to have produced any drag report.
            if (inputEventIsTouch(event) && (event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN))
                return 0;
        }
#endif

        if (event->inputEvent == INPUT_BROKER_UP) {
            if (!messageStore.hasVisibleMessages()) {
                cannedMessageModule->LaunchWithDestination(NODENUM_BROADCAST);
            } else {
                graphics::MessageRenderer::scrollUp();
                setFastFramerate(); // match existing behavior
                return 0;
            }
        }

        if (event->inputEvent == INPUT_BROKER_DOWN) {
            if (!messageStore.hasVisibleMessages()) {
                cannedMessageModule->LaunchWithDestination(NODENUM_BROADCAST);
            } else {
                graphics::MessageRenderer::scrollDown();
                setFastFramerate();
                return 0;
            }
        }
    }
    // UP/DOWN scrolls the waypoint list, which is taller than the panel once a card wraps
    if (framesetInfo.positions.waypoint != 255 && ui->getUiState()->currentFrame == framesetInfo.positions.waypoint) {
#if BASEUI_HAS_TOUCH_DRAG
        // Finger-tracked, on the same terms as the message list above.
        if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG &&
            waypointScrollDrag.update(event, WaypointModule::scrollByFingerDelta)) {
            setFastFramerate();
            return 0;
        }
        if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END && waypointScrollDrag.end()) {
            setFastFramerate();
            return 0;
        }
        if (inputEventIsTouch(event) && (event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN))
            return 0;
#endif
        if (event->inputEvent == INPUT_BROKER_UP) {
            WaypointModule::scrollUp();
            setFastFramerate();
            return 0;
        }
        if (event->inputEvent == INPUT_BROKER_DOWN) {
            WaypointModule::scrollDown();
            setFastFramerate();
            return 0;
        }
    }
    // UP/DOWN in node list screens scrolls through node pages
    if (ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_nodes ||
        ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_location ||
        ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_lastheard ||
        ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_hopsignal ||
        ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_distance ||
        ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_bearings) {
        if (event->inputEvent == INPUT_BROKER_UP) {
            graphics::NodeListRenderer::scrollUp();
            setFastFramerate();
            return 0;
        }

        if (event->inputEvent == INPUT_BROKER_DOWN) {
            graphics::NodeListRenderer::scrollDown();
            setFastFramerate();
            return 0;
        }
    }
    // Pan Mode and Zoom Mode are entered directly from the Map's own menu and held until Back or
    // Cancel is pressed (not enabled/disabled toggles) - while either is active, the joystick is
    // claimed entirely so it can't also page between frames underneath. Devices with a single
    // physical button (e.g. Wio Tracker L1) send INPUT_BROKER_CANCEL for it, not _BACK, so both
    // need to exit these modes - otherwise Cancel falls through to its device-wide "turn off
    // screen" meaning further down instead.
#if BASEUI_HAS_MAP
    if (framesetInfo.positions.map != 255 && ui->getUiState()->currentFrame == framesetInfo.positions.map) {
#if BASEUI_MAP_ONSCREEN_CONTROLS
        // The buttons get first refusal on a tap: Pan Mode's fall-through below would drop the mode and page the frame.
        if (event->inputEvent == INPUT_BROKER_USER_PRESS && (event->touchX != 0 || event->touchY != 0) &&
            graphics::MapRenderer::handleControlTap((int16_t)event->touchX, (int16_t)event->touchY)) {
            touchHapticPulse(TouchHaptic::Activate);
            setFastFramerate();
            return 0;
        }
        // A tap that missed every button doesn't clear Pan Mode here - its latched button is what does.
        if (graphics::MapRenderer::isPanModeEnabled() && event->inputEvent == INPUT_BROKER_USER_PRESS)
            return 0;
#endif
#if BASEUI_HAS_TOUCH_DRAG
        // Where the hardware reports a continuous drag, Pan Mode tracks the finger directly rather
        // than waiting for a swipe to be classified and jumping a fixed fraction of the view.
        if (graphics::MapRenderer::isPanModeEnabled()) {
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG) {
                mapPanDragUpdate(event);
                setFastFramerate();
                return 0;
            }
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END) {
                mapPanDragEnd();
                setFastFramerate();
                return 0;
            }
        }
#endif
        // Space toggles Pan Mode: a keypad that can't report a held modifier still gets panning without the menu.
        if (event->inputEvent == INPUT_BROKER_ANYKEY && event->kbchar == ' ') {
            graphics::MapRenderer::setZoomModeEnabled(false);
            graphics::MapRenderer::setPanModeEnabled(!graphics::MapRenderer::isPanModeEnabled());
            setFastFramerate();
            return 0;
        }
        // A touch drag arrives as a continuous stream of reports alongside the swipe the touch
        // layer still classifies on release. While Zoom Mode is held it is that swipe which zooms -
        // there is no continuous equivalent of a zoom step - so the drag reports are neither a
        // navigation command nor evidence the user did something else. Swallow them here, or the
        // else-branches below read them as "not part of pan navigation" and drop out of the mode -
        // which made any touch at all cancel it. Pan Mode only reaches this on builds without
        // BASEUI_HAS_TOUCH_DRAG, where the swipe is still what pans.
        if ((graphics::MapRenderer::isPanModeEnabled() || graphics::MapRenderer::isZoomModeEnabled()) &&
            (event->inputEvent == INPUT_BROKER_TOUCH_DRAG || event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END))
            return 0;
        if (graphics::MapRenderer::isPanModeEnabled()) {
#if BASEUI_HAS_TOUCH_DRAG
            // Panning is finger-tracked here, so the swipe classified on release must never also
            // step the view - not after a drag we already applied, and not for a flick too quick to
            // have produced any drag report at all. Swallowed rather than left to fall through,
            // which the else-branch below would read as "not part of pan navigation" and use to drop
            // out of Pan Mode.
            if (inputEventIsTouch(event) && (event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN ||
                                             event->inputEvent == INPUT_BROKER_LEFT || event->inputEvent == INPUT_BROKER_RIGHT))
                return 0;
#endif
            if (event->inputEvent == INPUT_BROKER_BACK || event->inputEvent == INPUT_BROKER_CANCEL) {
                graphics::MapRenderer::setPanModeEnabled(false);
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_UP) {
                graphics::MapRenderer::panUp();
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_DOWN) {
                graphics::MapRenderer::panDown();
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_LEFT) {
                graphics::MapRenderer::panLeft();
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_RIGHT) {
                graphics::MapRenderer::panRight();
                setFastFramerate();
                return 0;
            } else {
                // Anything else (SELECT opening the menu, a frame-switch key, ...) isn't part of
                // pan navigation - drop out of Pan Mode so it doesn't linger silently once the menu
                // opens or the frame changes underneath it, then let the event fall through below
                // for its normal handling.
                graphics::MapRenderer::setPanModeEnabled(false);
            }
        } else if (graphics::MapRenderer::isZoomModeEnabled()) {
            if (event->inputEvent == INPUT_BROKER_BACK || event->inputEvent == INPUT_BROKER_CANCEL) {
                graphics::MapRenderer::setZoomModeEnabled(false);
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_UP) {
                graphics::MapRenderer::zoomIn();
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_DOWN) {
                graphics::MapRenderer::zoomOut();
                setFastFramerate();
                return 0;
            } else if (event->inputEvent == INPUT_BROKER_LEFT || event->inputEvent == INPUT_BROKER_RIGHT) {
#if BASEUI_MAP_UPDOWN_ZOOMS
                // Here Zoom Mode is only the ruler up/down turned on, so it must not trap paging: leave it,
                // and let the press page frames as usual.
                graphics::MapRenderer::setZoomModeEnabled(false);
#else
                // Swallow - don't let these page frames out from under Zoom Mode.
                setFastFramerate();
                return 0;
#endif
            } else {
                // Same reasoning as Pan Mode above - e.g. SELECT opening the menu.
                graphics::MapRenderer::setZoomModeEnabled(false);
            }
        }
#if BASEUI_WAYPOINT_EDITOR && BASEUI_MAP_NAVIGATION
        // The composer's emote key (the M9's triangle) makes a waypoint here: at the centre when panned, as
        // Navigate's New Waypoint row does.
        if (event->inputEvent == INPUT_BROKER_ANYKEY && event->kbchar == INPUT_BROKER_MSG_EMOTE_LIST) {
            graphics::menuHandler::newWaypointHere(true);
            return 0;
        }
#endif
#if BASEUI_MAP_UPDOWN_ZOOMS
        // No Zoom entry in the Map menu here: up/down zoom straight away, turning on Zoom Mode for its
        // ruler. Pan Mode, when active, has already claimed them above.
        if (!graphics::MapRenderer::isPanModeEnabled() &&
            (event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN)) {
            graphics::MapRenderer::setZoomModeEnabled(true);
            if (event->inputEvent == INPUT_BROKER_UP)
                graphics::MapRenderer::zoomIn();
            else
                graphics::MapRenderer::zoomOut();
            setFastFramerate();
            return 0;
        }
#endif
    }
#endif // BASEUI_HAS_MAP
#if defined(OLED_COMPACT_UI)
    // UP/DOWN on the compact position screen toggles compass vs coordinates+elevation
    if (graphics::isCompactPanel(dispdev) && ui->getUiState()->currentFrame == framesetInfo.positions.gps) {
        if (event->inputEvent == INPUT_BROKER_UP) {
            graphics::UIRenderer::scrollPositionUp();
            setFastFramerate();
            return 0;
        }
        if (event->inputEvent == INPUT_BROKER_DOWN) {
            graphics::UIRenderer::scrollPositionDown();
            setFastFramerate();
            return 0;
        }
    }
    // UP/DOWN on the compact favorite-node screen toggles compass+distance vs status/telemetry
    if (graphics::isCompactPanel(dispdev) && framesetInfo.positions.firstFavorite != 255 &&
        ui->getUiState()->currentFrame >= framesetInfo.positions.firstFavorite &&
        ui->getUiState()->currentFrame <= framesetInfo.positions.lastFavorite) {
        if (event->inputEvent == INPUT_BROKER_UP) {
            graphics::UIRenderer::scrollFavoriteUp();
            setFastFramerate();
            return 0;
        }
        if (event->inputEvent == INPUT_BROKER_DOWN) {
            graphics::UIRenderer::scrollFavoriteDown();
            setFastFramerate();
            return 0;
        }
    }
#endif
    // Use left or right input from a keyboard to move between frames,
    // so long as a mesh module isn't using these events for some other purpose
    if (showingNormalScreen) {

        // Ask any MeshModules (and the games frame) if they're handling keyboard input right now
        const bool inputIntercepted = anyModuleInterceptingInput();

        // If no modules are using the input, move between frames
        if (!inputIntercepted) {
#if defined(INPUTDRIVER_ENCODER_TYPE) && INPUTDRIVER_ENCODER_TYPE == 2
            bool handledEncoderScroll = false;
            const bool isTextMessageFrame =
                (framesetInfo.positions.textMessage != 255 &&
                 this->ui->getUiState()->currentFrame == framesetInfo.positions.textMessage && messageStore.hasVisibleMessages());
            if (isTextMessageFrame) {
                if (event->inputEvent == INPUT_BROKER_UP_LONG) {
                    graphics::MessageRenderer::nudgeScroll(-1);
                    handledEncoderScroll = true;
                } else if (event->inputEvent == INPUT_BROKER_DOWN_LONG) {
                    graphics::MessageRenderer::nudgeScroll(1);
                    handledEncoderScroll = true;
                }
            }

            if (handledEncoderScroll) {
                setFastFramerate();
                return 0;
            }
#endif
#if BASEUI_HAS_TOUCH_DRAG
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG) {
                screenDragUpdate(ui, event, displayWidth);
                setFastFramerate();
                return 0;
            }
            if (event->inputEvent == INPUT_BROKER_TOUCH_DRAG_END) {
                screenDragEnd(ui, event, displayWidth);
                lastScreenTransition = millis();
                setFastFramerate();
                return 0;
            }
#endif
#if BASEUI_HAS_TOUCH_DRAG
            const bool fromTouch = inputEventIsTouch(event);
#else
            const bool fromTouch = false;
#endif
            // A tap must not page the frame on a touchscreen: swiping is the deliberate gesture
            // for that, and tap-to-advance turns any stray contact into a frame change. Keyed on
            // the source, because INPUT_BROKER_USER_PRESS is also how single-button devices
            // navigate - see i2cButton, SeesawRotary and InputBroker's singlePress config.
            const bool tapFromTouchscreen = inputEventIsTouch(event) && !BASEUI_TAP_ADVANCES_FRAME;

            // Where a finger-tracked transition exists, it is the only thing that pages frames -
            // the swipe the touch layer classifies on release never does, whether or not the drag
            // handler claimed the gesture.
            //
            // The alternative was letting a flick too quick to produce a drag sample page via this
            // path, which meant an identical-looking gesture behaved differently depending on how
            // fast it happened, and needed its direction inverted here to agree with the drag (a
            // flick left brings the NEXT frame in from the right, where INPUT_BROKER_LEFT has always
            // meant "go back"). A gesture that produces no drag report at all now simply does
            // nothing, which is the more predictable of the two. Physical directional input -
            // keyboard, encoder, trackball - keeps its conventional meaning.
            const bool wantsNext = !fromTouch && event->inputEvent == INPUT_BROKER_RIGHT;
            const bool wantsPrevious = !fromTouch && event->inputEvent == INPUT_BROKER_LEFT;

            // Directional input is the only kind that gets the slide (SCREEN_ANIMATE_FRAME_NAV):
            // left and right say which way the frames move, which is what the animation shows. A
            // button press just means "next", so it snaps - unless SCREEN_ANIMATE_BUTTON_NAV. Space no
            // longer pages: on a keyboard it is a key to type or act on, not a frame change.
            const bool buttonSlides = SCREEN_ANIMATE_BUTTON_NAV && !fromTouch;
            if (wantsPrevious || event->inputEvent == INPUT_BROKER_ALT_PRESS) {
                showFrame(FrameDirection::PREVIOUS,
                          wantsPrevious || (buttonSlides && event->inputEvent == INPUT_BROKER_ALT_PRESS));
            } else if (wantsNext || (event->inputEvent == INPUT_BROKER_USER_PRESS && !tapFromTouchscreen)) {
                // Paging the frame is a tap landing on something, so it earns the buzz.
                if (event->inputEvent == INPUT_BROKER_USER_PRESS && inputEventIsTouch(event))
                    touchHapticPulse(TouchHaptic::Activate);
                showFrame(FrameDirection::NEXT, wantsNext || (buttonSlides && event->inputEvent == INPUT_BROKER_USER_PRESS));
            } else if (event->inputEvent == INPUT_BROKER_FN_F1) {
                this->ui->switchToFrame(0);
#ifdef USERPREFS_UI_TEST_LOG
                logFrameChange("fn_f1", 0);
#endif
                lastScreenTransition = millis();
                setFastFramerate();
            } else if (event->inputEvent == INPUT_BROKER_FN_F2) {
                this->ui->switchToFrame(1);
#ifdef USERPREFS_UI_TEST_LOG
                logFrameChange("fn_f2", 1);
#endif
                lastScreenTransition = millis();
                setFastFramerate();
            } else if (event->inputEvent == INPUT_BROKER_FN_F3) {
                this->ui->switchToFrame(2);
#ifdef USERPREFS_UI_TEST_LOG
                logFrameChange("fn_f3", 2);
#endif
                lastScreenTransition = millis();
                setFastFramerate();
            } else if (event->inputEvent == INPUT_BROKER_FN_F4) {
                this->ui->switchToFrame(3);
#ifdef USERPREFS_UI_TEST_LOG
                logFrameChange("fn_f4", 3);
#endif
                lastScreenTransition = millis();
                setFastFramerate();
            } else if (event->inputEvent == INPUT_BROKER_FN_F5) {
                this->ui->switchToFrame(4);
#ifdef USERPREFS_UI_TEST_LOG
                logFrameChange("fn_f5", 4);
#endif
                lastScreenTransition = millis();
                setFastFramerate();
            } else if (event->inputEvent == INPUT_BROKER_UP_LONG) {
                // Long press up button for fast frame switching
                showPrevFrame();
            } else if (event->inputEvent == INPUT_BROKER_DOWN_LONG) {
                // Long press down button for fast frame switching
                showNextFrame();
            } else if ((event->inputEvent == INPUT_BROKER_UP || event->inputEvent == INPUT_BROKER_DOWN) &&
                       this->ui->getUiState()->currentFrame == framesetInfo.positions.home) {
                cannedMessageModule->LaunchWithDestination(NODENUM_BROADCAST);
            } else if (event->inputEvent == INPUT_BROKER_SELECT) {
                if (this->ui->getUiState()->currentFrame == framesetInfo.positions.home) {
                    menuHandler::homeBaseMenu();
#if BASEUI_HAS_GAMES
                } else if (gamesModule && framesetInfo.positions.games != 255 &&
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.games) {
                    gamesModule->launchGame(); // launch the game shown on the attract screen
#endif
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.system) {
                    menuHandler::systemBaseMenu();
#if HAS_GPS
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.gps && gps) {
                    menuHandler::positionBaseMenu();
#endif
#if BASEUI_HAS_MAP
                } else if (framesetInfo.positions.map != 255 &&
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.map) {
                    menuHandler::mapBaseMenu();
#endif
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.clock) {
                    menuHandler::clockMenu();
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.lora) {
                    menuHandler::loraMenu();
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.textMessage) {
                    if (messageStore.hasVisibleMessages()) {
                        menuHandler::messageResponseMenu();
                    } else {
                        if (currentResolution == ScreenResolution::UltraLow) {
                            menuHandler::textMessageMenu();
                        } else {
                            menuHandler::textMessageBaseMenu();
                        }
                    }
                } else if (moduleFrameHasMenu(this->ui->getUiState()->currentFrame)) {
                    menuHandler::environmentTelemetryMenu();
                } else if (framesetInfo.positions.firstFavorite != 255 &&
                           this->ui->getUiState()->currentFrame >= framesetInfo.positions.firstFavorite &&
                           this->ui->getUiState()->currentFrame <= framesetInfo.positions.lastFavorite) {
                    menuHandler::favoriteBaseMenu();
                } else if ((this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_location ||
                            this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_bearings) &&
                           config.display.bearings_view_radar) {
                    // Bearings/distance frame is being drawn as a radar - use the
                    // radar-specific options menu (zoom, heading, favorites filter,
                    // Tracking View picker).
                    menuHandler::radarBearingsMenu();
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_nodes ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_location ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_lastheard ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_hopsignal ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_distance ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_hopsignal ||
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.nodelist_bearings) {
                    menuHandler::nodeListMenu();
                } else if (this->ui->getUiState()->currentFrame == framesetInfo.positions.wifi) {
                    menuHandler::wifiBaseMenu();
                } else if (framesetInfo.positions.waypoint != 255 &&
                           this->ui->getUiState()->currentFrame == framesetInfo.positions.waypoint) {
                    menuHandler::waypointBaseMenu();
                }
            } else if (event->inputEvent == INPUT_BROKER_BACK) {
#if BASEUI_BACK_PAGES_FRAMES
                showFrame(FrameDirection::PREVIOUS);
#endif
            } else if (event->inputEvent == INPUT_BROKER_CANCEL) {
                setOn(false);
#if BASEUI_SELECT_LONG_SLEEPS
                // Last in the chain, and only when nothing is holding the D-pad: the games frame claims this
                // for its high-score table and the composer for its own long press, and both observe the broker
                // before the screen does, so neither ever reaches here. The touch panel raises a plain SELECT
                // for a long press, so this can only come from a physical select.
            } else if (event->inputEvent == INPUT_BROKER_SELECT_LONG && !anyModuleInterceptingInput()) {
                // A held select repeats every 300ms (TrackballInterruptBase::LongRepeat), so one hold arrives
                // as a stream. Act on the first of a press and ignore the rest, or the hold that dismissed
                // the lockscreen carries straight on into this and sleeps the panel again.
                if (Throttle::hasElapsed(lastSelectLongMs, kSelectLongPressGapMs))
                    setOn(false);
                lastSelectLongMs = millis();
#endif
            }
        }
    }

    return 0;
}

int Screen::handleAdminMessage(AdminModule_ObserverData *arg)
{
    switch (arg->request->which_payload_variant) {
    // Node removed manually (i.e. via app)
    case meshtastic_AdminMessage_remove_by_nodenum_tag:
        setFrames(FOCUS_PRESERVE);
        *arg->result = AdminMessageHandleResult::HANDLED;
        break;

    // Default no-op, in case the admin message observable gets used by other classes in future
    default:
        break;
    }
    return 0;
}

bool Screen::isOverlayBannerShowing()
{
    return NotificationRenderer::isOverlayBannerShowing();
}

bool Screen::isTextMessageFrameShown() const
{
    return textMessageFrameShown.load();
}

bool Screen::isGamesFrameShown()
{
    return framesetInfo.positions.games != 255 && ui && ui->getUiState()->currentFrame == framesetInfo.positions.games;
}

bool Screen::isMapFrameShown()
{
    return framesetInfo.positions.map != 255 && ui && ui->getUiState()->currentFrame == framesetInfo.positions.map;
}

#if HAS_POWERBANK
int Screen::handlePowerBankAttention(const PowerBank *)
{
    // Leave a menu, a banner or a module that holds the buttons alone; the press is ignored, not queued.
    if (!ui || !showingNormalScreen || isInteractionBusy() || NotificationRenderer::isOverlayBannerShowing() ||
        menuHandler::menuQueue != menuHandler::MenuNone || framesetInfo.positions.powerBank == 255)
        return 0;
    powerFSM.trigger(EVENT_INPUT); // turns the screen on, or restarts its timeout so the page stays up
    ui->switchToFrame(framesetInfo.positions.powerBank);
#ifdef USERPREFS_UI_TEST_LOG
    logFrameChange("powerbank", framesetInfo.positions.powerBank);
#endif
    lastScreenTransition = millis();
    setFastFramerate();
    return 0;
}
#endif

void Screen::showHomeFrame()
{
    if (!ui)
        return;
    // Home is optional -- setFrames() only adds it when !hiddenFrames.home, leaving the position
    // 255. Bouncing to nothing would strand the caller on the frame it wanted to leave, so fall
    // back to the messages frame, which setFrames() always adds.
    const uint8_t target =
        (framesetInfo.positions.home != 255) ? framesetInfo.positions.home : framesetInfo.positions.textMessage;
    if (target != 255)
        ui->switchToFrame(target);
}

bool Screen::anyModuleInterceptingInput()
{
    for (MeshModule *module : moduleFrames) {
        if (module && module->interceptingKeyboardInput())
            return true;
    }
#if BASEUI_HAS_GAMES
    // The games frame isn't a moduleFrame, so check it explicitly: while a game is running it owns
    // the D-pad (turns/pause) and we must not switch frames or open menus underneath it.
    if (gamesModule && gamesModule->interceptingKeyboardInput())
        return true;
#endif
    return false;
}

bool Screen::isInteractionBusy()
{
    // Something is holding the D-pad -- the user is mid-interaction. A modal module owns the whole
    // screen; an intercepting one owns the keys on its own frame.
    if (hasModalModule() || anyModuleInterceptingInput())
        return true;
    // An interactive overlay (picker / text entry) is open. Showing a transient banner REPLACES the
    // active overlay, so this would silently discard whatever the user was entering. A plain
    // text_banner is itself transient, so superseding one of those is fine.
    const notificationTypeEnum nt = NotificationRenderer::current_notification_type;
    return nt != notificationTypeEnum::none && nt != notificationTypeEnum::text_banner;
}

} // namespace graphics

#else
graphics::Screen::Screen(ScanI2C::DeviceAddress, meshtastic_Config_DisplayConfig_OledType, OLEDDISPLAY_GEOMETRY) {}
#endif // HAS_SCREEN

bool shouldWakeOnReceivedMessage()
{
    /*
    The goal here is to determine when we do NOT wake up the screen on message received:
    - Any ext. notifications are turned on
    - If role is not CLIENT / CLIENT_MUTE / CLIENT_HIDDEN / CLIENT_BASE
    - If the battery level is very low
    */
    if (moduleConfig.external_notification.enabled) {
        return false;
    }
    if (!IS_ONE_OF(config.device.role, meshtastic_Config_DeviceConfig_Role_CLIENT,
                   meshtastic_Config_DeviceConfig_Role_CLIENT_MUTE, meshtastic_Config_DeviceConfig_Role_CLIENT_HIDDEN,
                   meshtastic_Config_DeviceConfig_Role_CLIENT_BASE)) {
        return false;
    }
    if (powerStatus && powerStatus->getBatteryChargePercent() < 10) {
        return false;
    }
    return true;
}
