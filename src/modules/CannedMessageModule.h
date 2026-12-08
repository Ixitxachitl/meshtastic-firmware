#pragma once
#include <functional>
#if HAS_SCREEN
#include "ProtobufModule.h"
#include "input/InputBroker.h"

// ============================
//        Enums & Defines
// ============================

enum cannedMessageModuleRunState {
    CANNED_MESSAGE_RUN_STATE_DISABLED,
    CANNED_MESSAGE_RUN_STATE_INACTIVE,
    CANNED_MESSAGE_RUN_STATE_ACTIVE,
    CANNED_MESSAGE_RUN_STATE_SENDING_ACTIVE,
    CANNED_MESSAGE_RUN_STATE_ACK_NACK_RECEIVED,
    CANNED_MESSAGE_RUN_STATE_ACTION_SELECT,
    CANNED_MESSAGE_RUN_STATE_ACTION_UP,
    CANNED_MESSAGE_RUN_STATE_ACTION_DOWN,
    CANNED_MESSAGE_RUN_STATE_DESTINATION_SELECTION,
    CANNED_MESSAGE_RUN_STATE_FREETEXT,
    CANNED_MESSAGE_RUN_STATE_MESSAGE_SELECTION,
    CANNED_MESSAGE_RUN_STATE_EMOTE_PICKER
};

enum CannedMessageModuleIconType { shift, backspace, space, enter };

#define CANNED_MESSAGE_MODULE_MESSAGE_MAX_COUNT 50
#define CANNED_MESSAGE_MODULE_MESSAGES_SIZE 800

// ============================
//        Data Structures
// ============================

struct Letter {
    String character;
    float width;
    int rectX;
    int rectY;
    int rectWidth;
    int rectHeight;
};

struct NodeEntry {
    meshtastic_NodeInfoLite *node;
    uint32_t lastHeard;
};

// ============================
//      Main Class
// ============================

class CannedMessageModule : public SinglePortModule, public Observable<const UIFrameEvent *>, private concurrency::OSThread
{
  public:
    CannedMessageModule();

    void LaunchWithDestination(NodeNum, uint8_t newChannel = 0);
    void LaunchFreetextWithDestination(NodeNum, uint8_t newChannel = 0);

    // === Emote Picker navigation ===
    int emotePickerIndex = 0; // Tracks currently selected emote in the picker

    // === Message navigation ===
    const char *getCurrentMessage();
    const char *getPrevMessage();
    const char *getNextMessage();
    const char *getMessageByIndex(int index);
    const char *getNodeName(NodeNum node);

    // === State/UI ===
    bool shouldDraw();
    void resetSearch();
    void updateDestinationSelectionList();
    void drawDestinationSelectionScreen(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y);
    bool isFreeTextActive() const { return runState == CANNED_MESSAGE_RUN_STATE_FREETEXT; }
    String drawWithCursor(String text, int cursor);
    // The most bytes the free text may take (the bell, when on, takes one)
    unsigned int maxFreetextBytes() const;

    // === Emote Picker ===
    int handleEmotePickerInput(const InputEvent *event);
    // Opens the emote grid for someone other than the composer: the pick goes to onPicked (null on cancel) instead of
    // into a message, and the composer is left closed. The grid opens on `selected`'s emote when it has one.
    void pickEmote(std::function<void(const char *label)> onPicked, uint32_t selected = 0);

#if defined(USE_VIRTUAL_KEYBOARD)
    // The composer's touch keyboard, for other text entry on touch-only boards to share: drawn in the lower part of
    // the screen, with the composer's own tap flash and shift. keyForCoordinates() reads the last draw's layout.
    void drawKeyboardKeys(OLEDDisplay *display, int16_t x, int16_t y, bool withEmoteKey);
    // Top of the keys drawKeyboardKeys() lays out, from the top of the screen, so a popup above can stop short of them.
    int keyboardKeysTop(OLEDDisplay *display, int *cellHeightOut = nullptr) const;
    String keyForCoordinates(int x, int y);
    bool keyboardShift() const { return shift; }
    void setKeyboardShift(bool on) { shift = on; }
    void flashKeyboardKey(const String &key) { highlight = key; }
    // What a character key types now: its shifted symbol, or its letter in the case shift says.
    char keyboardChar(const String &key) const;
#endif
    void drawEmotePickerScreen(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y);

