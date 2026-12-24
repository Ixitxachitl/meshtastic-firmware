#include "configuration.h"
#if HAS_SCREEN
#include "MeshService.h"
#include "NodeDB.h"
#include "Power.h"
#include "draw/NodeListRenderer.h"
#include "gps/RTC.h"
#include "graphics/ScreenFonts.h"
#include "graphics/SharedUIDisplay.h"
#include "graphics/TFTColorRegions.h"
#if BASEUI_NATIVE_RGB565
#include "graphics/TFTDisplay.h"
#endif
#include "graphics/TFTPalette.h"
#include "graphics/draw/UIRenderer.h"
#include "main.h"
#include "meshtastic/config.pb.h"
#include "modules/ExternalNotificationModule.h"
#include <OLEDDisplay.h>
#include <algorithm>
#include <cctype>
#include <graphics/images.h>
#if BASEUI_COLOR_EMOTES
#include "graphics/emotes.h" // findEmoteRGB565()
#endif

namespace graphics
{

ScreenResolution determineScreenResolution(int16_t screenheight, int16_t screenwidth)
{

#ifdef FORCE_LOW_RES
    return ScreenResolution::Low;
#else
    // Unit C6L and other ultra low res screens
    if (screenwidth <= 64 || screenheight <= 48) {
        return ScreenResolution::UltraLow;
    }

#ifdef DISPLAY_FORCE_SMALL_FONTS
    if (screenwidth <= 160 && screenheight <= 80) {
        return ScreenResolution::Low;
    }
#endif

    // Standard OLED screens
    if (screenwidth > 128 && screenheight <= 64) {
        return ScreenResolution::Low;
    }

    // High Resolutions screens like T114, TDeck, TLora Pager, etc
    if (screenwidth > 128) {
        return ScreenResolution::High;
    }

    // Default to low resolution
    return ScreenResolution::Low;
#endif
}

void decomposeTime(uint32_t rtc_sec, int &hour, int &minute, int &second)
{
    hour = 0;
    minute = 0;
    second = 0;
    if (rtc_sec == 0)
        return;
    uint32_t hms = (rtc_sec % SEC_PER_DAY + SEC_PER_DAY) % SEC_PER_DAY;
    hour = hms / SEC_PER_HOUR;
    minute = (hms % SEC_PER_HOUR) / SEC_PER_MIN;
    second = hms % SEC_PER_MIN;
}

// === Shared External State ===
bool hasUnreadMessage = false;
ScreenResolution currentResolution = ScreenResolution::Low;

// === Internal State ===
bool isBoltVisibleShared = true;
uint32_t lastBlinkShared = 0;
bool isMailIconVisible = true;
uint32_t lastMailBlink = 0;

static inline bool useClockHeaderAccentTheme(uint32_t themeId)
{
    return themeId == ThemeID::Pink || themeId == ThemeID::Creamsicle || themeId == ThemeID::MeshtasticGreen ||
           themeId == ThemeID::ClassicRed || themeId == ThemeID::MonochromeWhite;
}

// *********************************
// * Rounded Header when inverted *
// *********************************
void drawRoundedHighlight(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, int16_t r)
{
    // Draw the center and side rectangles
    display->fillRect(x + r, y, w - 2 * r, h);         // center bar
    display->fillRect(x, y + r, r, h - 2 * r);         // left edge
    display->fillRect(x + w - r, y + r, r, h - 2 * r); // right edge

    // Draw the rounded corners using filled circles
    display->fillCircle(x + r + 1, y + r, r);             // top-left
    display->fillCircle(x + w - r - 1, y + r, r);         // top-right
    display->fillCircle(x + r + 1, y + h - r - 1, r);     // bottom-left
    display->fillCircle(x + w - r - 1, y + h - r - 1, r); // bottom-right
}

void drawRoundedRect(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, int16_t r)
{
    r = std::min<int16_t>(r, std::min(w, h) / 2);
    if (r < 1) {
        display->drawRect(x, y, w, h);
        return;
    }

    display->drawHorizontalLine(x + r, y, w - r * 2);
    display->drawHorizontalLine(x + r, y + h - 1, w - r * 2);
    display->drawVerticalLine(x, y + r, h - r * 2);
    display->drawVerticalLine(x + w - 1, y + r, h - r * 2);
    // Quadrant bitmask: 1 = top-right, 2 = top-left, 4 = bottom-left, 8 = bottom-right
    display->drawCircleQuads(x + r, y + r, r, 2);
    display->drawCircleQuads(x + w - 1 - r, y + r, r, 1);
    display->drawCircleQuads(x + r, y + h - 1 - r, r, 4);
    display->drawCircleQuads(x + w - 1 - r, y + h - 1 - r, r, 8);
}

void fillRoundedRect(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, int16_t r)
{
    r = std::min<int16_t>(r, std::min(w, h) / 2);
    if (r < 1) {
        display->fillRect(x, y, w, h);
        return;
    }

    display->fillRect(x + r, y, w - r * 2, h);
    display->fillRect(x, y + r, r, h - r * 2);
    display->fillRect(x + w - r, y + r, r, h - r * 2);
    display->fillCircle(x + r, y + r, r);
    display->fillCircle(x + w - 1 - r, y + r, r);
    display->fillCircle(x + r, y + h - 1 - r, r);
    display->fillCircle(x + w - 1 - r, y + h - 1 - r, r);
}

#if BASEUI_NATIVE_RGB565
// How far the highlight travels from the background toward the foreground colour, 0-255. Far enough to
// read as a selection, not so far that a white glyph on top loses its edge against it.
static constexpr uint8_t kSelectionTint = 96;

void fillSelectionHighlight(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t bg, uint16_t fg)
{
    static_cast<TFTDisplay *>(display)->fillRect565(x, y, w, h, TFTPalette::mix565(bg, fg, kSelectionTint));
}

void fillSelectionHighlight(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h)
{
    fillSelectionHighlight(display, x, y, w, h, getThemeBodyBg(), TFTPalette::White);
}
#endif

// ***********************
// * Scaled bitmap blit  *
// ***********************
#if GRAPHICS_HAS_RGB565_IMAGES
// Draws the colour version of `xbm` into destW x destH, if images.h or the emote table has one. White pixels take the
// current draw colour, so
// theme regions and the nav bar's inverted chip still colour them; any other colour is drawn exactly as painted.
static bool drawRGB565Version(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int16_t destW,
                              int16_t destH, int16_t clipLeft = INT16_MIN, int16_t clipRight = INT16_MAX,
                              int16_t clipTop = INT16_MIN, int16_t clipBottom = INT16_MAX)
{
    const RGB565Image *img = findRGB565Image(xbm, w, h);
#if BASEUI_COLOR_EMOTES
    if (!img) // emote bitmaps carry their own table rather than living in images_high.h
        img = findEmoteRGB565(xbm);
#endif
    if (!img || destW <= 0 || destH <= 0)
        return false;
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    const int16_t maskRowBytes = (img->width + 7) / 8;
    for (int16_t dy = 0; dy < destH; ++dy) {
        const int16_t py = y + dy;
        if (py < clipTop || py >= clipBottom) // rows scrolling under a header, as the emote picker does
            continue;
        const int16_t sy = dy * img->height / destH;
        for (int16_t dx = 0; dx < destW; ++dx) {
            const int16_t px = x + dx;
            if (px < clipLeft || px >= clipRight)
                continue;
            const int16_t sx = dx * img->width / destW;
            if (!(pgm_read_byte(img->mask + sy * maskRowBytes + (sx >> 3)) & (1U << (sx & 7)))) // XBM order, LSB first
                continue;
            const uint16_t color = img->pixels[sy * img->width + sx];
            if (color == 0xFFFF)
                display->setPixel(px, py);
            else
                panel->drawRGB565(px, py, 1, 1, &color);
        }
    }
    return true;
}
#endif

// 1-bit only, for icons whose colour version would have to shrink to fit.
static void drawScaledXbmMono(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int scale)
{
    if (scale <= 1) {
        display->drawXbm(x, y, w, h, xbm);
        return;
    }

    const int16_t bytesPerRow = (w + 7) / 8;
    for (int16_t row = 0; row < h; ++row) {
        const uint8_t *rowPtr = xbm + row * bytesPerRow;
        for (int16_t col = 0; col < w; ++col) {
            const uint8_t byteVal = pgm_read_byte(rowPtr + (col >> 3));
            if (byteVal & (1U << (col & 7))) { // XBM is LSB-first
                display->fillRect(x + col * scale, y + row * scale, scale, scale);
            }
        }
    }
}

void drawScaledXbm(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int scale)
{
#if GRAPHICS_HAS_RGB565_IMAGES
    const int s = scale < 1 ? 1 : scale;
    if (drawRGB565Version(display, x, y, w, h, xbm, w * s, h * s))
        return;
#endif
    drawScaledXbmMono(display, x, y, w, h, xbm, scale);
}

// drawScaledXbm() with a vertical clip, so a partially scrolled row stops at its container's edge instead of
// painting over what is above or below it. Colour version first, as everywhere else.
void drawScaledXbmClippedV(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int scale,
                           int16_t clipTop, int16_t clipBottom)
{
    const int s = scale < 1 ? 1 : scale;
#if GRAPHICS_HAS_RGB565_IMAGES
    if (drawRGB565Version(display, x, y, w, h, xbm, w * s, h * s, INT16_MIN, INT16_MAX, clipTop, clipBottom))
        return;
#endif
    const int16_t bytesPerRow = (w + 7) / 8;
    for (int16_t row = 0; row < h; ++row) {
        const int16_t rowY = y + row * s;
        const int16_t top = rowY > clipTop ? rowY : clipTop;
        const int16_t end = (int16_t)(rowY + s);
        const int16_t bottom = end < clipBottom ? end : clipBottom;
        if (bottom <= top)
            continue;
        const uint8_t *rowPtr = xbm + row * bytesPerRow;
        for (int16_t col = 0; col < w; ++col) {
            if (pgm_read_byte(rowPtr + (col >> 3)) & (1U << (col & 7))) // XBM is LSB-first
                display->fillRect(x + col * s, top, s, bottom - top);
        }
    }
}

void drawStretchedXbm(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int16_t destW,
                      int16_t destH)
{
    if (w <= 0 || h <= 0 || destW <= 0 || destH <= 0)
        return;
#if GRAPHICS_HAS_RGB565_IMAGES
    if (drawRGB565Version(display, x, y, w, h, xbm, destW, destH))
        return;
#endif

    const int16_t bytesPerRow = (w + 7) / 8;
    for (int16_t dy = 0; dy < destH; ++dy) {
        const uint8_t *rowPtr = xbm + (dy * h / destH) * bytesPerRow;
        for (int16_t dx = 0; dx < destW; ++dx) {
            const int16_t sx = dx * w / destW;
            if (pgm_read_byte(rowPtr + (sx >> 3)) & (1U << (sx & 7))) { // XBM is LSB-first
                display->setPixel(x + dx, y + dy);
            }
        }
    }
}

void drawStretchedXbmClipped(OLEDDisplay *display, int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *xbm, int16_t destW,
                             int16_t destH, int16_t clipLeft, int16_t clipRight)
{
    if (w <= 0 || h <= 0 || destW <= 0 || destH <= 0)
        return;
#if GRAPHICS_HAS_RGB565_IMAGES
    if (drawRGB565Version(display, x, y, w, h, xbm, destW, destH, clipLeft, clipRight))
        return;
#endif

    const int16_t bytesPerRow = (w + 7) / 8;
    for (int16_t dy = 0; dy < destH; ++dy) {
        const uint8_t *rowPtr = xbm + (dy * h / destH) * bytesPerRow;
        for (int16_t dx = 0; dx < destW; ++dx) {
            const int16_t px = x + dx;
            if (px < clipLeft || px >= clipRight)
                continue; // horizontal clip, so a glyph can slide past the edge a column at a time
            const int16_t sx = dx * w / destW;
            if (pgm_read_byte(rowPtr + (sx >> 3)) & (1U << (sx & 7))) { // XBM is LSB-first
                display->setPixel(px, y + dy);
            }
        }
    }
}

// *************************
// * Common Header Drawing *
// *************************
void drawCommonHeader(OLEDDisplay *display, int16_t x, int16_t y, const char *titleStr, bool force_no_invert, bool show_date,
                      bool transparent_background, bool use_title_color_override, uint16_t title_color_override)
{
    constexpr int HEADER_OFFSET_Y = 1 + BASEUI_HEADER_MARGIN;
    y += HEADER_OFFSET_Y;

    display->setFont(FONT_SMALL);
    display->setTextAlignment(TEXT_ALIGN_LEFT);

    const int xOffset = 4 + BASEUI_HEADER_LR_MARGIN;
    const int highlightHeight = FONT_HEIGHT_SMALL - 1 + BASEUI_HEADER_MARGIN;
    const bool isInverted = (config.display.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_INVERTED);
    const bool isBold = config.display.heading_bold;

    const int screenW = display->getWidth();

    // The header belongs to the frame, not to the chrome: during a transition it has to slide with
    // its frame instead of staying pinned to the display, or the divider and title sit still while
    // the content moves. x is 0 whenever no transition is running, so every position below is
    // unchanged at rest. The footer is deliberately NOT frame-relative - that is the nav bar, and
    // persistent chrome should stay put.
    // NB the HeaderBackground regions below must be frame-relative too. Region precedence is by
    // registration index, not geometry: during a transition the incoming frame registers its header
    // background *after* the outgoing frame registered its title, so a full-width absolute
    // background outranks the outgoing title and repaints those glyphs in its own onColor (Black).
    const int frameLeft = x;
    const int frameRight = x + screenW;
    const int screenH = display->getHeight();
    // Compact panels: no persistent header, see UIRenderer::drawNavigationBar instead.
    if (isCompactPanel(display)) {
        display->setColor(WHITE); // Reset for other UI - normally done at the end of this function
        return;
    }
    const int headerHeight = BASEUI_HEADER_HEIGHT; // == highlightHeight + 2
    // Color TFT headers use a fixed dark background + white glyphs.
    // Keep legacy inverted bitmap behavior only for monochrome displays.
    const bool useInvertedHeaderStyle = (isInverted && !force_no_invert && !isTFTColoringEnabled() && !transparent_background);
#if GRAPHICS_TFT_COLORING_ENABLED
    const uint16_t headerColorForRoles = getThemeHeaderBg();
    int statusLeftEndX = 0;
    int statusRightStartX = frameRight;
    const bool isClockHeader = transparent_background && show_date && (!titleStr || titleStr[0] == '\0');
    const auto activeThemeId = getActiveTheme().id;
    const bool useClockHeaderAccent = isClockHeader && useClockHeaderAccentTheme(activeThemeId);
#endif

    {
#if GRAPHICS_TFT_COLORING_ENABLED
        const uint16_t headerColor = getThemeHeaderBg();
        const uint16_t headerTextColor = getThemeHeaderText();
        const uint16_t headerTitleColorForRole = use_title_color_override ? title_color_override : headerTextColor;
        uint16_t headerStatusColor = getThemeHeaderStatus();

        // Clock frame uses transparent header + date + empty title.
        // For accent clock themes (Pink/Creamsicle + classic monochrome), tint
        // status items (battery outline, %, date, mail icon) to the header accent.
        if (useClockHeaderAccent) {
            headerStatusColor = getThemeHeaderBg();
        }

        if (transparent_background) {
            // Transparent clock headers should inherit whatever body off-color is
            // already active under the header (important for light/inverted themes).
            const uint16_t transparentBgColor = resolveTFTOffColorAt(0, headerHeight + 1, getThemeBodyBg());
            // Intentionally skip the HeaderBackground region, as small screens draw the clock in the unused space in this region,
            // and the transparent call was erasing segments from the clock
            setTFTColorRole(TFTColorRole::HeaderTitle, headerTitleColorForRole, transparentBgColor);
            setTFTColorRole(TFTColorRole::HeaderStatus, headerStatusColor, transparentBgColor);
        } else if (useInvertedHeaderStyle) {
            setAndRegisterTFTColorRole(TFTColorRole::HeaderBackground, headerColor, TFTPalette::Black, frameLeft, 0, screenW,
                                       headerHeight);
            setTFTColorRole(TFTColorRole::HeaderTitle, headerColor, headerTitleColorForRole);
            setTFTColorRole(TFTColorRole::HeaderStatus, headerColor, headerStatusColor);
        } else {
            setAndRegisterTFTColorRole(TFTColorRole::HeaderBackground, TFTPalette::Black, headerColor, frameLeft, 0, screenW,
                                       headerHeight);
            setTFTColorRole(TFTColorRole::HeaderTitle, headerTitleColorForRole, headerColor);
            setTFTColorRole(TFTColorRole::HeaderStatus, headerStatusColor, headerColor);
        }
#endif

        // === Inverted Header Background ===
        if (useInvertedHeaderStyle) {
            display->setColor(BLACK);
            display->fillRect(frameLeft, 0, screenW, headerHeight);
            display->setColor(WHITE);
            drawRoundedHighlight(display, x, y, screenW, highlightHeight, 2);
            display->setColor(BLACK);
        } else {
            display->setColor(BLACK);
            display->fillRect(frameLeft, 0, screenW, headerHeight);
#if BASEUI_NATIVE_RGB565
            if (!transparent_background) {
                // Gradient down to the separator row. Explicit colour, so the title and status regions
                // registered below still colour their glyphs without flattening it.
                uint16_t top, bottom;
                getThemeHeaderGradient(top, bottom);
                const int rows = headerHeight - 1;
                for (int row = 0; row < rows; ++row) {
                    const uint8_t t = static_cast<uint8_t>(rows > 1 ? row * 255 / (rows - 1) : 0);
                    static_cast<TFTDisplay *>(display)->fillRect565(frameLeft, row, screenW, 1,
                                                                    TFTPalette::mix565(top, bottom, t));
                }
            }
#endif
// Keep the legacy white separator for monochrome displays only when header background is visible.
#if !GRAPHICS_TFT_COLORING_ENABLED
            if (!transparent_background) {
                display->setColor(WHITE);
                if (currentResolution == ScreenResolution::High) {
                    display->drawLine(frameLeft, 20, frameRight, 20);
                } else {
                    display->drawLine(frameLeft, 14, frameRight, 14);
                }
            }
#endif
        }

        if (transparent_background) {
            display->setColor(WHITE);
        }

#if GRAPHICS_TFT_COLORING_ENABLED
        // TFT role coloring expects foreground glyph bits to be "set".
        display->setColor(WHITE);
#endif

        // === Screen Title ===
        const char *headerTitle = titleStr ? titleStr : "";
        const int titleWidth = UIRenderer::measureStringWithEmotes(display, headerTitle);
        const int titleX = frameLeft + (SCREEN_WIDTH - titleWidth) / 2;
#if GRAPHICS_TFT_COLORING_ENABLED
        const int titleRegionWidth = titleWidth + (config.display.heading_bold ? 3 : 2);
        registerTFTColorRegion(TFTColorRole::HeaderTitle, titleX - 1, y, titleRegionWidth, FONT_HEIGHT_SMALL);
#endif
        UIRenderer::drawStringWithEmotes(display, titleX, y, headerTitle, FONT_HEIGHT_SMALL, 1, config.display.heading_bold);
    }
    display->setTextAlignment(TEXT_ALIGN_LEFT);

    // === Battery State ===
    int chargePercent = powerStatus->getBatteryChargePercent();
    bool isCharging = powerStatus->getIsCharging();
    bool usbPowered = powerStatus->getHasUSB();

    if (chargePercent >= 100) {
        isCharging = false;
    }
    if (chargePercent == 101) {
        usbPowered = true; // Forcing this flag on for the express purpose that some devices have no concept of having a USB cable
                           // plugged in
    }

    uint32_t now = millis();

#if !BASEUI_EINK_LAYOUT
    if (isCharging && now - lastBlinkShared > 500) {
        isBoltVisibleShared = !isBoltVisibleShared;
        lastBlinkShared = now;
    }
#endif

    bool useHorizontalBattery = (currentResolution == ScreenResolution::High && screenW >= screenH);
    // The title's row. Centring in highlightHeight counted BASEUI_HEADER_MARGIN twice - y is already below it - and sank
    // the status text past the header's bottom; with no margin the two agree.
    const int textY = y;
    // A header icon's top, moved up (or down) as needed to keep it inside the header as painted: from its top row to
    // the one above the separator.
    auto fitHeaderIcon = [&](int top, int h) -> int {
        const int headerTop = y - HEADER_OFFSET_Y;
        const int lowest = headerTop + headerHeight - 1 - h;
        return std::max<int>(headerTop + 1, std::min<int>(top, lowest));
    };
#if GRAPHICS_TFT_COLORING_ENABLED
    bool hasBatteryFillRegion = false;
    int16_t batteryFillRegionX = 0;
    int16_t batteryFillRegionY = 0;
    int16_t batteryFillRegionW = 0;
    int16_t batteryFillRegionH = 0;
    uint16_t batteryFillColor = getThemeBatteryFillColor(chargePercent);
    if (useClockHeaderAccent) {
        batteryFillColor = getThemeHeaderBg();
    }
#endif

    constexpr int iconScale = BASEUI_MAIL_ICON_SCALE; // the mail and mute icons at the right
    int batteryX = x + 1 + BASEUI_HEADER_LR_MARGIN;
    int batteryY = HEADER_OFFSET_Y + 1 + BASEUI_HEADER_MARGIN / 2 + BASEUI_BATTERY_TOP_OFFSET;
#if !defined(OLED_TINY)
    // === Battery Icons ===
    // Draws the battery (or USB) icon at scale s from (bx, by) and returns how far it advances x. With draw false it only
    // measures, so the text can keep its place when the icon moves after it.
    auto batteryIcon = [&](int bx, int by, int s, bool draw) -> int {
        const int startX = bx;
        if (usbPowered && !isCharging) { // This is a basic check to determine USB Powered is flagged but not charging
            bx += 1;
            by += 2;
#if GRAPHICS_HAS_RGB565_IMAGES
            // imgUSB's colour version drawn at its own 20x16; imgUSB_HighResolution's would have to shrink to fit the header.
            const bool colourUsb = currentResolution == ScreenResolution::High && findRGB565Image(imgUSB, 10, 8);
#else
            constexpr bool colourUsb = false;
#endif
            if (colourUsb) {
                by -= 2; // 16 px tall, so start higher to stay clear of the separator row
                if (draw)
                    drawScaledXbm(display, bx, by, 10, 8, imgUSB, 2 * s);
                bx += 20 * s + 1; // Icon + 1 pixel
            } else if (currentResolution == ScreenResolution::High) {
                if (draw)
                    drawScaledXbm(display, bx, by, 19, 12, imgUSB_HighResolution, s);
                bx += 19 * s + 1; // Icon + 1 pixel
            } else {
                if (draw)
                    drawScaledXbm(display, bx, by, 10, 8, imgUSB, s);
                bx += 10 * s + 1; // Icon + 1 pixel
            }
        } else if (useHorizontalBattery) {
            bx += 1;
            by += 2;
            if (draw) {
                drawScaledXbmMono(display, bx, by, 9, 13, batteryBitmap_h_bottom, s);
                drawScaledXbmMono(display, bx + 9 * s, by, 9, 13, batteryBitmap_h_top, s);
                if (isCharging && isBoltVisibleShared)
                    drawScaledXbmMono(display, bx + 4 * s, by, 9, 13, lightning_bolt_h, s);
                else {
                    // Caps on the open ends of the two half-bitmaps; one bitmap pixel thick.
                    display->fillRect(bx + 5 * s, by, 6 * s, s);
                    display->fillRect(bx + 5 * s, by + 12 * s, 6 * s, s);
                    int fillWidth = 14 * s * chargePercent / 100;
                    display->fillRect(bx + s, by + s, fillWidth, 11 * s);
#if GRAPHICS_TFT_COLORING_ENABLED
                    if (fillWidth > 0) {
                        hasBatteryFillRegion = true;
                        batteryFillRegionX = bx + s;
                        batteryFillRegionY = by + s;
                        batteryFillRegionW = fillWidth;
                        batteryFillRegionH = 11 * s;
                    }
#endif
                }
            }
            bx += 18 * s; // Icon + 2 pixels
        } else {
#if BASEUI_EINK_LAYOUT
            by += 2;
#endif
            if (draw) {
                drawScaledXbm(display, bx, by, 7, 11, batteryBitmap_v, s);
                if (isCharging && isBoltVisibleShared)
                    drawScaledXbm(display, bx + s, by + 3 * s, 5, 5, lightning_bolt_v, s);
                else {
                    drawScaledXbm(display, bx - s, by + 4 * s, 8, 3, batteryBitmap_sidegaps_v, s);
                    int fillHeight = 8 * s * chargePercent / 100;
                    int fillY = by - fillHeight;
                    display->fillRect(bx + s, fillY + 10 * s, 5 * s, fillHeight);
#if GRAPHICS_TFT_COLORING_ENABLED
                    if (fillHeight > 0) {
                        hasBatteryFillRegion = true;
                        batteryFillRegionX = bx + s;
                        batteryFillRegionY = fillY + 10 * s;
                        batteryFillRegionW = 5 * s;
                        batteryFillRegionH = fillHeight;
                    }
#endif
                }
            }
            bx += 9 * s; // Icon + 2 pixels
        }
        return bx - startX;
    };
    // How far below the y it is given the icon reaches at scale s - its height plus the nudge down the drawing above applies -
    // so it can be centred on the text and kept inside the header when it follows the text.
    auto batteryIconHeight = [&](int s) -> int {
        if (usbPowered && !isCharging) {
#if GRAPHICS_HAS_RGB565_IMAGES
            if (currentResolution == ScreenResolution::High && findRGB565Image(imgUSB, 10, 8))
                return 16 * s; // the colour version at twice the scale, already nudged back up
#endif
            return 2 + (currentResolution == ScreenResolution::High ? 12 : 8) * s;
        }
        if (useHorizontalBattery)
            return 2 + 13 * s;
#if BASEUI_EINK_LAYOUT
        return 2 + 11 * s;
#else
        return 11 * s;
#endif
    };

#if BASEUI_BATTERY_ICON_AFTER_TEXT
    // The text stays where it sits beside the icon at its authored size; the icon, at its own scale, follows it.
    batteryX += batteryIcon(batteryX, batteryY, 1, false);
#else
    batteryX += batteryIcon(batteryX, batteryY, BASEUI_BATTERY_ICON_SCALE, true);
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
    statusLeftEndX = batteryX + 2;
#endif

    int textEndX = batteryX; // where the battery cluster's text ends
    if (chargePercent != 101) {
        // === Battery % Display ===
        char chargeStr[4];
        snprintf(chargeStr, sizeof(chargeStr), "%d", chargePercent);
        int chargeNumWidth = display->getStringWidth(chargeStr);
        const int percentX = batteryX + chargeNumWidth - 1;
        display->drawString(batteryX, textY, chargeStr);
        display->drawString(percentX, textY, "%");
        const int percentWidth = display->getStringWidth("%");
        textEndX = percentX + percentWidth;
#if GRAPHICS_TFT_COLORING_ENABLED
        statusLeftEndX = percentX + percentWidth + 2;
#endif
        if (isBold) {
            display->drawString(batteryX + 1, textY, chargeStr);
            display->drawString(percentX + 1, textY, "%");
            textEndX = percentX + percentWidth + 1;
#if GRAPHICS_TFT_COLORING_ENABLED
            statusLeftEndX = percentX + percentWidth + 3;
#endif
        }
    }
#if BASEUI_BATTERY_ICON_AFTER_TEXT
    {
        constexpr int s = BASEUI_BATTERY_ICON_SCALE;
        const int iconX = textEndX + 2 * s;
        const int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - batteryIconHeight(s)) / 2, batteryIconHeight(s));
        const int iconEndX = iconX + batteryIcon(iconX, iconY, s, true);
#if GRAPHICS_TFT_COLORING_ENABLED
        statusLeftEndX = iconEndX + 2;
#else
        (void)iconEndX;
#endif
    }
