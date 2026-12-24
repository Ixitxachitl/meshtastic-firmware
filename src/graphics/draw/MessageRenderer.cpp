#include "configuration.h"
#if HAS_SCREEN
#include "MessageRenderer.h"

// Core includes
#include "Channels.h"
#include "MeshService.h"
#include "MessageStore.h"
#include "NodeDB.h"
#include "UIRenderer.h"
#include "UptimeClock.h"
#include "gps/RTC.h"
#include "graphics/EmoteRenderer.h"
#include "graphics/Screen.h"
#include "graphics/ScreenFonts.h"
#include "graphics/SharedUIDisplay.h"
#include "graphics/TFTColorRegions.h"
#if BASEUI_NATIVE_RGB565
#include "graphics/TFTDisplay.h"
#endif
#include "graphics/TFTPalette.h"
#include "graphics/TimeFormatters.h"
#include "graphics/draw/NotificationRenderer.h"
#include "graphics/emotes.h"
#include "main.h"
#include "meshUtils.h"
#include "modules/CannedMessageModule.h"
#include <algorithm>
#include <string>
#include <vector>

// External declarations
extern bool hasUnreadMessage;
extern std::unique_ptr<graphics::Screen> screen;

using graphics::Emote;
using graphics::emotes;
using graphics::numEmotes;

namespace graphics
{
namespace MessageRenderer
{

static std::vector<std::string> cachedLines;
static std::vector<int> cachedHeights;
static bool manualScrolling = false;

// One message's span of lines, so its bubble can be drawn as a single rounded rect.
struct MessageBlock {
    size_t start;
    size_t end;
    bool mine;
};

// The rest of the laid-out message list, cached alongside cachedLines/cachedHeights.
//
// Building this is the expensive part of drawing the frame - it word-wraps every visible message
// and allocates up to MAX_CACHED_LINES std::strings - and it used to run on every single redraw,
// which on a screen that scrolls continuously means constantly. Bubbles make it worse twice over:
// they narrow the text column so messages wrap into more lines, and each bubble registers a TFT
// colour region that TFTDisplay::display() then overprints per row.
//
// So it is now keyed on everything that can change a laid-out line (see MessageLayoutKey) and
// rebuilt only when one of those actually moves. Scrolling, which is what runs every frame, no
// longer rebuilds anything.
static std::vector<bool> cachedIsMine;
static std::vector<bool> cachedIsHeader;
static std::vector<AckStatus> cachedAckForLine;
static std::vector<MessageBlock> cachedBlocks;

struct MessageLayoutKey {
    uint32_t contentHash = 0;
    uint32_t messageCount = 0xFFFFFFFFu; // Sentinel: never matches a real first pass
    int mode = -1;
    int channel = -1;
    uint32_t peer = 0;
    int16_t width = 0, height = 0;
    bool bubbles = false;
    bool compact = false;
    bool newestLast = false;