    // Touch scroll - moves the emote grid by an exact finger displacement in screen pixels, for
    // hardware that reports a continuous drag (BASEUI_HAS_TOUCH_DRAG). Pass the delta between
    // consecutive drag reports, not the offset from where the finger landed.
    //
    // The grid follows the finger, which is the opposite sense to the arrow keys: a press means
    // "move the selection that way", a finger means "drag the grid that way". Matches
    // MapRenderer::panByFingerDelta() and MessageRenderer::scrollByFingerDelta().
    void scrollEmotesByFingerDelta(float dyPx);
    /// Slide the on-screen keyboard horizontally. Pass the delta between consecutive drag
    /// reports; clamped so the grid can never be dragged away from the screen edges.
    void panKeyboardByFingerDelta(float dxPx);
    // The keyboard's finger pan, for the text prompt that borrows it. True when the drag report was a pan.
    bool keyboardPanDrag(const InputEvent *event);

    // === Admin Handlers ===
    void handleGetCannedMessageModuleMessages(const meshtastic_MeshPacket &req, meshtastic_AdminMessage *response);
    void handleSetCannedMessageModuleMessages(const char *from_msg);

#ifdef RAK14014
    cannedMessageModuleRunState getRunState() const { return runState; }
#endif

    // === Packet Interest Filter ===
    virtual bool wantPacket(const meshtastic_MeshPacket *p) override
    {
        if (p->rx_rssi != 0)
            lastRxRssi = p->rx_rssi;
        if (p->rx_snr > 0)
            lastRxSnr = p->rx_snr;
        return (p->decoded.portnum == meshtastic_PortNum_ROUTING_APP) ? waitingForAck : false;
    }

  protected:
    // === Thread Entry Point ===
    virtual int32_t runOnce() override;

    // === Transmission ===
    void sendText(NodeNum dest, ChannelIndex channel, const char *message, bool wantReplies);
    void drawHeader(OLEDDisplay *display, int16_t x, int16_t y, char *buffer);
    int splitConfiguredMessages();
    int getNextIndex();
    int getPrevIndex();

#if defined(USE_VIRTUAL_KEYBOARD)
    void drawKeyboard(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y);
    void drawShiftIcon(OLEDDisplay *display, int x, int y, float scale = 1);
    void drawBackspaceIcon(OLEDDisplay *display, int x, int y, float scale = 1);
    void drawEnterIcon(OLEDDisplay *display, int x, int y, float scale = 1);
#endif