#else
    (void)textEndX;
    (void)batteryIconHeight;
#endif

    // === Time and Right-aligned Icons ===
    uint32_t rtc_sec = getValidTime(RTCQuality::RTCQualityDevice, true);
    char timeStr[10] = "--:--";                          // Fallback display
    int timeStrWidth = display->getStringWidth("12:34"); // Default alignment
    int timeX = frameRight - xOffset - timeStrWidth + 4;

    if (rtc_sec > 0) {
        // === Build Time String ===
        int hour, minute, second;
        graphics::decomposeTime(rtc_sec, hour, minute, second);
        snprintf(timeStr, sizeof(timeStr), "%d:%02d", hour, minute);

        // === Build Date String ===
        char datetimeStr[25];
        UIRenderer::formatDateTime(datetimeStr, sizeof(datetimeStr), rtc_sec, display, false);
        char dateLine[40];

        if (currentResolution == ScreenResolution::High) {
            snprintf(dateLine, sizeof(dateLine), "%s", datetimeStr);
        } else {
            if (hasUnreadMessage) {
                snprintf(dateLine, sizeof(dateLine), "%s", &datetimeStr[5]);
            } else {
                snprintf(dateLine, sizeof(dateLine), "%s", &datetimeStr[2]);
            }
        }

        if (config.display.use_12h_clock) {
            bool isPM = hour >= 12;
            hour %= 12;
            if (hour == 0)
                hour = 12;
            snprintf(timeStr, sizeof(timeStr), "%d:%02d%s", hour, minute, isPM ? "p" : "a");
        }

        if (show_date) {
            timeStrWidth = display->getStringWidth(dateLine);
        } else {
            timeStrWidth = display->getStringWidth(timeStr);
        }
        timeX = frameRight - xOffset - timeStrWidth + 3;
#if GRAPHICS_TFT_COLORING_ENABLED
        statusRightStartX = timeX - (useHorizontalBattery ? 22 : 16) * iconScale;
#endif

        // === Show Mail or Mute Icon to the Left of Time ===
        int iconRightEdge = timeX - 2;

        bool showMail = false;

#if !BASEUI_EINK_LAYOUT
        if (hasUnreadMessage) {
            if (now - lastMailBlink > 500) {
                isMailIconVisible = !isMailIconVisible;
                lastMailBlink = now;
            }
            showMail = isMailIconVisible;
        }
#else
        if (hasUnreadMessage) {
            showMail = true;
        }
#endif

        if (showMail) {
            if (useHorizontalBattery) {
                int iconW = 16 * iconScale, iconH = 12 * iconScale;
                int iconX = iconRightEdge - iconW;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - iconH) / 2 - 1, iconH);
                if (useInvertedHeaderStyle) {
                    display->setColor(WHITE);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 3, iconH + 2);
                    display->setColor(BLACK);
                } else {
                    display->setColor(BLACK);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 3, iconH + 2);
                    display->setColor(WHITE);
                }
                display->drawRect(iconX, iconY, iconW + 1, iconH);
                display->drawLine(iconX, iconY, iconX + iconW / 2, iconY + iconH - 4 * iconScale);
                display->drawLine(iconX + iconW, iconY, iconX + iconW / 2, iconY + iconH - 4 * iconScale);
            } else {
                const int iconW = mail_width * iconScale, iconH = mail_height * iconScale;
                int iconX = iconRightEdge - (iconW - 2);
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - iconH) / 2, iconH);
                if (useInvertedHeaderStyle) {
                    display->setColor(WHITE);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(BLACK);
                } else {
                    display->setColor(BLACK);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(WHITE);
                }
                drawScaledXbm(display, iconX, iconY, mail_width, mail_height, mail, iconScale);
            }
        } else if (externalNotificationModule && externalNotificationModule->getMute()) {
            if (currentResolution == ScreenResolution::High) {
                const int iconW = mute_symbol_big_width * iconScale, iconH = mute_symbol_big_height * iconScale;
                int iconX = iconRightEdge - iconW;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - iconH) / 2, iconH);

                if (useInvertedHeaderStyle) {
                    display->setColor(WHITE);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(BLACK);
                } else {
                    display->setColor(BLACK);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(WHITE);
                }
                drawScaledXbm(display, iconX, iconY, mute_symbol_big_width, mute_symbol_big_height, mute_symbol_big, iconScale);
            } else {
                const int iconW = mute_symbol_width * iconScale, iconH = mute_symbol_height * iconScale;
                int iconX = iconRightEdge - iconW;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - mail_height * iconScale) / 2, iconH);

                if (useInvertedHeaderStyle) {
                    display->setColor(WHITE);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(BLACK);
                } else {
                    display->setColor(BLACK);
                    display->fillRect(iconX - 1, iconY - 1, iconW + 2, iconH + 2);
                    display->setColor(WHITE);
                }
                drawScaledXbm(display, iconX, iconY, mute_symbol_width, mute_symbol_height, mute_symbol, iconScale);
            }
        }

        if (show_date) {
            // === Draw Date ===
            display->drawString(timeX, textY, dateLine);
            if (isBold)
                display->drawString(timeX - 1, textY, dateLine);
        } else {
            // === Draw Time ===
            display->drawString(timeX, textY, timeStr);
            if (isBold)
                display->drawString(timeX - 1, textY, timeStr);
        }

    } else {
        // === No Time Available: Mail/Mute Icon Moves to Far Right ===
        int iconRightEdge = frameRight - xOffset;
#if GRAPHICS_TFT_COLORING_ENABLED
        statusRightStartX = frameRight - (useHorizontalBattery ? 22 : 12);
#endif
        bool showMail = false;

#if !BASEUI_EINK_LAYOUT
        if (hasUnreadMessage) {
            if (now - lastMailBlink > 500) {
                isMailIconVisible = !isMailIconVisible;
                lastMailBlink = now;
            }
            showMail = isMailIconVisible;
        }
#else
        if (hasUnreadMessage) {
            showMail = true;
        }
#endif

        if (showMail) {
            if (useHorizontalBattery) {
                int iconW = 16 * iconScale, iconH = 12 * iconScale;
                int iconX = iconRightEdge - iconW;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - iconH) / 2 - 1, iconH);
                display->drawRect(iconX, iconY, iconW + 1, iconH);
                display->drawLine(iconX, iconY, iconX + iconW / 2, iconY + iconH - 4 * iconScale);
                display->drawLine(iconX + iconW, iconY, iconX + iconW / 2, iconY + iconH - 4 * iconScale);
            } else {
                int iconX = iconRightEdge - mail_width * iconScale;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - mail_height * iconScale) / 2, mail_height * iconScale);
                drawScaledXbm(display, iconX, iconY, mail_width, mail_height, mail, iconScale);
            }
        } else if (externalNotificationModule && externalNotificationModule->getMute()) {
            if (currentResolution == ScreenResolution::High) {
                int iconX = iconRightEdge - mute_symbol_big_width * iconScale;
                int iconY = fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - mute_symbol_big_height * iconScale) / 2,
                                          mute_symbol_big_height * iconScale);
                drawScaledXbm(display, iconX, iconY, mute_symbol_big_width, mute_symbol_big_height, mute_symbol_big, iconScale);
            } else {
                int iconX = iconRightEdge - mute_symbol_width * iconScale;
                int iconY =
                    fitHeaderIcon(textY + (FONT_HEIGHT_SMALL - mail_height * iconScale) / 2, mute_symbol_height * iconScale);
                drawScaledXbm(display, iconX, iconY, mute_symbol_width, mute_symbol_height, mute_symbol, iconScale);
            }
        }
    }
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
    registerTFTColorRegion(TFTColorRole::HeaderStatus, frameLeft, 0, statusLeftEndX - frameLeft, headerHeight);
    if (statusRightStartX < frameRight) {
        registerTFTColorRegion(TFTColorRole::HeaderStatus, statusRightStartX, 0, frameRight - statusRightStartX, headerHeight);
    }
    if (hasBatteryFillRegion) {
        registerTFTColorRegionDirect(batteryFillRegionX, batteryFillRegionY, batteryFillRegionW, batteryFillRegionH,
                                     batteryFillColor, headerColorForRoles);
    }