    bool operator==(const MessageLayoutKey &o) const
    {
        return contentHash == o.contentHash && messageCount == o.messageCount && mode == o.mode && channel == o.channel &&
               peer == o.peer && width == o.width && height == o.height && bubbles == o.bubbles && compact == o.compact &&
               newestLast == o.newestLast;
    }
};
static MessageLayoutKey cachedLayoutKey;

// Scroll state (file scope so we can reset on new message)
float scrollY = 0.0f;
uint32_t lastTime = 0;
uint32_t scrollStartDelay = 0;
uint32_t pauseStart = 0;
bool waitingToReset = false;
bool scrollStarted = false;
static bool didReset = false;
static constexpr int MESSAGE_BLOCK_GAP = 6;

// True when the newest message sits at the bottom of the list and history runs upwards off the top
// (chat style), rather than the default of newest at the top with history running downwards.
static inline bool isNewestLast()
{
    return config.display.message_order == meshtastic_Config_DisplayConfig_MessageOrder_NEWEST_LAST;
}

// The list is anchored on the newest message, so which end of the scroll range that is flips with
// the order: the top in newest-first, the bottom in newest-last. resetScrollState() can't work the
// bottom out for itself - it runs before the lines it would have to measure exist - so it just
// raises this and drawTextMessageFrame() applies it once the layout is built.
static bool pendingScrollToEnd = false;

// Scroll geometry as drawTextMessageFrame() actually laid it out, published here so everything that
// scrolls clamps against the same numbers the renderer draws with.
//
// Each scroll entry point used to estimate the viewport for itself - displayHeight minus one line
// in nudgeScroll()/scrollByFingerDelta(), minus two in scrollDown() - but the real figure is
// scrollBottom minus firstLineTop, and on variants with generous header and nav margins (t-watch
// ultra reserves 15px above and below the header alone) those estimates run tens of pixels long.
// A too-large viewport yields a too-small scroll limit, so the clamp stopped short of where the
// list really rests. Newest-first hid it: it rests at the top, and the shortfall only cost you the
// tail of the oldest message. Newest-last rests at the *bottom*, so the same shortfall meant a
// finger could never get the newest message fully back on screen - it stayed clipped by the panel
// edge, which is the one message that must always be readable.
static int laidOutTotalHeight = 0;
static int laidOutUsableHeight = 0;

// Furthest the list is allowed to scroll from its resting position.
//
// Newest-first deliberately runs one line past the bottom: the auto-scroll sweep pauses there, and
// the extra line is what lifts the final line clear of the panel edge. Newest-last has no such
// slack to give - its resting position *is* the bottom - so overscrolling would park the newest
// message off-screen.
static int scrollLimit()
{
    if (laidOutUsableHeight <= 0)
        return 0; // Nothing laid out yet; the next draw sets the anchor.

    int limit = laidOutTotalHeight - laidOutUsableHeight;
    if (!isNewestLast() && !cachedHeights.empty())
        limit += cachedHeights.back();
    return std::max(0, limit);
}

void scrollUp()
{
    manualScrolling = true;

    if (isNewestLast() && graphics::isCompactPanel(screen->getDisplayDevice()) && scrollY <= 0) {
        // Compact panels: scrolling past the oldest message wraps back to the newest, mirroring the
        // wrap scrollDown() gives the default order.
        scrollY = (float)scrollLimit();
        return;
    }

    scrollY -= 12;
    if (scrollY < 0)
        scrollY = 0;
}

void scrollDown()
{
    manualScrolling = true;

    const int maxScroll = scrollLimit();

    // Newest-last already wraps at the other end (see scrollUp), so it must not wrap here too.
    if (!isNewestLast() && graphics::isCompactPanel(screen->getDisplayDevice()) && scrollY >= maxScroll) {
        // Compact panels: scrolling past the bottom wraps back to the top.
        scrollY = 0;
        return;
    }

    scrollY += 12;
    if (scrollY > maxScroll)
        scrollY = maxScroll;
}

void drawStringWithEmotes(OLEDDisplay *display, int x, int y, const std::string &line, const Emote *emotes, int emoteCount)
{
    graphics::EmoteRenderer::drawStringWithEmotes(display, x, y, line, FONT_HEIGHT_SMALL, emotes, emoteCount);
}

// Reset scroll state when new messages arrive
void resetScrollState()
{
    scrollY = 0.0f;
    pendingScrollToEnd = isNewestLast(); // Resolved once the layout below gives us a bottom to snap to
    scrollStarted = false;
    waitingToReset = false;
    scrollStartDelay = millis();
    lastTime = millis();
    manualScrolling = false;
    didReset = false;
}

void nudgeScroll(int8_t direction)
{
    if (direction == 0)
        return;
#if BASEUI_EINK_LAYOUT
    manualScrolling = true; // or the next e-ink redraw puts the messages back at the top
#endif

    if (cachedHeights.empty()) {
        scrollY = 0.0f;
        return;
    }

    const int scrollStop = scrollLimit();
    if (scrollStop <= 0) {
        scrollY = 0.0f;
        return;
    }

    const int step = std::max(FONT_HEIGHT_SMALL, laidOutUsableHeight / 3);

    float newScroll = scrollY + static_cast<float>(direction) * static_cast<float>(step);
    if (newScroll < 0.0f)
        newScroll = 0.0f;
    if (newScroll > scrollStop)
        newScroll = static_cast<float>(scrollStop);

    if (newScroll != scrollY) {
        scrollY = newScroll;
        pendingScrollToEnd = false; // The user has chosen a position; don't snap it back to the newest message
        waitingToReset = false;
        scrollStarted = false;
        scrollStartDelay = millis();
        lastTime = millis();
    }
}

void scrollByFingerDelta(float dyPx)
{
    if (dyPx == 0.0f || cachedHeights.empty())
        return;

    manualScrolling = true; // Claim the view from the auto-scroll animation, as nudgeScroll does.

    // The text follows the finger, so dragging down (dyPx > 0, screen y grows downward) walks back
    // towards the top of the list. Same sense as the map pan, opposite to a scroll-down button.
    const int scrollStop = scrollLimit();
    if (scrollStop <= 0) {
        scrollY = 0.0f;
        return;
    }
    float newScroll = scrollY - dyPx;
    if (newScroll < 0.0f)
        newScroll = 0.0f;
    if (newScroll > (float)scrollStop)
        newScroll = (float)scrollStop;

    if (newScroll != scrollY) {
        scrollY = newScroll;
        pendingScrollToEnd = false; // The user has chosen a position; don't snap it back to the newest message
        // Don't let the auto-scroll's reset-to-top timer fire under a finger that is still moving.
        waitingToReset = false;
        scrollStarted = false;
        scrollStartDelay = millis();
        lastTime = millis();
    }
}

// Fully free cached message data from heap
void clearMessageCache()
{
    std::vector<std::string>().swap(cachedLines);
    std::vector<int>().swap(cachedHeights);
    std::vector<bool>().swap(cachedIsMine);
    std::vector<bool>().swap(cachedIsHeader);
    std::vector<AckStatus>().swap(cachedAckForLine);
    std::vector<MessageBlock>().swap(cachedBlocks);
    cachedLayoutKey = MessageLayoutKey{}; // Its sentinel count can't collide with a real rebuild.
    laidOutTotalHeight = 0;
    laidOutUsableHeight = 0; // Nothing to clamp against until the next draw republishes it.

    // Reset scroll so we rebuild cleanly next time we enter the screen
    resetScrollState();
}

// Current thread state
static ThreadMode currentMode = ThreadMode::ALL;
static int currentChannel = -1;
static uint32_t currentPeer = 0;

// Where the last frame drew each tab, for touch. Emptied every frame, so a frame without the strip has none.
struct TabHit {
    int16_t left, right;
    ThreadTab tab;
};
static std::vector<TabHit> tabHits;
static int16_t tabStripTop = 0, tabStripBottom = 0;
static int tabStripShownScroll = 0, tabStripMaxScroll = 0;
static float tabStripFingerScroll = -1.0f; // set by a drag along the strip; below 0 keeps the active tab in view

// Registry of seen threads for manual toggle
static std::vector<int> seenChannels;
static std::vector<uint32_t> seenPeers;

// Public helper so menus / store can clear stale registries
void clearThreadRegistries()
{
    seenChannels.clear();
    seenPeers.clear();
}

// Setter so other code can switch threads
void setThreadMode(ThreadMode mode, int channel /* = -1 */, uint32_t peer /* = 0 */)
{
    currentMode = mode;
    currentChannel = channel;
    currentPeer = peer;
    didReset = false;             // force reset when mode changes
    tabStripFingerScroll = -1.0f; // bring the newly active tab into view

    // Track channels we’ve seen
    if (mode == ThreadMode::CHANNEL && channel >= 0) {
        if (std::find(seenChannels.begin(), seenChannels.end(), channel) == seenChannels.end()) {
            seenChannels.push_back(channel);
        }
    }

    // Track DMs we’ve seen
    if (mode == ThreadMode::DIRECT && peer != 0) {
        if (std::find(seenPeers.begin(), seenPeers.end(), peer) == seenPeers.end()) {
            seenPeers.push_back(peer);
        }
    }
}

ThreadMode getThreadMode()
{
    return currentMode;
}

int getThreadChannel()
{
    return currentChannel;
}

uint32_t getThreadPeer()
{
    return currentPeer;
}

// Accessors for menuHandler
const std::vector<int> &getSeenChannels()
{
    return seenChannels;
}
const std::vector<uint32_t> &getSeenPeers()
{
    return seenPeers;
}

std::vector<ThreadTab> getActiveThreads()
{
    const uint32_t localNode = nodeDB->getNodeNum();
    uint8_t channelMask = 0;
    std::vector<uint32_t> peers;
    for (const auto &m : messageStore.getLiveMessages()) {
        if (!messageStore.isMessageVisible(m))
            continue;
        if (m.type == MessageType::BROADCAST) {
            if (m.channelIndex < 8)
                channelMask |= (uint8_t)(1u << m.channelIndex);
        } else {
            const uint32_t peer = (m.sender == localNode) ? m.dest : m.sender;
            if (peer != localNode && std::find(peers.begin(), peers.end(), peer) == peers.end())
                peers.push_back(peer);
        }
    }
    std::sort(peers.begin(), peers.end());

    std::vector<ThreadTab> threads;
    threads.reserve(1 + 8 + peers.size());
    threads.push_back({ThreadMode::ALL, -1, 0});
    for (int ch = 0; ch < 8; ++ch) {
        if (channelMask & (1u << ch))
            threads.push_back({ThreadMode::CHANNEL, ch, 0});
    }
    for (uint32_t peer : peers)
        threads.push_back({ThreadMode::DIRECT, -1, peer});
    return threads;
}

static bool isCurrentThread(const ThreadTab &t)
{
    if (t.mode != currentMode)
        return false;
    if (t.mode == ThreadMode::CHANNEL)
        return t.channel == currentChannel;
    if (t.mode == ThreadMode::DIRECT)
        return t.peer == currentPeer;
    return true;
}

void cycleThread()
{
    const std::vector<ThreadTab> threads = getActiveThreads();
    size_t next = 0;
    for (size_t i = 0; i < threads.size(); ++i) {
        if (isCurrentThread(threads[i])) {
            next = (i + 1) % threads.size();
            break;
        }
    }
    setThreadMode(threads[next].mode, threads[next].channel, threads[next].peer);
}

static std::string threadTabLabel(const ThreadTab &t)
{
    char buf[40];
    switch (t.mode) {
    case ThreadMode::CHANNEL: {
        const char *cname = channels.getName(t.channel);
        if (cname && cname[0])
            snprintf(buf, sizeof(buf), "#%s", cname);
        else
            snprintf(buf, sizeof(buf), "#Ch%d", t.channel);
        break;
    }
    case ThreadMode::DIRECT: {
        const meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(t.peer);
        if (nodeInfoLiteHasUser(node) && node->short_name[0])
            snprintf(buf, sizeof(buf), "@%s", node->short_name);
        else
            snprintf(buf, sizeof(buf), "@%04x", (unsigned int)(t.peer & 0xFFFF));
        break;
    }
    default:
        snprintf(buf, sizeof(buf), "All");
        break;
    }
    return buf;
}

// One tab per active conversation, drawn over whatever the scrolled list left beneath it. The strip
// scrolls sideways so the active tab is always fully visible.
static void drawThreadTabs(OLEDDisplay *display, int16_t x, int top, int height, const std::vector<ThreadTab> &tabs)
{
    constexpr int TAB_PAD_X = BASEUI_MESSAGE_TAB_PAD_X;
    const int labelY = top + BASEUI_MESSAGE_TAB_EXTRA_HEIGHT / 2; // centred in a strip taller than the text
    constexpr int TAB_GAP = 1;                                    // The divider column between neighbouring tabs
    const int edge = 2 + BASEUI_BODY_LR_MARGIN;
    const int stripW = SCREEN_WIDTH - edge * 2;

    std::vector<std::string> labels;
    std::vector<int> widths;
    labels.reserve(tabs.size());
    widths.reserve(tabs.size());
    size_t active = 0;
    int tabsW = -TAB_GAP;
    for (size_t i = 0; i < tabs.size(); ++i) {
        labels.push_back(graphics::UIRenderer::truncateStringWithEmotes(display, threadTabLabel(tabs[i]), SCREEN_WIDTH / 3));
        widths.push_back(display->getStringWidth(labels.back().c_str()) + TAB_PAD_X * 2);
        tabsW += widths.back() + TAB_GAP;
        if (isCurrentThread(tabs[i]))
            active = i;
    }

    int activeLeft = 0;
    for (size_t i = 0; i < active; ++i)
        activeLeft += widths[i] + TAB_GAP;
    tabStripMaxScroll = std::max(0, tabsW - stripW);
    const int scroll = tabStripFingerScroll >= 0.0f ? std::min((int)tabStripFingerScroll, tabStripMaxScroll)
                                                    : std::max(0, activeLeft + widths[active] - stripW);
    tabStripShownScroll = scroll;
    tabStripTop = top;
    tabStripBottom = top + height;
    const int firstTabX = x + edge - scroll;
    const int activeX = firstTabX + activeLeft;

    display->setColor(BLACK);
    display->fillRect(x, top, SCREEN_WIDTH, height);
#if GRAPHICS_TFT_COLORING_ENABLED
    // Inactive tabs sit on a faint shade of the body colour; the active one is cut back to the body
    // background so its inverted label stays crisp. Registered after the bubbles so they can't bleed in.
    const uint16_t bodyBg = getThemeBodyBg();
    const uint16_t bodyFg = getThemeBodyFg();
    const uint16_t shade = TFTPalette::mix565(bodyBg, bodyFg, 48);
    const int shadeLeft = std::max<int>(x, firstTabX);
    const int shadeRight = std::min<int>(x + SCREEN_WIDTH, firstTabX + tabsW);
    registerTFTColorRegionDirect(x, top, SCREEN_WIDTH, height, bodyFg, bodyBg);
    if (shadeRight > shadeLeft)
        registerTFTColorRegionDirect(shadeLeft, top, shadeRight - shadeLeft, height - 1, bodyFg, shade);
    registerTFTColorRegionDirect(activeX, top, widths[active], height - 1, bodyFg, bodyBg);
#if BASEUI_NATIVE_RGB565
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    // A vertical gradient, one row at a time: from `from` on the top row to `to` on the bottom one.
    auto gradientRect = [&](int gx, int gw, uint16_t from, uint16_t to) {
        const int rows = height - 1;
        for (int r = 0; r < rows; r++)
            panel->fillRect565(gx, top + r, gw, 1, TFTPalette::mix565(from, to, (uint8_t)(rows > 1 ? r * 255 / (rows - 1) : 0)));
    };
    panel->fillRect565(x, top, SCREEN_WIDTH, height, bodyBg);
    if (shadeRight > shadeLeft) // inactive tabs: a lighter shade fading down into the strip
        gradientRect(shadeLeft, shadeRight - shadeLeft, TFTPalette::mix565(bodyBg, bodyFg, 80),
                     TFTPalette::mix565(bodyBg, bodyFg, 24));
#endif
#endif
    display->setColor(WHITE);

    int tabX = firstTabX;
    for (size_t i = 0; i < tabs.size(); ++i) {
        if (tabX + widths[i] > x && tabX < x + SCREEN_WIDTH) {
            tabHits.push_back({(int16_t)tabX, (int16_t)(tabX + widths[i]), tabs[i]});
            if (i == active) {
#if BASEUI_NATIVE_RGB565 && GRAPHICS_TFT_COLORING_ENABLED
                // The active tab: the body colour shading slightly darker toward the strip, its label in the background.
                gradientRect(tabX, widths[i], bodyFg, TFTPalette::mix565(bodyFg, bodyBg, 80));
                panel->setPenColors(bodyBg, bodyBg);
                display->drawString(tabX + TAB_PAD_X, labelY, labels[i].c_str());
                panel->clearPen();
#else
                display->fillRect(tabX, top, widths[i], height - 1);
                display->setColor(BLACK);
                display->drawString(tabX + TAB_PAD_X, labelY, labels[i].c_str());
                display->setColor(WHITE);
#endif
            } else {
                display->drawString(tabX + TAB_PAD_X, labelY, labels[i].c_str());
            }
        }
        // Divider to the next tab; the active tab's own fill already marks its edges.
        const int dividerX = tabX + widths[i];
        if (i + 1 < tabs.size() && i != active && i + 1 != active && dividerX >= x && dividerX < x + SCREEN_WIDTH)
            display->drawVerticalLine(dividerX, top + 2, height - 5);
        tabX += widths[i] + TAB_GAP;
    }
    display->drawHorizontalLine(x, top + height - 1, SCREEN_WIDTH);
}

bool tabStripContains(int16_t x, int16_t y)
{
    (void)x;
    return !tabHits.empty() && y >= tabStripTop && y < tabStripBottom;
}

bool tapTabStrip(int16_t x, int16_t y)
{
    if (!tabStripContains(x, y))
        return false;
    for (const TabHit &hit : tabHits) {
        if (x >= hit.left && x < hit.right) {
            if (!isCurrentThread(hit.tab))
                setThreadMode(hit.tab.mode, hit.tab.channel, hit.tab.peer);
            break;
        }
    }
    return true; // the strip's padding and dividers are still the strip, not the list under it
}

void dragTabStrip(float dx)
{
    const float from = tabStripFingerScroll >= 0.0f ? tabStripFingerScroll : (float)tabStripShownScroll;
    tabStripFingerScroll = std::max(0.0f, std::min((float)tabStripMaxScroll, from - dx));
}

static int centerYForRow(int y, int size)
{
    int midY = y + (FONT_HEIGHT_SMALL / 2);
    return midY - (size / 2);
}

// Helpers for drawing status marks (thickened strokes)
// The marks were drawn for an 8px box with a 2px stroke; both the stroke and the
// glyph's internal details scale with `size` so they stay legible when enlarged.
static inline int markStroke(int size)
{
    return std::max(1, size / 8);
}

static void drawCheckMark(OLEDDisplay *display, int x, int y, int size)
{
    int topY = centerYForRow(y, size);
    display->setColor(WHITE);
    for (int t = 0; t <= markStroke(size); ++t) {
        display->drawLine(x, topY + size / 2 + t, x + size / 3, topY + size + t);
        display->drawLine(x + size / 3, topY + size + t, x + size, topY + t);
    }
}

static void drawXMark(OLEDDisplay *display, int x, int y, int size = 8)
{
    int topY = centerYForRow(y, size);
    display->setColor(WHITE);
    for (int t = 0; t <= markStroke(size); ++t) {
        display->drawLine(x, topY + t, x + size, topY + size + t);
        display->drawLine(x + size, topY + t, x, topY + size + t);
    }
}

static void drawRelayMark(OLEDDisplay *display, int x, int y, int size = 8)
{
    int r = size / 2;
    int u = markStroke(size);
    int centerY = centerYForRow(y, size) + r;
    int centerX = x + r;
    display->setColor(WHITE);
    display->drawCircle(centerX, centerY, r);
    display->fillRect(centerX, centerY - 2 * u, u, 2 * u);
    display->fillRect(centerX, centerY + 2 * u, u, u);
    display->fillRect(centerX - u, centerY - 4 * u, 3 * u, u);
}

static inline int getRenderedLineWidth(OLEDDisplay *display, const std::string &line, const Emote *emotes, int emoteCount)
{
    return graphics::EmoteRenderer::analyzeLine(display, line, 0, emotes, emoteCount).width;
}

#if GRAPHICS_TFT_COLORING_ENABLED
static void setDarkModeBubbleRoleColors(uint32_t themeId, bool mine)
{
    uint16_t bubbleOnColor;
    uint16_t bubbleOffColor;

    if (themeId == ThemeID::Blue) {
        bubbleOnColor = mine ? TFTPalette::Navy : TFTPalette::White;
        bubbleOffColor = mine ? TFTPalette::SkyBlue : TFTPalette::DeepBlue;
    } else {
        bubbleOnColor = mine ? TFTPalette::Black : getThemeBodyFg();
        bubbleOffColor = mine ? TFTPalette::SkyBlue : TFTPalette::DarkGray;
    }

    setTFTColorRole(TFTColorRole::ActionMenuBody, bubbleOnColor, bubbleOffColor);
}

static void registerRoundedBubbleFillRegion(int x, int y, int w, int h, int radius)
{
    if (w <= 0 || h <= 0) {
        return;
    }

    if (radius <= 0 || w < 3 || h < 3) {
        registerTFTColorRegion(TFTColorRole::ActionMenuBody, x, y, w, h);
        return;
    }

    // Keep region count low so we don't churn MAX_TFT_COLOR_REGIONS while
    // scrolling long message lists (which can flatten older bubble corners).
    int capRows = 0;
    if (radius >= 4 && h >= 5) {
        capRows = 2; // 5 regions total (2 top caps + middle + 2 bottom caps)
    } else if (radius >= 2 && h >= 3) {
        capRows = 1; // 3 regions total
    }
    if (capRows <= 0) {
        registerTFTColorRegion(TFTColorRole::ActionMenuBody, x, y, w, h);
        return;
    }

    for (int row = 0; row < capRows; ++row) {
        int inset = 0;
        if (radius >= 4) {
            inset = (row == 0) ? 2 : 1;
        } else if (radius >= 2) {
            inset = 1;
        }
        const int stripW = w - (inset * 2);
        if (stripW <= 0) {
            continue;
        }

        const int topY = y + row;
        registerTFTColorRegion(TFTColorRole::ActionMenuBody, x + inset, topY, stripW, 1);

        const int bottomY = y + h - 1 - row;
        if (bottomY != topY) {
            registerTFTColorRegion(TFTColorRole::ActionMenuBody, x + inset, bottomY, stripW, 1);
        }
    }

    const int middleY = y + capRows;
    const int middleH = h - (capRows * 2);
    if (middleH > 0) {
        registerTFTColorRegion(TFTColorRole::ActionMenuBody, x, middleY, w, middleH);
    }
}

#if BASEUI_NATIVE_RGB565
// Top-to-bottom gradient in exactly the rounded shape registerRoundedBubbleFillRegion() claims. It is explicit
// colour, so the bubble's region still colours the text drawn over it but leaves the fill alone.
static void paintBubbleGradient(OLEDDisplay *display, int x, int y, int w, int h, int radius, bool mine)
{
    if (w <= 0 || h <= 0)
        return;
    uint16_t top, bottom;
    getThemeBubbleGradient(mine, top, bottom);
    int capRows = 0;
    if (radius > 0 && w >= 3 && h >= 3) {
        if (radius >= 4 && h >= 5)
            capRows = 2;
        else if (radius >= 2)
            capRows = 1;
    }
    TFTDisplay *const panel = static_cast<TFTDisplay *>(display);
    for (int row = 0; row < h; ++row) {
        const int edgeRow = std::min(row, h - 1 - row);
        int inset = 0;
        if (edgeRow < capRows)
            inset = (radius >= 4) ? (edgeRow == 0 ? 2 : 1) : 1;
        const uint8_t t = static_cast<uint8_t>(h > 1 ? row * 255 / (h - 1) : 0);
        panel->fillRect565(x + inset, y + row, w - inset * 2, 1, TFTPalette::mix565(top, bottom, t));
    }
}
#endif
#endif

static int getDrawnLinePixelBottom(int lineTopY, const std::string &line, bool isHeaderLine)
{
    if (isHeaderLine) {
        return lineTopY + (FONT_HEIGHT_SMALL - 1);
    }

    const int tallest = graphics::EmoteRenderer::analyzeLine(nullptr, line, FONT_HEIGHT_SMALL, emotes, numEmotes).tallestHeight;

    const int lineHeight = std::max(FONT_HEIGHT_SMALL, tallest);
    const int iconTop = lineTopY + (lineHeight - tallest) / 2;

    return iconTop + tallest - 1;
}

static std::vector<MessageBlock> buildMessageBlocks(const std::vector<bool> &isHeaderVec, const std::vector<bool> &isMineVec)
{
    std::vector<MessageBlock> blocks;
    if (isHeaderVec.empty())
        return blocks;

    size_t start = 0;
    bool mine = isMineVec[0];

    for (size_t i = 1; i < isHeaderVec.size(); ++i) {
        if (isHeaderVec[i]) {
            MessageBlock b;
            b.start = start;
            b.end = i - 1;
            b.mine = mine;
            blocks.push_back(b);

            start = i;
            mine = isMineVec[i];
        }
    }

    MessageBlock last;
    last.start = start;
    last.end = isHeaderVec.size() - 1;
    last.mine = mine;
    blocks.push_back(last);

    return blocks;
}

static void drawMessageScrollbar(OLEDDisplay *display, int visibleHeight, int totalHeight, int scrollOffset, int startY,
                                 int16_t x)
{
    if (totalHeight <= visibleHeight)
        return; // no scrollbar needed

    int scrollbarX = x + display->getWidth() - 2;
    int scrollbarHeight = visibleHeight;
    int thumbHeight = std::max(6, (scrollbarHeight * visibleHeight) / totalHeight);
    int maxScroll = std::max(1, totalHeight - visibleHeight);
    int thumbY = startY + (scrollbarHeight - thumbHeight) * scrollOffset / maxScroll;

    for (int i = 0; i < thumbHeight; i++) {
        display->setPixel(scrollbarX, thumbY + i);
    }
}

void drawTextMessageFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    // Ensure any boot-relative timestamps are upgraded if RTC is valid
    messageStore.upgradeBootRelativeTimestamps();
    tabHits.clear(); // refilled below if the tab strip is drawn

