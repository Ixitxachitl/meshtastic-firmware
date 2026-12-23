#include "configuration.h"
#if ARCH_PORTDUINO
#include "LinuxInput.h"
#include "PowerFSM.h"
#include "UptimeClock.h"
#include "graphics/draw/NotificationRenderer.h"
#include "platform/portduino/PortduinoGlue.h"
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <main.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// Inspired by https://github.com/librerpi/rpi-tools/blob/master/keyboard-proxy/main.c which is GPL-v2

// The CardputerZero's Sym layer reuses unrelated key codes, listed in its tca8418_keypad_m5stack_keymap.map
static char cardputerZeroSymbol(unsigned int code)
{
    static const std::map<unsigned int, char> symbols{
        {26, '!'},  {27, '@'}, {39, '#'}, {40, '$'}, {41, '%'},  {43, '^'}, {51, '&'}, {52, '*'}, {53, '('}, {94, ')'}, {55, '~'},
        {69, '`'},  {70, '_'}, {71, '-'}, {72, '+'}, {73, '='},  {74, '['}, {75, ']'}, {76, '{'}, {77, '}'}, {79, ';'}, {80, ':'},
        {81, '\''}, {82, '"'}, {83, '<'}, {85, '>'}, {86, '\\'}, {89, '|'}, {90, ','}, {91, '.'}, {92, '/'}, {93, '?'}};
    const auto it = symbols.find(code);
    return it == symbols.end() ? 0 : it->second;
}

// Outside text entry, the CardputerZero letters that carry arrow legends act as arrows without Fn
static unsigned int cardputerZeroArrow(unsigned int code)
{
    switch (code) {
    case KEY_F:
        return KEY_UP;
    case KEY_X:
        return KEY_DOWN;
    case KEY_Z:
        return KEY_LEFT;
    case KEY_C:
        return KEY_RIGHT;
    default:
        return code;
    }
}

// The composer turns menuMode off; the text field that map search and waypoints use does not
static bool typingText()
{
#if HAS_SCREEN
    if (graphics::NotificationRenderer::current_notification_type == graphics::notificationTypeEnum::text_prompt)
        return true;
#endif
    return !inputBroker || !inputBroker->menuMode;
}

LinuxInput::LinuxInput(const char *name) : concurrency::OSThread(name)
{
    this->_originName = name;
}

void LinuxInput::deInit()
{
    // reboot() on native does execv() in-place, which only closes O_CLOEXEC fds.
    // Close both descriptors here so we don't leak one per restart.
    if (fd >= 0)
        close(fd);
    if (epollfd >= 0)
        close(epollfd);
    fd = -1;
    epollfd = -1;
}

static constexpr const char *HOLD_HINT = "Keep holding to close";

void LinuxInput::handleHold(HoldToClose::Action action)
{
    InputEvent cancel = {};
    cancel.source = _originName;
    cancel.inputEvent = INPUT_BROKER_CANCEL;

    switch (action) {
    case HoldToClose::Action::None:
        break;
    case HoldToClose::Action::Tap:
        notifyObservers(&cancel);
        break;
    case HoldToClose::Action::ShowHint:
#if HAS_SCREEN
        if (screen) {
            powerFSM.trigger(EVENT_INPUT); // wakes a dark screen
            // An open menu or text field closes as Esc closes it, rather than being drawn over and left half open.
            if (graphics::NotificationRenderer::isMenuShowing())
                notifyObservers(&cancel);
            const std::string hint = std::string(HOLD_HINT) + "\n" + std::to_string(escHold.secondsLeft());
            screen->showSimpleBanner(hint.c_str());
            screen->runNow();
        }
#endif
        break;
    case HoldToClose::Action::HideHint:
#if HAS_SCREEN
        // Something else may have put up a banner since
        if (screen && strncmp(graphics::NotificationRenderer::alertBannerMessage, HOLD_HINT, strlen(HOLD_HINT)) == 0) {
            graphics::NotificationRenderer::resetBanner();
            screen->runNow();
        }
#endif
        break;
    case HoldToClose::Action::Close:
        LOG_INFO("Esc held, closing");
        shutdownAtMsec = Time::skipZero(Time::getMillis());
        break;
    }
}