    // === Input Handling ===
    int handleInputEvent(const InputEvent *event);
    virtual bool wantUIFrame() override { return shouldDraw(); }
    virtual Observable<const UIFrameEvent *> *getUIFrameObservable() override { return this; }
    virtual bool interceptingKeyboardInput() override;
    virtual void drawFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y) override;
    virtual AdminMessageHandleResult handleAdminMessageForModule(const meshtastic_MeshPacket &mp,
                                                                 meshtastic_AdminMessage *request,
                                                                 meshtastic_AdminMessage *response) override;

    virtual ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;

    void loadProtoForModule();
    bool saveProtoForModule();
    void installDefaultCannedMessageModuleConfig();

  private:
    std::function<void(const char *label)> emotePickedCallback; // set while pickEmote() owns the grid
    bool emotePickFromMap = false;                              // pickEmote() was asked from the map: return there
    void finishEmotePick(const char *label);
    // === Input Observers ===
    CallbackObserver<CannedMessageModule, const InputEvent *> inputObserver =
        CallbackObserver<CannedMessageModule, const InputEvent *>(this, &CannedMessageModule::handleInputEvent);

    // === Display and UI ===
    int displayWidth = 128;
    int displayHeight = 64;

    // === Emote picker grid ===
    // drawEmotePickerScreen() lays the grid out from the live display size and records it here;
    // handleEmotePickerInput() reads it back instead of recomputing the layout, so the two can never
    // disagree about which cell a touch landed in. All zero until the first draw.
    int emoteGridX = 0;
    int emoteGridTop = 0;
    int emoteGridBottom = 0;
    int emoteGridCols = 0;
    int emoteGridRows = 0;
    // On-screen keyboard horizontal pan, <= 0. Only meaningful when BASEUI_KEYBOARD_ZOOM_PCT
    // draws the grid wider than the screen; keyboardMinPanX is published by drawKeyboard().
    float keyboardPanX = 0;
    int keyboardMinPanX = 0;

    int emoteCellSize = 0;
    float emoteScrollOffset = 0; // top of the viewport in rows; fractional while a finger is dragging

    int destIndex = 0;
    int scrollIndex = 0;
    int visibleRows = 0;
    bool needsUpdate = true;
    unsigned long lastUpdateMillis = 0;
    String searchQuery;
    String freetext;

    // === Message Storage ===
    char messageBuffer[CANNED_MESSAGE_MODULE_MESSAGES_SIZE + 1];
    char *messages[CANNED_MESSAGE_MODULE_MESSAGE_MAX_COUNT];
    int messagesCount = 0;
    int currentMessageIndex = -1;

    // === Routing & Acknowledgment ===
    NodeNum dest = NODENUM_BROADCAST;     // Destination node for outgoing messages (default: broadcast)
    NodeNum incoming = NODENUM_BROADCAST; // Source node from which last ACK/NACK was received
    NodeNum lastSentNode = 0;             // Tracks the most recent node we sent a message to (for UI display)
    ChannelIndex channel = 0;             // Channel index used when sending a message

    bool ack = false;           // True = ACK received, False = NACK or failed
    bool waitingForAck = false; // True if we're expecting an ACK and should monitor routing packets
    float lastRxSnr = 0;        // SNR from last received ACK (used for diagnostics/UI)
    int32_t lastRxRssi = 0;     // RSSI from last received ACK (used for diagnostics/UI)
    uint32_t lastRequestId = 0; // tracks the request_id of our last sent packet

    // === State Tracking ===
    cannedMessageModuleRunState runState = CANNED_MESSAGE_RUN_STATE_INACTIVE;
    // Key to flash inverted for one frame as tap feedback, empty for none. Holds the whole label
    // rather than its first byte: ⌫, ↵ and ⇧ are all UTF-8 sequences starting 0xE2, so a single
    // byte cannot tell them apart and tapping one lit up another.
    String highlight;
    char payload = 0x00;
    unsigned int cursor = 0;
    unsigned long lastTouchMillis = 0;
    uint32_t lastFilterUpdate = 0;
    static constexpr uint32_t filterDebounceMs = 30;
    std::vector<uint8_t> activeChannelIndices;
    std::vector<NodeEntry> filteredNodes;

#if defined(USE_VIRTUAL_KEYBOARD)
    bool shift = false;
#endif

    void updateState(cannedMessageModuleRunState, bool shouldRequestFocus = false);

    bool isUpEvent(const InputEvent *event);
    bool isDownEvent(const InputEvent *event);
    bool isSelectEvent(const InputEvent *event);
    bool handleTabSwitch(const InputEvent *event);
    void toggleDestinationPicker(); // freetext <-> destination selection, shared by Tab and Up
    int handleDestinationSelectionInput(const InputEvent *event, bool isUp, bool isDown, bool isSelect);
    bool handleMessageSelectorInput(const InputEvent *event, bool isUp, bool isDown, bool isSelect);
    bool handleFreeTextInput(const InputEvent *event);
#if HAS_TOUCHSCREEN && !defined(USE_VIRTUAL_KEYBOARD)
    // The freetext position under a tap, from the text laid out as drawFrame() draws it.
    unsigned int freetextIndexAt(OLEDDisplay *display, int16_t tapX, int16_t tapY);
#endif
    // Opens the on-screen keyboard prompt for the current destination.
    // Returns false when this device has no on-screen keyboard.
    bool showOnScreenKeyboard();
    // Set when a menu requested on-screen-keyboard compose; serviced by runOnce().
    bool pendingOskLaunch = false;
    bool pendingDmRefusal = false;