    if (!didReset) {
        resetScrollState();
        didReset = true;
    }

    // Clear the unread message indicator when viewing the message
    hasUnreadMessage = false;

    // Filter messages based on thread mode
    std::deque<StoredMessage> filtered;
    for (const auto &m : messageStore.getLiveMessages()) {
        if (!messageStore.isMessageVisible(m))
            continue;
        bool include = false;
        switch (currentMode) {
        case ThreadMode::ALL:
            include = true;
            break;
        case ThreadMode::CHANNEL:
            if (m.type == MessageType::BROADCAST && (int)m.channelIndex == currentChannel)
                include = true;
            break;
        case ThreadMode::DIRECT:
            if (m.dest != NODENUM_BROADCAST && (m.sender == currentPeer || m.dest == currentPeer))
                include = true;
            break;
        }
        if (include)
            filtered.push_back(m);
    }

    clearForFrame(display, state);
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->setFont(FONT_SMALL);
    const bool compactPanel = graphics::isCompactPanel(display);
    // Compact panels: no header and no bottom nav row anymore (see UIRenderer::drawNavigationBar), full height available.
    const int navHeight = compactPanel ? 0 : FONT_HEIGHT_SMALL + BASEUI_BELOW_HEADER_MARGIN + BASEUI_HEADER_MARGIN;
    const int scrollBottom = SCREEN_HEIGHT - navHeight;
    constexpr int LEFT_MARGIN = 2 + BASEUI_BODY_LR_MARGIN;
    constexpr int RIGHT_MARGIN = 2 + BASEUI_BODY_LR_MARGIN;
    constexpr int SCROLLBAR_WIDTH = 3;
    constexpr int BUBBLE_PAD_X = 3;
    constexpr int BUBBLE_PAD_Y = 4;
    constexpr int BUBBLE_PAD_TOP_HEADER = 1;
    constexpr int BUBBLE_RADIUS = 4;
    constexpr int BUBBLE_MIN_W = 24;
    constexpr int BUBBLE_TEXT_INDENT = 2;