int32_t LinuxInput::runOnce()
{

    if (firstTime) {
        if (portduino_config.keyboardDevice == "")
            return disable();
        fd = open(portduino_config.keyboardDevice.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            LOG_ERROR("Can't open keyboard %s: %s", portduino_config.keyboardDevice.c_str(), strerror(errno));
            return disable();
        }
        if (portduino_config.keyboardGrab) {
            ret = ioctl(fd, EVIOCGRAB, (void *)1);
            if (ret != 0) {
                LOG_ERROR("Can't grab keyboard %s: %s", portduino_config.keyboardDevice.c_str(), strerror(errno));
                return disable();
            }
        }

        epollfd = epoll_create1(EPOLL_CLOEXEC);
        assert(epollfd >= 0);

        ev.events = EPOLLIN;
        ev.data.fd = fd;
        if (epoll_ctl(epollfd, EPOLL_CTL_ADD, fd, &ev)) {
            perror("unable to epoll add");
            return disable();
        }
        LOG_INFO("Keyboard %s opened", portduino_config.keyboardDevice.c_str());
        kb_found = true;
        // This is the first time the OSThread library has called this function, so do port setup
        firstTime = 0;
    }

    int nfds = epoll_wait(epollfd, events, MAX_EVENTS, 1);
    if (nfds < 0) {
        printf("%d ", nfds);
        perror("epoll_wait failed");
        return disable();
    } else if (nfds == 0) {
        handleHold(escHold.poll(Time::getMillis()));
        return 50;
    }

    int keys = 0;
    memset(report, 0, 8);
    for (int i = 0; i < nfds; i++) {

        struct input_event ev[64];
        int rd = read(events[i].data.fd, ev, sizeof(ev));
        assert(rd > ((signed int)sizeof(struct input_event)));
        for (int j = 0; j < rd / ((signed int)sizeof(struct input_event)); j++) {
            InputEvent e = {};
            e.inputEvent = INPUT_BROKER_NONE;
            e.source = this->_originName;
            e.kbchar = 0;
            unsigned int type, code;
            type = ev[j].type;
            code = ev[j].code;
            int value = ev[j].value;
            // printf("Event: time %ld.%06ld, ", ev[j].time.tv_sec, ev[j].time.tv_usec);

            if (type == EV_KEY) {
                uint8_t mod = 0;
                char symbol = 0;
                if (portduino_config.keyboardLayout == "cardputer-zero") {
                    symbol = cardputerZeroSymbol(code);
                    if (!typingText())
                        code = cardputerZeroArrow(code);
                    if (code == KEY_ESC) {
                        if (value == 1)
                            escHold.press(Time::getMillis());
                        else if (value == 0)
                            handleHold(escHold.release());
                        continue;
                    }
                }

                switch (code) {
                case KEY_LEFTCTRL:
                    mod = 0x01;
                    break;
                case KEY_RIGHTCTRL:
                    mod = 0x10;
                    break;
                case KEY_LEFTSHIFT:
                    mod = 0x02;
                    break;
                case KEY_RIGHTSHIFT:
                    mod = 0x20;
                    break;
                case KEY_LEFTALT:
                    mod = 0x04;
                    break;
                case KEY_RIGHTALT:
                    mod = 0x40;
                    break;
                case KEY_LEFTMETA:
                    mod = 0x08;
                    break;
                }
                if (value == 1) {
                    switch (code) {
                    case KEY_LEFTCTRL:
                        mod = 0x01;
                        break;
                    case KEY_RIGHTCTRL:
                        mod = 0x10;
                        break;
                    case KEY_LEFTSHIFT:
                        mod = 0x02;
                        break;
                    case KEY_RIGHTSHIFT:
                        mod = 0x20;
                        break;
                    case KEY_LEFTALT:
                        mod = 0x04;
                        break;
                    case KEY_RIGHTALT:
                        mod = 0x40;
                        break;
                    case KEY_LEFTMETA:
                        mod = 0x08;
                        break;
                    case KEY_ESC: // ESC
                        e.inputEvent = INPUT_BROKER_CANCEL;
                        break;
                    case KEY_BACK: // Back
                        e.inputEvent = INPUT_BROKER_BACK;
                        // e.kbchar = key;
                        break;
                    case KEY_BACKSPACE: // the composer deletes on BACK, as other keyboards send it
                        e.inputEvent = INPUT_BROKER_BACK;
                        e.kbchar = 0x08;
                        break;

                    case KEY_UP: // Up
                        e.inputEvent = INPUT_BROKER_UP;
                        break;
                    case KEY_DOWN: // Down
                        e.inputEvent = INPUT_BROKER_DOWN;
                        break;
                    case KEY_LEFT: // Left
                        e.inputEvent = INPUT_BROKER_LEFT;
                        break;
                        e.kbchar = INPUT_BROKER_LEFT;
                    case KEY_RIGHT: // Right
                        e.inputEvent = INPUT_BROKER_RIGHT;
                        break;
                        e.kbchar = 0;
                    case KEY_ENTER: // Enter
                        e.inputEvent = INPUT_BROKER_SELECT;
                        break;
                    case KEY_POWER:
                        system("poweroff");
                        break;
                    default:                                       // all other keys
                        if (code == KEY_E && (modifiers & 0x11)) { // Ctrl+E
                            e.inputEvent = INPUT_BROKER_ANYKEY;
                            e.kbchar = INPUT_BROKER_MSG_EMOTE_LIST;
                        } else if (symbol) {
                            e.inputEvent = INPUT_BROKER_ANYKEY;
                            e.kbchar = symbol;
                        } else if (keymap[code]) {
                            e.inputEvent = INPUT_BROKER_ANYKEY;
                            e.kbchar = keymap[code];
                        }
                        break;
                    }
                }
                if (ev[j].value) {
                    modifiers |= mod;
                } else {
                    modifiers &= ~mod;
                }
                report[0] = modifiers;
            }
            if (e.inputEvent != INPUT_BROKER_NONE) {
                if (e.inputEvent == INPUT_BROKER_ANYKEY && (modifiers & 0x22) && uppers.count(e.kbchar))
                    e.kbchar = uppers[e.kbchar];
                this->notifyObservers(&e);
            }
        }
    }

    // After the reads, so that a release already waiting still counts as a tap
    handleHold(escHold.poll(Time::getMillis()));

    return 50; // Keyscan every 50msec to avoid key bounce
}

#endif