#endif
#if BASEUI_NATIVE_RGB565
    // Border along the header's bottom row, drawn last so nothing else in the header paints over it.
    if (!transparent_background)
        static_cast<TFTDisplay *>(display)->fillRect565(frameLeft, headerHeight - 1, screenW, 1, getThemeHeaderSeparator());
#endif
    display->setColor(WHITE); // Reset for other UI
}

const int *getTextPositions(OLEDDisplay *display)
{
    static int textPositions[7]; // Static array that persists beyond function scope

    if (isCompactPanel(display)) {
        // No header on compact panels - pack rows as tight as the font allows.
        for (int i = 0; i < 7; ++i) {
            const int bodyLine = (i > 0) ? i - 1 : 0;
            textPositions[i] = bodyLine * (FONT_HEIGHT_SMALL - 6);
        }
    } else if (currentResolution == ScreenResolution::High) {
        textPositions[0] = textZeroLine;
        textPositions[1] = textFirstLine_medium;
        textPositions[2] = textSecondLine_medium;
        textPositions[3] = textThirdLine_medium;
        textPositions[4] = textFourthLine_medium;
        textPositions[5] = textFifthLine_medium;
        textPositions[6] = textSixthLine_medium;
    } else {
        int bodyShift = 0;
        if (isTFTColoringEnabled()) {
            const int headerBottom = FONT_HEIGHT_SMALL + 1 + BASEUI_HEADER_MARGIN;
            const int overlap = headerBottom - textFirstLine;
            if (overlap > 0 && (textSixthLine + FONT_HEIGHT_SMALL + overlap) <= SCREEN_HEIGHT)
                bodyShift = overlap;
        }
        textPositions[0] = textZeroLine;
        textPositions[1] = textFirstLine + bodyShift;
        textPositions[2] = textSecondLine + bodyShift;
        textPositions[3] = textThirdLine + bodyShift;
        textPositions[4] = textFourthLine + bodyShift;
        textPositions[5] = textFifthLine + bodyShift;
        textPositions[6] = textSixthLine + bodyShift;
    }
    return textPositions;
}