    // Compact panels have no header to hang the tabs from, and no rows to spare.
    const std::vector<ThreadTab> tabs = compactPanel ? std::vector<ThreadTab>() : getActiveThreads();
    const bool showTabs = tabs.size() > 1;
    const int tabBarHeight = showTabs ? FONT_HEIGHT_SMALL + 1 + BASEUI_MESSAGE_TAB_EXTRA_HEIGHT : 0;

    // Vertical anchor for the first line of content.
#if BASEUI_BELOW_HEADER_MARGIN > 0
    // These variants draw a header taller than the generic first-line offset, so anchoring
    // there tucked the topmost bubble - and the text inside it - underneath it. Sit directly
    // on the header's painted bottom edge (drawCommonHeader fills down to headerHeight) and
    // deliberately skip the below-header margin other screens reserve, leaving only enough
    // room for the bubble's own top padding so the clamp further down is a no-op.
    const int contentTop = FONT_HEIGHT_SMALL + 1 + BASEUI_HEADER_MARGIN + tabBarHeight;
    const int firstLineTop = contentTop + 1 + BUBBLE_PAD_TOP_HEADER;
#else
    // Compact panels draw no header, so content starts at the very top of the panel.
    const int contentTop = navHeight + tabBarHeight;
    const int firstLineTop = compactPanel ? 0 : getTextPositions(display)[1] + tabBarHeight;
#endif

    // The viewport is the band actually drawn into: firstLineTop down to scrollBottom. Deliberately
    // shared by both branches above - this used to be scrollBottom alone wherever
    // BASEUI_BELOW_HEADER_MARGIN was 0, which overstated it by the header offset on every board
    // that leaves the margin at its default (t-deck among them). An overstated viewport understates
    // scrollLimit(), and since newest-last *rests* at that limit, the newest message - the one that
    // must always be readable - sat clipped by the panel edge by exactly the header offset. Compact
    // panels are unaffected either way: their firstLineTop is 0, so this is the same scrollBottom
    // they always got.
    const int usableHeight = scrollBottom - firstLineTop;

    // Check if bubbles are enabled
    const bool showBubbles = config.display.enable_message_bubbles && !compactPanel;
    const bool orderNewestLast = isNewestLast();
    const int textIndent = showBubbles ? (BUBBLE_PAD_X + BUBBLE_TEXT_INDENT) : LEFT_MARGIN;

    // Centred boxes live in a band that is symmetric about the panel centre, so both
    // senders wrap to the same width - otherwise the scrollbar side wraps wider than the
    // band and the box gets clipped rather than centred.
    [[maybe_unused]] constexpr int BUBBLE_EDGE_INSET =
        (LEFT_MARGIN > (SCROLLBAR_WIDTH + RIGHT_MARGIN)) ? LEFT_MARGIN : (SCROLLBAR_WIDTH + RIGHT_MARGIN);

    // Derived widths
#if BASEUI_CENTER_MESSAGE_BUBBLES
    const int leftTextWidth = SCREEN_WIDTH - (BUBBLE_EDGE_INSET * 2) - (showBubbles ? (textIndent * 2) : 0);
    const int rightTextWidth = leftTextWidth;
#else
    // Wrap to the same budget the bubble is capped at below, or a long message would wrap wider
    // than the bubble containing it and be clipped instead of the bubble growing to fit.
    const int leftTextWidth = ((SCREEN_WIDTH - LEFT_MARGIN - RIGHT_MARGIN) * BASEUI_MESSAGE_BUBBLE_MAX_PCT / 100) -
                              (showBubbles ? (BUBBLE_PAD_X * 2) : 0);
    const int rightTextWidth =
        (SCREEN_WIDTH - LEFT_MARGIN - RIGHT_MARGIN - SCROLLBAR_WIDTH) * BASEUI_MESSAGE_BUBBLE_MAX_PCT / 100;
#endif

    // Title string depending on mode
    char titleStr[48];
    snprintf(titleStr, sizeof(titleStr), "Messages");
    switch (currentMode) {
    case ThreadMode::ALL:
        snprintf(titleStr, sizeof(titleStr), "Messages");
        break;
    case ThreadMode::CHANNEL: {
        const char *cname = channels.getName(currentChannel);
        if (cname && cname[0]) {
            snprintf(titleStr, sizeof(titleStr), "#%s", cname);
        } else {
            snprintf(titleStr, sizeof(titleStr), "Ch%d", currentChannel);
        }
        break;
    }
    case ThreadMode::DIRECT: {
        meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(currentPeer);
        if (nodeInfoLiteHasUser(node) && node->short_name[0]) {
            snprintf(titleStr, sizeof(titleStr), "@%s", node->short_name);
        } else {
            snprintf(titleStr, sizeof(titleStr), "@%08x", currentPeer);
        }
        break;
    }
    }

    if (filtered.empty()) {
        // If current conversation is empty go back to ALL view
        if (currentMode != ThreadMode::ALL) {
            setThreadMode(ThreadMode::ALL);
            resetScrollState();
            return; // Next draw will rerun in ALL mode
        }

        // Still in ALL mode and no messages at all → show placeholder
        graphics::drawCommonHeader(display, x, y, titleStr);
        didReset = false;
        const char *messageString = "No messages";
        int center_text = x + (SCREEN_WIDTH / 2) - (display->getStringWidth(messageString) / 2);
        display->drawString(center_text, getTextPositions(display)[2], messageString);
        return;
    }