#if defined(USE_VIRTUAL_KEYBOARD)
    // Full QWERTY: one layer, with shift reaching the symbol row rather than a separate 123 page.
    // Rows are padded to 14 with empty entries; drawKeyboard() sizes each row from how many are
    // filled, and the bottom row is laid out by hand rather than evenly.
    Letter keyboard[1][5][14] = {{{{"`", 8, 0, 0, 0, 0},
                                   {"1", 12, 0, 0, 0, 0},
                                   {"2", 13.5, 0, 0, 0, 0},
                                   {"3", 12.5, 0, 0, 0, 0},
                                   {"4", 14, 0, 0, 0, 0},
                                   {"5", 14, 0, 0, 0, 0},
                                   {"6", 14, 0, 0, 0, 0},
                                   {"7", 13.5, 0, 0, 0, 0},
                                   {"8", 14, 0, 0, 0, 0},
                                   {"9", 14, 0, 0, 0, 0},
                                   {"0", 14, 0, 0, 0, 0},
                                   {"-", 8, 0, 0, 0, 0},
                                   {"=", 10, 0, 0, 0, 0},
                                   {"⌫", 20, 0, 0, 0, 0}},
                                  {{"Q", 20, 0, 0, 0, 0},
                                   {"W", 22, 0, 0, 0, 0},
                                   {"E", 17, 0, 0, 0, 0},
                                   {"R", 16.5, 0, 0, 0, 0},
                                   {"T", 14, 0, 0, 0, 0},
                                   {"Y", 15, 0, 0, 0, 0},
                                   {"U", 16.5, 0, 0, 0, 0},
                                   {"I", 5, 0, 0, 0, 0},
                                   {"O", 19.5, 0, 0, 0, 0},
                                   {"P", 15.5, 0, 0, 0, 0},
                                   {"[", 7, 0, 0, 0, 0},
                                   {"]", 7, 0, 0, 0, 0},
                                   {"\\", 8, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0}},
                                  {{"A", 14, 0, 0, 0, 0},
                                   {"S", 15, 0, 0, 0, 0},
                                   {"D", 16.5, 0, 0, 0, 0},
                                   {"F", 15, 0, 0, 0, 0},
                                   {"G", 17, 0, 0, 0, 0},
                                   {"H", 15.5, 0, 0, 0, 0},
                                   {"J", 12, 0, 0, 0, 0},
                                   {"K", 15.5, 0, 0, 0, 0},
                                   {"L", 14, 0, 0, 0, 0},
                                   {";", 4.5, 0, 0, 0, 0},
                                   {"'", 10, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0}},
                                  {{"⇧", 20, 0, 0, 0, 0},
                                   {"Z", 14, 0, 0, 0, 0},
                                   {"X", 14.5, 0, 0, 0, 0},
                                   {"C", 15.5, 0, 0, 0, 0},
                                   {"V", 13.5, 0, 0, 0, 0},
                                   {"B", 15, 0, 0, 0, 0},
                                   {"N", 15, 0, 0, 0, 0},
                                   {"M", 17, 0, 0, 0, 0},
                                   {",", 8, 0, 0, 0, 0},
                                   {".", 8, 0, 0, 0, 0},
                                   {"/", 8, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0}},
                                  {{"ESC", 30, 0, 0, 0, 0},
#ifndef EXCLUDE_EMOJI
                                   // Drawn as artwork rather than text - the font has no glyph for
                                   // it, and a touch-only device has no other way to reach the
                                   // emote picker. .width is the bitmap's own width.
                                   {"\U0001F60A", 16, 0, 0, 0, 0},
#endif
                                   {"SPACE", 38, 0, 0, 0, 0},
                                   {"↵", 28, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0},
                                   {"", 0, 0, 0, 0, 0}}}};
#endif
};

extern CannedMessageModule *cannedMessageModule;

// True while a finger is actively scrolling the emote grid. Screen::runOnce() consults this before
// resetting the framerate, alongside the map pan and message list it already checks: the grid starts
// no frame transition, so frameState stays FIXED for the whole gesture and the reset would otherwise
// fire between one drag report and the next. Always false on builds without BASEUI_HAS_TOUCH_DRAG.
//
// Lives outside the class because the drag anchors do too - see the driver in CannedMessageModule.cpp.
bool isEmoteScrollFingerSteering();
bool isKeyboardPanFingerSteering();
#endif