// *************************
// * Common Footer Drawing *
// *************************
// The footer is an overlay, not frame content: drawn after every frame, it is on whichever frame is up
// rather than only the ones that remembered to call it, it survives a transition instead of sliding away
// inside a frame's snapshot, and its backing fill lands on top of the body rather than under the next
// thing the frame drew.
void drawConnectionFooterOverlay(OLEDDisplay *display, OLEDDisplayUiState *state)
{
    (void)state;
#if BASEUI_MENU_BACKDROP
    if (menuBackdropFrozen())
        return; // already in the restored frame
#endif
    drawCommonFooter(display, 0, 0);
}

void drawCommonFooter(OLEDDisplay *display, int16_t x, int16_t y, bool wipe)
{
    if (isCompactPanel(display)) {
        display->setColor(WHITE); // Reset for other UI - normally done at the end of this function
        return;
    }

    if (!isAPIConnected(service ? service->api_state : 0))
        return;

    const int scale = ((currentResolution == ScreenResolution::High) ? 2 : 1) * BASEUI_ICON_SCALE;

#if GRAPHICS_HAS_RGB565_IMAGES
    // The colour version of this glyph is square where the 1-bit one is 7x5, and it is shaded, with its
    // own dark edges and a transparent surround - so it needs neither the 7:5 box drawScaledXbm() would
    // size it into nor anything painted behind it.
    const bool hasColorIcon = findRGB565Image(connection_icon, connection_icon_width, connection_icon_height) != nullptr;
#else
    const bool hasColorIcon = false; // RGB565Image is only declared on native RGB565 builds
#endif

    if (hasColorIcon) {
        // Square, padded on every side, and the band ends level with the panel rather than running past it
        // the way the 1-bit one does - there the overhang is only ever blank rows, but a square icon tall
        // enough to fill the band would have lost its bottom edge off-screen.
        const int pad = scale;
        const int side = connection_icon_height * scale;
        const int iconX = pad;
        const int iconY = SCREEN_HEIGHT - side - pad;
        // No backing fill and no colour region: this draws over whatever the frame put here, and a filled
        // band was cutting a black bar through message bubbles and map tiles on these rows.
        display->setColor(WHITE);
        drawStretchedXbm(display, iconX, iconY, connection_icon_width, connection_icon_height, connection_icon, side, side);
        return;
    }

    const int footerY = SCREEN_HEIGHT - (1 * scale) - (connection_icon_height * scale);
    const int footerH = (connection_icon_height * scale) + (2 * scale);
    const int iconX = 0;
    const int iconY = SCREEN_HEIGHT - (connection_icon_height * scale);
    const int iconW = connection_icon_width * scale;
    const int iconH = connection_icon_height * scale;

#if GRAPHICS_TFT_COLORING_ENABLED
    // Only tint the link glyph itself on TFT; keep the footer background black.
    setAndRegisterTFTColorRole(TFTColorRole::ConnectionIcon, TFTPalette::Blue, TFTPalette::Black, iconX, iconY, iconW, iconH);
#endif

    if (wipe) {
        display->setColor(BLACK);
#if GRAPHICS_TFT_COLORING_ENABLED
        // The full-width bar reads as a clean footer where there is room below the body, but the band is
        // the bottom (connection_icon_height + 2) rows and the body grid does not shrink with the panel:
        // textSixthLine is 58 whatever the height, so on a 64-row display the bar lands exactly on it and
        // erases the last thing the frame drew (the sixth body line, the LoRa ChUtil bar, the clock).
        // Only the icon's own rect is colour-tinted, so the wide fill buys the tint nothing - fall back to
        // the icon-width fill, as the monochrome path already does, whenever it would overlap the body.
        const int bodyBottom = getTextPositions(display)[6] + FONT_HEIGHT_SMALL;
        if (footerY >= bodyBottom)
            display->fillRect(0, footerY, SCREEN_WIDTH, footerH);
        else
            display->fillRect(0, footerY, iconW + scale, footerH);
#else
        // Scaled: the source-pixel width this used to be left the right of the glyph unbacked at scale > 1.
        display->fillRect(0, footerY, iconW + scale, footerH);
#endif
    }
    display->setColor(WHITE);
    drawScaledXbm(display, iconX, iconY, connection_icon_width, connection_icon_height, connection_icon, scale);
}