    // Everything the laid-out lines depend on. Rebuilding is the expensive part of this frame, so
    // it only happens when one of these actually changes - see cachedLines and friends. The hash
    // covers ack status because a delivery receipt changes the mark drawn on a line.
    MessageLayoutKey layoutKey;
    layoutKey.messageCount = (uint32_t)filtered.size();
    layoutKey.mode = (int)currentMode;
    layoutKey.channel = currentChannel;
    layoutKey.peer = currentPeer;
    layoutKey.width = (int16_t)SCREEN_WIDTH;
    layoutKey.height = (int16_t)SCREEN_HEIGHT;
    layoutKey.bubbles = showBubbles;
    layoutKey.compact = compactPanel;
    layoutKey.newestLast = orderNewestLast;
    {
        uint32_t h = 2166136261u; // FNV-1a
        for (const auto &m : filtered) {
            const uint32_t words[] = {
                m.timestamp,           m.sender, m.dest, (uint32_t)m.channelIndex, (uint32_t)m.ackStatus, (uint32_t)m.textOffset,
                (uint32_t)m.textLength};
            for (uint32_t w : words) {
                h ^= w;
                h *= 16777619u;
            }
        }
        layoutKey.contentHash = h;
    }

    const bool layoutValid = !cachedLines.empty() && cachedLayoutKey == layoutKey;

    // Bound to the caches so the drawing code below is unchanged whether we rebuilt or not.
    std::vector<bool> &isMine = cachedIsMine;
    std::vector<bool> &isHeader = cachedIsHeader;
    std::vector<AckStatus> &ackForLine = cachedAckForLine;
    std::vector<MessageBlock> &blocks = cachedBlocks;

    if (!layoutValid) {
        // Build lines for filtered messages (newest first)
        std::vector<std::string> allLines;
        isMine.clear();
        isHeader.clear();
        ackForLine.clear();
        // Hard limit on total cached lines to prevent unbounded growth from a single long message.
        // Reserve to the actual cache cap up front, because a single message can expand to many more
        // wrapped display lines than a small per-message estimate would predict. For a display
        // rendering only ~5-30 lines at a time, caching more than this limit wastes heap. Stop
        // appending once we reach MAX_CACHED_LINES to prevent a single message from blowing out the
        // heap.
        constexpr size_t MAX_CACHED_LINES = 100U; // ~5-6KB for std::string overhead on 32-bit (if each ~50-60 bytes avg)
        allLines.reserve(MAX_CACHED_LINES);
        isMine.reserve(MAX_CACHED_LINES);
        isHeader.reserve(MAX_CACHED_LINES);
        ackForLine.reserve(MAX_CACHED_LINES);

        // First line index of each message, in the order they're emitted below (always newest-first).
        // Newest-last order is produced by reversing these groups afterwards - see below for why.
        std::vector<size_t> groupStart;
        groupStart.reserve(filtered.size());

        for (auto it = filtered.rbegin(); it != filtered.rend(); ++it) {
            const auto &m = *it;
            groupStart.push_back(allLines.size());

            // Channel / destination labeling
            char chanType[32] = "";
            if (currentMode == ThreadMode::ALL) {
                if (m.dest == NODENUM_BROADCAST) {
                    const char *name = channels.getName(m.channelIndex);
                    if (currentResolution == ScreenResolution::Low || currentResolution == ScreenResolution::UltraLow) {
                        if (strcmp(name, "ShortTurbo") == 0)
                            name = "ShortT";
                        else if (strcmp(name, "ShortSlow") == 0)
                            name = "ShortS";
                        else if (strcmp(name, "ShortFast") == 0)
                            name = "ShortF";
                        else if (strcmp(name, "MediumSlow") == 0)
                            name = "MedS";
                        else if (strcmp(name, "MediumFast") == 0)
                            name = "MedF";
                        else if (strcmp(name, "LongSlow") == 0)
                            name = "LongS";
                        else if (strcmp(name, "LongFast") == 0)
                            name = "LongF";
                        else if (strcmp(name, "LongTurbo") == 0)
                            name = "LongT";
                        else if (strcmp(name, "LongMod") == 0)
                            name = "LongM";
                    }
                    snprintf(chanType, sizeof(chanType), "#%s", name);
                } else {
                    snprintf(chanType, sizeof(chanType), "(DM)");
                }
            }

            // Calculate how long ago
            uint32_t nowSecs = getValidTime(RTCQuality::RTCQualityDevice, true);
            uint32_t seconds = 0;
            bool invalidTime = true;

            if (m.timestamp > 0 && nowSecs > 0) {
                if (nowSecs >= m.timestamp) {
                    seconds = nowSecs - m.timestamp;
                    invalidTime = (seconds > 315360000); // >10 years
                } else {
                    uint32_t ahead = m.timestamp - nowSecs;
                    if (ahead <= 600) { // allow small skew
                        seconds = 0;
                        invalidTime = false;
                    }
                }
            } else if (m.timestamp > 0 && nowSecs == 0) {
                // RTC not valid: only trust boot-relative if same boot
                uint32_t bootNow = Time::getUptimeSecs();
                if (m.isBootRelative && m.timestamp <= bootNow) {
                    seconds = bootNow - m.timestamp;
                    invalidTime = false;
                } else {
                    invalidTime = true; // old persisted boot-relative, ignore until healed
                }
            }

            char timeBuf[16];
            if (invalidTime) {
                snprintf(timeBuf, sizeof(timeBuf), "???");
            } else if (seconds < 60) {
                snprintf(timeBuf, sizeof(timeBuf), "%us", seconds);
            } else if (seconds < 3600) {
                snprintf(timeBuf, sizeof(timeBuf), "%um", seconds / 60);
            } else if (seconds < 86400) {
                snprintf(timeBuf, sizeof(timeBuf), "%uh", seconds / 3600);
            } else {
                snprintf(timeBuf, sizeof(timeBuf), "%ud", seconds / 86400);
            }

            // Build header line for this message
            meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(m.sender);
            meshtastic_NodeInfoLite *node_recipient = nodeDB->getMeshNode(m.dest);

            char senderName[64] = "";
            if (nodeInfoLiteHasUser(node)) {
                if (node->long_name[0]) {
                    strncpy(senderName, node->long_name, sizeof(senderName) - 1);
                } else if (node->short_name[0]) {
                    strncpy(senderName, node->short_name, sizeof(senderName) - 1);
                }
                senderName[sizeof(senderName) - 1] = '\0';
            }
            if (!senderName[0]) {
                snprintf(senderName, sizeof(senderName), "(%08x)", m.sender);
            }

            // If this is *our own* message, override senderName to who the recipient was
            bool mine = (m.sender == nodeDB->getNodeNum());
            if (mine && nodeInfoLiteHasUser(node_recipient)) {
                if (node_recipient->long_name[0]) {
                    strncpy(senderName, node_recipient->long_name, sizeof(senderName) - 1);
                    senderName[sizeof(senderName) - 1] = '\0';
                } else if (node_recipient->short_name[0]) {
                    strncpy(senderName, node_recipient->short_name, sizeof(senderName) - 1);
                    senderName[sizeof(senderName) - 1] = '\0';
                }
            }
            // If recipient info is missing/empty, prefer a recipient identifier for outbound messages.
            if (mine &&
                (!nodeInfoLiteHasUser(node_recipient) || (!node_recipient->long_name[0] && !node_recipient->short_name[0]))) {
                snprintf(senderName, sizeof(senderName), "(%08x)", m.dest);
            }

            // Shrink Sender name if needed; compact panels put it on its own line, so no sharing with timeBuf/chanType.
            int availWidth = compactPanel ? (mine ? rightTextWidth : leftTextWidth)
                                          : (mine ? rightTextWidth : leftTextWidth) - display->getStringWidth(timeBuf) -
                                                display->getStringWidth(chanType);
            // Compact panels hard-cut (no "...") so drop its width reservation too.
            availWidth -= graphics::UIRenderer::measureStringWithEmotes(display, compactPanel ? "*@" : "  *@...");
            if (availWidth < 0)
                availWidth = 0;
            char truncatedSender[64];
            graphics::UIRenderer::truncateStringWithEmotes(display, senderName, truncatedSender, sizeof(truncatedSender),
                                                           availWidth, compactPanel ? "" : "...");

            // Determine signed-message prefix before building the header line, since it needs to go
            // at the front of headerStr rather than appended after (strncat only appends at the end).
            const char *signPrefix = "";
#if !(MESHTASTIC_EXCLUDE_PKI_KEYGEN || MESHTASTIC_EXCLUDE_PKI)
            bool is_xeddsa_signed = m.xeddsaSigned;
            if (is_xeddsa_signed) {
                signPrefix = "*";
            }
#endif

            if (compactPanel) {
                // Time and sender don't fit on one line at this width - time first, name below.
                allLines.push_back(timeBuf);
                isMine.push_back(mine);
                isHeader.push_back(true);
                ackForLine.push_back(AckStatus::NONE); // ack mark shown on the name line instead

                char nameLine[80] = "";
                if (mine) {
                    if (currentMode == ThreadMode::ALL) {
                        if (strcmp(chanType, "(DM)") == 0) {
                            snprintf(nameLine, sizeof(nameLine), "to %s", truncatedSender);
                        } else {
                            snprintf(nameLine, sizeof(nameLine), "to %s", chanType);
                        }
                    }
                } else {
                    snprintf(nameLine, sizeof(nameLine), chanType[0] ? "%s%s@%s" : "%s%s", signPrefix, truncatedSender, chanType);
                }

                if (nameLine[0]) {
                    allLines.push_back(nameLine);
                    isMine.push_back(mine);
                    isHeader.push_back(true);
                    ackForLine.push_back(m.ackStatus);
                } else {
                    // Nothing to show on a second line (e.g. "mine" in ALL mode) - move the ack mark back.
                    ackForLine.back() = m.ackStatus;
                }
            } else {
                // Final header line
                char headerStr[128];
                if (mine) {
                    if (currentMode == ThreadMode::ALL) {
                        if (strcmp(chanType, "(DM)") == 0) {
                            snprintf(headerStr, sizeof(headerStr), "%s to %s", timeBuf, truncatedSender);
                        } else {
                            snprintf(headerStr, sizeof(headerStr), "%s to %s", timeBuf, chanType);
                        }
                    } else {
                        snprintf(headerStr, sizeof(headerStr), "%s", timeBuf);
                    }
                } else {
                    snprintf(headerStr, sizeof(headerStr), chanType[0] ? "%s %s@%s %s" : "%s %s@%s", timeBuf, signPrefix,
                             truncatedSender, chanType);
                }

                allLines.push_back(headerStr);
                isMine.push_back(mine);
                isHeader.push_back(true);
                ackForLine.push_back(m.ackStatus);
            }

            const char *msgText = MessageStore::getText(m);

            int wrapWidth = mine ? rightTextWidth : leftTextWidth;
            std::vector<std::string> wrapped = generateLines(display, "", msgText, wrapWidth);
            // Per-message wrap-line limit: even if wrapping produces many lines, cap them to prevent
            // a single long message from consuming most or all of the cache.
            constexpr size_t MAX_WRAPPED_LINES_PER_MSG = 20U;
            size_t wrappedCount = 0;
            for (auto &ln : wrapped) {
                if (allLines.size() >= MAX_CACHED_LINES || wrappedCount >= MAX_WRAPPED_LINES_PER_MSG)
                    break; // Cache limit or per-message limit reached; stop adding lines from this message
                allLines.emplace_back(std::move(ln));
                isMine.push_back(mine);
                isHeader.push_back(false);
                ackForLine.push_back(AckStatus::NONE);
                ++wrappedCount;
            }
        }

        // Messages are always *collected* newest-first, because that is what makes the
        // MAX_CACHED_LINES / MAX_WRAPPED_LINES_PER_MSG caps above spend the budget on the newest
        // messages and drop the oldest. Walking `filtered` forwards instead would invert that and
        // truncate away exactly the messages the user came to read, so newest-last order is built
        // by reversing whole messages here, once the caps have already been applied.
        if (orderNewestLast && groupStart.size() > 1) {
            std::vector<std::string> orderedLines;
            std::vector<bool> orderedMine, orderedHeader;
            std::vector<AckStatus> orderedAck;
            orderedLines.reserve(allLines.size());
            orderedMine.reserve(allLines.size());
            orderedHeader.reserve(allLines.size());
            orderedAck.reserve(allLines.size());

            for (size_t g = groupStart.size(); g-- > 0;) {
                const size_t from = groupStart[g];
                const size_t to = (g + 1 < groupStart.size()) ? groupStart[g + 1] : allLines.size();
                for (size_t i = from; i < to; ++i) {
                    orderedLines.emplace_back(std::move(allLines[i]));
                    orderedMine.push_back(isMine[i]);
                    orderedHeader.push_back(isHeader[i]);
                    orderedAck.push_back(ackForLine[i]);
                }
            }

            allLines.swap(orderedLines);
            isMine.swap(orderedMine);
            isHeader.swap(orderedHeader);
            ackForLine.swap(orderedAck);
        }

        // Cache lines and heights
        cachedLines.swap(allLines);
        cachedHeights = calculateLineHeights(cachedLines, emotes, isHeader);
        if (compactPanel) {
            for (size_t i = 0; i < cachedHeights.size(); ++i) {
                if (isHeader[i]) {
                    cachedHeights[i] = 10;
                }
            }
        }

        blocks = buildMessageBlocks(isHeader, isMine);
        cachedLayoutKey = layoutKey;
    }

    // Scrolling logic (unchanged)
    int totalHeight = 0;
    for (size_t i = 0; i < cachedHeights.size(); ++i)
        totalHeight += cachedHeights[i];
    int usableScrollHeight = usableHeight;

    // Publish the geometry the scroll handlers clamp against, so a finger can land the list exactly
    // where the renderer rests it instead of on its own estimate of the viewport.
    laidOutTotalHeight = totalHeight;
    laidOutUsableHeight = usableScrollHeight;

    int scrollStop = scrollLimit();

    // Where the list sits at rest, and which way the auto-scroll sweep then walks away from it.
    // Newest-first rests at the top and sweeps down through history; newest-last rests at the
    // bottom and sweeps up. Both end the sweep at the opposite end and snap back after the pause.
    const float restScroll = orderNewestLast ? (float)scrollStop : 0.0f;

    if (pendingScrollToEnd) {
        // resetScrollState() left scrollY at 0 because it had no laid-out lines to measure. Now we do.
        pendingScrollToEnd = false;
        scrollY = restScroll;
    }

#if !BASEUI_EINK_LAYOUT
    uint32_t now = millis();
    float delta = (now - lastTime) / 400.0f;
    lastTime = now;
    const float scrollSpeed = 2.0f;
    const float sweepEnd = orderNewestLast ? 0.0f : (float)scrollStop;

    if (scrollStartDelay == 0)
        scrollStartDelay = now;
    if (!scrollStarted && now - scrollStartDelay > 2000)
        scrollStarted = true;

    if (!manualScrolling && totalHeight > usableScrollHeight) {
        if (scrollStarted) {
            if (!waitingToReset) {
                scrollY += orderNewestLast ? -(delta * scrollSpeed) : (delta * scrollSpeed);
                if (orderNewestLast ? (scrollY <= sweepEnd) : (scrollY >= sweepEnd)) {
                    scrollY = sweepEnd;
                    waitingToReset = true;
                    pauseStart = lastTime;
                }
            } else if (lastTime - pauseStart > 3000) {
                scrollY = restScroll;
                waitingToReset = false;
                scrollStarted = false;
                scrollStartDelay = lastTime;
            }
        }
    } else if (!manualScrolling) {
        scrollY = restScroll;
    }
#else
    // E-Ink: no autoscroll (it would refresh the panel continuously), but keep where UP/DOWN scrolled to;
    // otherwise park the list on the newest message at whichever end it lives.
    if (!manualScrolling)
        scrollY = restScroll;
    waitingToReset = false;
    scrollStarted = false;
    lastTime = millis();
#endif

    int finalScroll = (int)scrollY;
    int yOffset = -finalScroll + firstLineTop;
    // Culling boundary - deliberately the panel edge, not scrollBottom.
    //
    // scrollBottom sits navHeight above the bottom, which on variants with generous header margins
    // is ~50px of otherwise empty panel. Culling there meant a line or bubble was skipped entirely
    // until its top crossed that boundary and then drawn in full the instant it did, so content
    // appeared to pop into existence part-way up the screen rather than sliding in from the edge.
    // Nothing paints that band to hide the effect either: drawCommonFooter() only draws when the
    // API is connected, and the nav bar is a brief, icon-width overlay.
    //
    // Only culling changes. usableHeight above still measures from scrollBottom, so how far the
    // list scrolls, and where it stops, are exactly as before.
    const int contentBottom = SCREEN_HEIGHT;
    const int rightEdge = x + SCREEN_WIDTH - SCROLLBAR_WIDTH - RIGHT_MARGIN;
    // The left end of the content span. rightEdge already insets for the scrollbar and RIGHT_MARGIN,
    // so anchoring left-hand blocks at plain x left them flush against the panel while right-hand
    // ones were inset - and made blockSpan LEFT_MARGIN wider than the area actually available.
    const int contentLeft = x + LEFT_MARGIN;
    const int bubbleGapY = std::max(1, MESSAGE_BLOCK_GAP / 2);
#if GRAPHICS_TFT_COLORING_ENABLED
    const uint32_t themeId = getActiveTheme().id;
    // Blue is a dark variant but uses full frame inversion, Keep it on the same filled bubble style as Default Dark.
    const bool useDarkModeBubbleFill = showBubbles && (!isThemeFullFrameInvert() || themeId == ThemeID::Blue);
#endif

    std::vector<int> lineTop;
    lineTop.resize(cachedLines.size());
    {
        int acc = 0;
        for (size_t i = 0; i < cachedLines.size(); ++i) {
            lineTop[i] = yOffset + acc;
            acc += cachedHeights[i];
        }
    }