bool isAllowedPunctuation(char c)
{
    switch (c) {
    case '.':
    case ',':
    case '!':
    case '?':
    case ';':
    case ':':
    case '-':
    case '_':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
    case '\'':
    case '"':
    case '@':
    case '#':
    case '$':
    case '/':
    case '\\':
    case '&':
    case '+':
    case '=':
    case '%':
    case '~':
    case '^':
    case ' ':
        return true;
    default:
        return false;
    }
}

static inline size_t utf8CodePointLength(unsigned char lead)
{
    if ((lead & 0x80) == 0x00) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        return 2;
    }
    if ((lead & 0xF0) == 0xE0) {
        return 3;
    }
    if ((lead & 0xF8) == 0xF0) {
        return 4;
    }
    return 1;
}

std::string sanitizeString(const std::string &input)
{
    static constexpr char kReplacementChar = static_cast<char>(0xBF); // Inverted question mark in ISO-8859-1.
    std::string output;
    output.reserve(input.size());
    bool inReplacement = false;
    const size_t inputSize = input.size();
    size_t i = 0;
    while (i < inputSize) {
        const unsigned char byte0 = static_cast<unsigned char>(input[i]);
        char normalized = '\0';
        size_t consumed = 0;
        if (byte0 < 0x80) {
            normalized = static_cast<char>(byte0);
            consumed = 1;
        } else if ((i + 2) < inputSize && byte0 == 0xE2 && static_cast<unsigned char>(input[i + 1]) == 0x80) {
            // Smart punctuation: ' ' \" \" - -
            switch (static_cast<unsigned char>(input[i + 2])) {
            case 0x98:
            case 0x99:
                normalized = '\'';
                consumed = 3;
                break;
            case 0x9C:
            case 0x9D:
                normalized = '\"';
                consumed = 3;
                break;
            case 0x93:
            case 0x94:
                normalized = '-';
                consumed = 3;
                break;
            default:
                break;
            }
        } else if ((i + 1) < inputSize && byte0 == 0xC2 && static_cast<unsigned char>(input[i + 1]) == 0xA0) {
            // Non-breaking space.
            normalized = ' ';
            consumed = 2;
        }
        if (consumed == 0) {
            size_t seqLen = utf8CodePointLength(byte0);
            if (seqLen > (inputSize - i)) {
                seqLen = 1;
            }
            if (!inReplacement) {
                output.push_back(kReplacementChar);
                inReplacement = true;
            }
            i += seqLen;
            continue;
        }
        const unsigned char normalizedUc = static_cast<unsigned char>(normalized);
        if (std::isalnum(normalizedUc) || isAllowedPunctuation(normalized)) {
            output.push_back(normalized);
            inReplacement = false;
        } else if (!inReplacement) {
            output.push_back(kReplacementChar);
            inReplacement = true;
        }
        i += consumed;
    }
    return output;
}

} // namespace graphics
#endif