    // Horizontal geometry per message block, resolved once so the bubble outline and the
    // text inside it can never drift apart. innerPad is the bubble's own padding, or 0 when
    // bubbles are off and the "box" is just the text extent.
    const int innerPad = showBubbles ? textIndent : 0;
    const int blockSpan = rightEdge - contentLeft;
    std::vector<int> blockLeft(blocks.size(), contentLeft);
    std::vector<int> blockWidth(blocks.size(), blockSpan);
    std::vector<int> lineBlock(cachedLines.size(), -1);
    for (size_t bi = 0; bi < blocks.size(); ++bi) {
        const auto &b = blocks[bi];
        if (b.start >= cachedLines.size() || b.end >= cachedLines.size() || b.start > b.end)
            continue;

        int maxLineW = 0;
        for (size_t i = b.start; i <= b.end; ++i) {
            lineBlock[i] = static_cast<int>(bi);
            int w;
            if (isHeader[i]) {
                w = graphics::UIRenderer::measureStringWithEmotes(display, cachedLines[i].c_str());
                if (b.mine)
                    w += 12 * BASEUI_ICON_SCALE; // room for ACK/NACK/relay mark
            } else {
                w = getRenderedLineWidth(display, cachedLines[i], emotes, numEmotes);
            }
            maxLineW = std::max(maxLineW, w);
        }

        int width = showBubbles ? std::max(BUBBLE_MIN_W, maxLineW + (innerPad * 2)) : maxLineW;
#if BASEUI_CENTER_MESSAGE_BUBBLES
        // Centre on the panel's own midpoint, not the midpoint of the content span - the
        // scrollbar makes that span asymmetric, which is what left boxes looking off-centre.
        width = std::min(width, SCREEN_WIDTH - (BUBBLE_EDGE_INSET * 2));
        blockLeft[bi] = x + (SCREEN_WIDTH - width) / 2;
#else
        // Anchored to its sender's edge, leaving the rest of the span as a gutter on the far side.
        width = std::min(width, blockSpan * BASEUI_MESSAGE_BUBBLE_MAX_PCT / 100);
        blockLeft[bi] = b.mine ? (rightEdge - width) : contentLeft;
#endif
        blockWidth[bi] = width;
    }

    // Draw bubbles (only if enabled)
    if (showBubbles) {
        for (size_t bi = 0; bi < blocks.size(); ++bi) {
            const auto &b = blocks[bi];
            if (b.start >= cachedLines.size() || b.end >= cachedLines.size() || b.start > b.end)
                continue;

            int visualTop = lineTop[b.start];

            int topY;
            if (isHeader[b.start]) {
                // Header start
                topY = visualTop - BUBBLE_PAD_TOP_HEADER;
            } else {
                // Body start
                const bool thisLineHasEmote =
                    graphics::EmoteRenderer::analyzeLine(nullptr, cachedLines[b.start].c_str(), 0, emotes, numEmotes).hasEmote;
                if (thisLineHasEmote) {
                    constexpr int EMOTE_PADDING_ABOVE = 4;
                    visualTop -= EMOTE_PADDING_ABOVE;
                }
                topY = visualTop - BUBBLE_PAD_Y;
            }
            int visualBottom = getDrawnLinePixelBottom(lineTop[b.end], cachedLines[b.end], isHeader[b.end]);
            int bottomY = visualBottom + BUBBLE_PAD_Y;

            // On high-res screens, keep a 1px gap under the header
            if (currentResolution == ScreenResolution::High) {
                const int minTopY = contentTop + 1;
                if (topY < minTopY) {
                    // Preserve bubble height when we push it down from the header.
                    const int shift = minTopY - topY;
                    topY = minTopY;
                    bottomY += shift;
                }
            }

            if (bi + 1 < blocks.size()) {
                int nextHeaderIndex = (int)blocks[bi + 1].start;
                int nextTop = lineTop[nextHeaderIndex];
                int maxBottom = nextTop - 1 - bubbleGapY;
                if (bottomY > maxBottom)
                    bottomY = maxBottom;
            }

            if (bottomY <= topY + 2)
                continue;

            if (bottomY < contentTop || topY > contentBottom - 1)
                continue;

            const int bubbleX = blockLeft[bi];
            const int bubbleW = blockWidth[bi];
            const int bubbleH = (bottomY - topY) + 1;

            // Draw rounded rectangle bubble
            if (bubbleW > BUBBLE_RADIUS * 2 && bubbleH > BUBBLE_RADIUS * 2) {
                const int r = BUBBLE_RADIUS;
                const int bx = bubbleX;
                const int by = topY;
                const int bw = bubbleW;
                const int bh = bubbleH;
#if GRAPHICS_TFT_COLORING_ENABLED
                const bool drawBubbleOutline = !useDarkModeBubbleFill;
#else
                const bool drawBubbleOutline = true;
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
                if (useDarkModeBubbleFill) {
                    setDarkModeBubbleRoleColors(themeId, b.mine);
                    registerRoundedBubbleFillRegion(bx, by, bw, bh, r);
#if BASEUI_NATIVE_RGB565
                    paintBubbleGradient(display, bx, by, bw, bh, r, b.mine);
#endif
                }
#endif

                if (drawBubbleOutline) {
                    // Draw the 4 corner arcs using drawCircleQuads
                    display->drawCircleQuads(bx + r, by + r, r, 0x2);                   // Top-left
                    display->drawCircleQuads(bx + bw - r - 1, by + r, r, 0x1);          // Top-right
                    display->drawCircleQuads(bx + r, by + bh - r - 1, r, 0x4);          // Bottom-left
                    display->drawCircleQuads(bx + bw - r - 1, by + bh - r - 1, r, 0x8); // Bottom-right

                    // Draw the 4 edges between corners
                    display->drawHorizontalLine(bx + r, by, bw - 2 * r);          // Top edge
                    display->drawHorizontalLine(bx + r, by + bh - 1, bw - 2 * r); // Bottom edge
                    display->drawVerticalLine(bx, by + r, bh - 2 * r);            // Left edge
                    display->drawVerticalLine(bx + bw - 1, by + r, bh - 2 * r);   // Right edge
                }
            } else if (bubbleW > 1 && bubbleH > 1) {
                // Fallback to simple rectangle for very small bubbles
#if GRAPHICS_TFT_COLORING_ENABLED
                const bool drawBubbleOutline = !useDarkModeBubbleFill;
#else
                const bool drawBubbleOutline = true;
#endif
#if GRAPHICS_TFT_COLORING_ENABLED
                if (useDarkModeBubbleFill) {
                    setDarkModeBubbleRoleColors(themeId, b.mine);
                    registerTFTColorRegion(TFTColorRole::ActionMenuBody, bubbleX, topY, bubbleW, bubbleH);
#if BASEUI_NATIVE_RGB565
                    paintBubbleGradient(display, bubbleX, topY, bubbleW, bubbleH, 0, b.mine);
#endif
                }
#endif
                if (drawBubbleOutline) {
                    display->drawRect(bubbleX, topY, bubbleW, bubbleH);
                }
            }
        }
    } // end if (showBubbles)
#if GRAPHICS_TFT_COLORING_ENABLED
    if (useDarkModeBubbleFill) {
        // Restore theme role defaults so other screens keep their intended palette.
        loadThemeDefaults();
    }
#endif

    // Render visible lines
    int lineY = yOffset;
    for (size_t i = 0; i < cachedLines.size(); ++i) {

        if (lineY > -cachedHeights[i] && lineY < contentBottom) {
            // Text follows its block's box, so centred boxes carry their contents with them.
            const int bi = lineBlock[i];
            const int boxLeft = (bi >= 0) ? blockLeft[bi] : contentLeft;
            const int boxRight = (bi >= 0) ? (boxLeft + blockWidth[bi]) : rightEdge;

            if (isHeader[i]) {

                int w = graphics::UIRenderer::measureStringWithEmotes(display, cachedLines[i].c_str());
                int headerX;
                if (isMine[i]) {
                    // right-aligned inside the box, leaving room for the ACK mark to its left
                    headerX = boxRight - innerPad - w;
                    if (headerX < contentLeft)
                        headerX = contentLeft;
                } else {
                    headerX = boxLeft + innerPad;
                }
                graphics::UIRenderer::drawStringWithEmotes(display, headerX, lineY, cachedLines[i].c_str(), FONT_HEIGHT_SMALL, 1,
                                                           true);

                if (!compactPanel) {
                    // Draw underline just under header text
                    int underlineY = lineY + FONT_HEIGHT_SMALL;

                    int underlineW = w;
                    int maxW = rightEdge - headerX;
                    if (maxW < 0)
                        maxW = 0;
                    if (underlineW > maxW)
                        underlineW = maxW;

                    for (int px = 0; px < underlineW; ++px) {
                        display->setPixel(headerX + px, underlineY);
                    }
                }

                // Draw ACK/NACK mark for our own messages
                if (isMine[i]) {
                    constexpr int markSize = 8 * BASEUI_ICON_SCALE;
                    int markX = headerX - (markSize + 2);
                    int markY = lineY;
                    if (ackForLine[i] == AckStatus::ACKED) {
                        // Destination ACK
                        drawCheckMark(display, markX, markY, markSize);
                    } else if (ackForLine[i] == AckStatus::NACKED || ackForLine[i] == AckStatus::TIMEOUT) {
                        // Failure or timeout
                        drawXMark(display, markX, markY, markSize);
                    } else if (ackForLine[i] == AckStatus::RELAYED) {
                        // Relay ACK
                        drawRelayMark(display, markX, markY, markSize);
                    }
                    // AckStatus::NONE → show nothing
                }

            } else {
                // Render message line
                if (isMine[i]) {
                    // Calculate actual rendered width including emotes
                    int renderedWidth = getRenderedLineWidth(display, cachedLines[i], emotes, numEmotes);
                    int rightX = boxRight - innerPad - renderedWidth;
                    if (rightX < contentLeft)
                        rightX = contentLeft;

                    drawStringWithEmotes(display, rightX, lineY, cachedLines[i], emotes, numEmotes);
                } else {
                    drawStringWithEmotes(display, boxLeft + innerPad, lineY, cachedLines[i], emotes, numEmotes);
                }
            }
        }

        lineY += cachedHeights[i];
    }

    // Draw scrollbar
    drawMessageScrollbar(display, usableHeight, totalHeight, finalScroll, firstLineTop, x);
    if (showTabs)
        drawThreadTabs(display, x, BASEUI_HEADER_HEIGHT, tabBarHeight, tabs);
    if (!compactPanel) {
        graphics::drawCommonHeader(display, x, y, titleStr);
    }
}

std::vector<std::string> generateLines(OLEDDisplay *display, const char *headerStr, const char *messageBuf, int textWidth)
{
    std::vector<std::string> lines;

    // Only push headerStr if it's not empty (prevents extra blank line after headers)
    if (headerStr && headerStr[0] != '\0') {
        lines.push_back(std::string(headerStr));
    }

    std::string line, word;
    for (int i = 0; messageBuf[i]; ++i) {
        char ch = messageBuf[i];
        if ((unsigned char)messageBuf[i] == 0xE2 && (unsigned char)messageBuf[i + 1] == 0x80 &&
            (unsigned char)messageBuf[i + 2] == 0x99) {
            ch = '\''; // plain apostrophe
            i += 2;    // skip over the extra UTF-8 bytes
        }
        if (ch == '\n') {
            if (!word.empty())
                line += word;
            if (!line.empty())
                lines.push_back(line);
            line.clear();
            word.clear();
        } else if (ch == ' ') {
            line += word + ' ';
            word.clear();
        } else {
            word += ch;
            std::string test = line + word;
            uint16_t strWidth = graphics::UIRenderer::measureStringWithEmotes(display, test.c_str());
            if (strWidth > textWidth) {
                if (!line.empty())
                    lines.push_back(line);
                line = word;
                word.clear();
            }
        }
    }

    if (!word.empty())
        line += word;
    if (!line.empty())
        lines.push_back(line);

    return lines;
}
std::vector<int> calculateLineHeights(const std::vector<std::string> &lines, const Emote *emotes,
                                      const std::vector<bool> &isHeaderVec)
{
    // Tunables for layout control
    constexpr int HEADER_UNDERLINE_GAP = 0; // space between underline and first body line
    constexpr int HEADER_UNDERLINE_PIX = 1; // underline thickness (1px row drawn)
    constexpr int BODY_LINE_LEADING = -4;   // default vertical leading for normal body lines
    constexpr int EMOTE_PADDING_ABOVE = 4;  // space above emote line (added to line above)
    constexpr int EMOTE_PADDING_BELOW = 3;  // space below emote line (added to emote line)

    std::vector<int> rowHeights;
    rowHeights.reserve(lines.size());
    std::vector<graphics::EmoteRenderer::LineMetrics> lineMetrics;
    lineMetrics.reserve(lines.size());

    for (const auto &line : lines) {
        lineMetrics.push_back(graphics::EmoteRenderer::analyzeLine(nullptr, line, FONT_HEIGHT_SMALL, emotes, numEmotes));
    }

    for (size_t idx = 0; idx < lines.size(); ++idx) {
        const int baseHeight = FONT_HEIGHT_SMALL;
        int lineHeight = baseHeight;

        const int tallestEmote = lineMetrics[idx].tallestHeight;
        const bool hasEmote = lineMetrics[idx].hasEmote;
        const bool nextHasEmote = (idx + 1 < lines.size()) && lineMetrics[idx + 1].hasEmote;

        if (isHeaderVec[idx]) {
            // Header line spacing
            lineHeight = baseHeight + HEADER_UNDERLINE_PIX + HEADER_UNDERLINE_GAP;
        } else {
            // Base spacing for normal lines
            int desiredBody = baseHeight + BODY_LINE_LEADING;

            if (hasEmote) {
                // Emote line: add overshoot + bottom padding
                int overshoot = std::max(0, tallestEmote - baseHeight);
                lineHeight = desiredBody + overshoot + EMOTE_PADDING_BELOW;
            } else {
                // Regular line: no emote → standard spacing
                lineHeight = desiredBody;

                // If next line has an emote → add top padding *here*
                if (nextHasEmote) {
                    lineHeight += EMOTE_PADDING_ABOVE;
                }
            }

            // Add block gap if next is a header
            if (idx + 1 < lines.size() && isHeaderVec[idx + 1]) {
                lineHeight += MESSAGE_BLOCK_GAP;
            }
        }

        rowHeights.push_back(lineHeight);
    }

    return rowHeights;
}

void handleNewMessage(OLEDDisplay *display, const StoredMessage &sm, const meshtastic_MeshPacket &packet)
{
    if (packet.from != 0) {
        hasUnreadMessage = true;
        const bool suppressBanner =
            (cannedMessageModule && cannedMessageModule->isFreeTextActive()) || (screen && screen->isTextMessageFrameShown());
        // Don't let the pop-up clobber a menu/picker the user is interacting with; the wake below
        // still happens so a message can light the screen back up.
        const bool menuShowing = NotificationRenderer::isMenuShowing();

        const bool isMuted = isMutedForPacket(packet);

        // Banner logic
        const meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(packet.from);
        char longName[64] = "?";
        if (nodeInfoLiteHasUser(node)) {
            if (node->long_name[0]) {
                strncpy(longName, node->long_name, sizeof(longName) - 1);
                longName[sizeof(longName) - 1] = '\0';
            } else if (node->short_name[0]) {
                strncpy(longName, node->short_name, sizeof(longName) - 1);
                longName[sizeof(longName) - 1] = '\0';
            }
        }
        int availWidth = display->getWidth() - ((currentResolution == ScreenResolution::High) ? 40 : 20);
        if (availWidth < 0)
            availWidth = 0;
        char truncatedLongName[64];
        graphics::UIRenderer::truncateStringWithEmotes(display, longName, truncatedLongName, sizeof(truncatedLongName),
                                                       availWidth);

        char banner[256];
        const bool isAlert = MeshService::isAlertPayload(packet);

        if (isAlert) {
            if (truncatedLongName[0])
                snprintf(banner, sizeof(banner), "Alert Received from\n%s", truncatedLongName);
            else
                strcpy(banner, "Alert Received");
        } else {
            // Skip muted channels/senders unless it's an alert
            if (isMuted)
                return;

            if (truncatedLongName[0]) {
                if (currentResolution == ScreenResolution::UltraLow) {
                    strcpy(banner, "New Message");
                } else {
                    snprintf(banner, sizeof(banner), "New Message from\n%s", truncatedLongName);
                }
            } else
                strcpy(banner, "New Message");
        }

        // Append context (which channel or DM) so the banner shows where the message arrived
        {
            char contextBuf[64] = "";
            if (sm.type == MessageType::BROADCAST) {
                const char *cname = channels.getName(sm.channelIndex);
                if (cname && cname[0])
                    snprintf(contextBuf, sizeof(contextBuf), "in #%s", cname);
                else
                    snprintf(contextBuf, sizeof(contextBuf), "in Ch%d", sm.channelIndex);
            }

            if (contextBuf[0]) {
                size_t cur = strlen(banner);
                if (cur + 1 < sizeof(banner)) {
                    if (cur > 0 && banner[cur - 1] != '\n') {
                        banner[cur] = '\n';
                        banner[cur + 1] = '\0';
                        cur++;
                    }
                    strncat(banner, contextBuf, sizeof(banner) - cur - 1);
                }
            }
        }

        // Shorter banner if already in a conversation (Channel or Direct)
        bool inThread = (getThreadMode() != ThreadMode::ALL);

        if (!suppressBanner && shouldWakeOnReceivedMessage()) {
            screen->setOn(true);
        }

        // Don't let the banner interrupt whatever the user is in the middle of -- it would cover an
        // active module/game, and worse, a transient banner replaces any interactive overlay, so it
        // would discard a half-entered picker / text entry (e.g. high-score initials). The message
        // is still stored, its thread still selected below, and the unread indicator set, so nothing
        // is lost -- the user just sees it once they're done. (isInteractionBusy() subsumes the
        // modal-module check this guard used to make.)
        if (!screen->isInteractionBusy() && !menuShowing && !suppressBanner)
            screen->showSimpleBanner(banner, inThread ? 1000 : 3000);
    }

    // Always focus into the correct conversation thread when a message with real text arrives
    const char *msgText = MessageStore::getText(sm);
    if (msgText && msgText[0] != '\0') {
        setThreadFor(sm, packet);
    }

    // Reset scroll for a clean start
    resetScrollState();
}

void setThreadFor(const StoredMessage &sm, const meshtastic_MeshPacket &packet)
{
    if (packet.to == 0 || packet.to == NODENUM_BROADCAST) {
        setThreadMode(ThreadMode::CHANNEL, sm.channelIndex);
    } else {
        uint32_t localNode = nodeDB->getNodeNum();
        uint32_t peer = (sm.sender == localNode) ? packet.to : sm.sender;
        setThreadMode(ThreadMode::DIRECT, -1, peer);
    }
}

} // namespace MessageRenderer
} // namespace graphics
#endif
