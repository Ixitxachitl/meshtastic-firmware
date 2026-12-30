#include "Snake.h"

#if HAS_SCREEN && BASEUI_HAS_GAMES

#include "GameUtils.h"
#include "MeshService.h"
#include "NodeDB.h"
#include "graphics/Screen.h"
#include "graphics/ScreenFonts.h"
#include "graphics/TFTColorRegions.h"
#include "graphics/TFTPalette.h"
#include "graphics/images.h"
#include "main.h"
#include "mesh/generated/meshtastic/game.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>

static constexpr int16_t SNAKE_SCORE_H = 19;
static constexpr int16_t BORDER = 2; // walls: a 1 px line, then a 1 px gap so the snake doesn't merge with it

// Cell size scales with the display height, minimum 4 px.
static int16_t cellSize(int16_t displayH)
{
    return displayH / 20 > 4 ? static_cast<int16_t>(displayH / 20) : static_cast<int16_t>(4);
}

// Score bar shrinks on small OLED displays so the play area fills the screen.
static int16_t scoreBarH(int16_t displayH)
{
    return displayH / 4 < SNAKE_SCORE_H ? static_cast<int16_t>(displayH / 4) : SNAKE_SCORE_H;
}

Snake::Snake()
{
    scores_.load();
}

void Snake::start(uint32_t seed)
{
    if (screen && screen->getDisplayDevice())
        setupGrid(screen->getDisplayDevice());
    game.reset(seed);
}

int32_t Snake::tickIntervalMs() const
{
    // Speed scales with snake length: starts at 450 ms, shrinks by 5 ms per body cell, floor 80 ms.
    const int32_t base = 450 - static_cast<int32_t>(game.length()) * 5;
    return base < 80 ? 80 : base;
}

void Snake::handleInput(const InputEvent *event)
{
    const input_broker_event ev = event->inputEvent;
    const unsigned char kbchar = event->kbchar;

    // Shoulder-button steering: a gamepad button mapped to left/right turns the snake relative to
    // where it is already heading (L counter-clockwise, R clockwise) rather than setting an
    // absolute heading. The D-pad and keyboard keep steering absolutely -- the D-pad is an axis,
    // so it arrives with no button in kbchar, which is exactly what tells the two apart.
    if (isJoyButton(kbchar) && (ev == INPUT_BROKER_LEFT || ev == INPUT_BROKER_RIGHT)) {
        game.turn(ev == INPUT_BROKER_RIGHT);
        return;
    }

    switch (ev) {
    case INPUT_BROKER_UP:
        game.setDirection(SnakeGame::DIR_UP);
        break;
    case INPUT_BROKER_DOWN:
        game.setDirection(SnakeGame::DIR_DOWN);
        break;
    case INPUT_BROKER_LEFT:
        game.setDirection(SnakeGame::DIR_LEFT);
        break;
    case INPUT_BROKER_RIGHT:
        game.setDirection(SnakeGame::DIR_RIGHT);
        break;
    default:
        break;
    }
}

void Snake::setupGrid(OLEDDisplay *display)
{
    const int16_t dH = display->getHeight();
    const int16_t cellPx = cellSize(dH);
    const uint8_t gW = static_cast<uint8_t>((display->getWidth() - 2 * BORDER) / cellPx);
    const uint8_t gH = static_cast<uint8_t>((dH - scoreBarH(dH) - 2 * BORDER) / cellPx);
    game.configure(gW > 0 ? gW : 1, gH > 0 ? gH : 1);
}

void Snake::drawAttract(OLEDDisplay *display, int16_t x, int16_t y)
{
    display->setColor(WHITE);
    const int16_t w = display->getWidth();
    const int16_t dH = display->getHeight();
    const int16_t cx = x + w / 2;
    const int16_t scale = dH / 64;
    auto syOff = [&](int16_t gy) -> int16_t { return static_cast<int16_t>(y + static_cast<int32_t>(gy) * dH / 64); };
    display->setFont(FONT_SMALL);
    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->drawString(cx, y, "S N A K E");
    drawXbmScaled(display, x + (w - snake_width * scale) / 2, syOff(15), snake_width, snake_height, snake, scale);
#if GRAPHICS_TFT_COLORING_ENABLED
    {
        const uint16_t abg = graphics::getThemeBodyBg();
        const int16_t logoX = x + (w - snake_width * scale) / 2;
        const int16_t logoY = syOff(15);
        graphics::registerTFTColorRegionDirect(logoX, logoY, snake_width * scale, snake_height * scale,
                                               graphics::TFTPalette::Green, abg);
    }
#endif
    char hi[32];
    if (scores_.scoreAt(0) > 0 && scores_.nameAt(0)[0] != '\0')
        snprintf(hi, sizeof(hi), "High: %s %lu", scores_.nameAt(0), static_cast<unsigned long>(scores_.scoreAt(0)));
    else
        snprintf(hi, sizeof(hi), "High: %lu", static_cast<unsigned long>(scores_.scoreAt(0)));
    display->drawString(cx, syOff(34), hi);
    display->drawString(cx, syOff(48), "SEL=Play  Hold=Scores");
}

void Snake::drawPlaying(OLEDDisplay *display, int16_t x, int16_t y)
{
    char buf[24];
    display->setColor(WHITE);
    display->setFont(FONT_SMALL);

    const int16_t dW = display->getWidth();
    const int16_t dH = display->getHeight();

    display->setTextAlignment(TEXT_ALIGN_LEFT);
    snprintf(buf, sizeof(buf), "Score %lu", static_cast<unsigned long>(game.score()));
    display->drawString(x + 2, y + 2, buf);
    if (scores_.scoreAt(0) > 0) {
        display->setTextAlignment(TEXT_ALIGN_RIGHT);
        snprintf(buf, sizeof(buf), "Hi %lu", static_cast<unsigned long>(scores_.scoreAt(0)));
        display->drawString(x + dW - 2, y + 2, buf);
    }

    // Board is bottom-aligned; centre it horizontally.
    const int16_t cellPx = cellSize(dH);
    const int16_t boardW = static_cast<int16_t>(game.gridW() * cellPx);
    const int16_t boardH = static_cast<int16_t>(game.gridH() * cellPx);
    const int16_t ox = x + (dW - boardW) / 2;
    const int16_t oy = y + dH - boardH - BORDER;
    display->drawRect(ox - BORDER, oy - BORDER, boardW + 2 * BORDER, boardH + 2 * BORDER); // the walls

    // After a crash the host keeps drawing the final board: blink the head to show where it ended.
    const bool hideHead = !game.isPlaying() && (millis() / 150) % 2;
    const uint16_t drawLen = game.length() - (hideHead ? 1 : 0);
    for (uint16_t i = 0; i < drawLen; i++) {
        SnakeGame::Cell c = game.bodyAt(i);
        display->fillRect(ox + c.x * cellPx, oy + c.y * cellPx, cellPx, cellPx);
    }
    SnakeGame::Cell f = game.food();
    // On larger displays each cell is big enough to show a clearly round food item;
    // add 1px in each direction relative to the old formula for a more visible apple.
    const int16_t foodSz = cellPx > 2 ? static_cast<int16_t>(cellPx / 2 + 1) : static_cast<int16_t>(1);
    const int16_t foodOff = static_cast<int16_t>((cellPx - foodSz) / 2);
    display->fillRect(ox + f.x * cellPx + foodOff, oy + f.y * cellPx + foodOff, foodSz, foodSz);
}

uint32_t Snake::gameType() const
{
    return meshtastic_GameType_GAME_SNAKE;
}

#if GAMES_ANNOUNCE_HIGH_SCORE

void Snake::onAnnounceScore(GamesModule &host, const char *initials, uint32_t score)
{
    if (score == 0 || !service)
        return;
    announceHighScore(host, score, initials);
}

void Snake::announceHighScore(GamesModule &host, uint32_t score, const char *name)
{
    if (!service)
        return;
    meshtastic_GameLeaderboard lb = meshtastic_GameLeaderboard_init_default;
    lb.game = meshtastic_GameType_GAME_SNAKE;
    lb.entries_count = 1;
    const char *n = (name && name[0]) ? name : owner.short_name;
    const uint32_t localNum = nodeDB ? nodeDB->getNodeNum() : 0;
    lb.entries[0].node_num = localNum;
    strncpy(lb.entries[0].short_name, n, sizeof(lb.entries[0].short_name) - 1);
    lb.entries[0].short_name[sizeof(lb.entries[0].short_name) - 1] = '\0';
    lb.entries[0].score = score;
    lb.entries[0].score_id = 0;
    for (uint8_t i = 0; i < HighScoreTableBase::HS_COUNT; i++) {
        if (scores_.entryAt(i).score == score && scores_.entryAt(i).nodeNum == localNum) {
            lb.entries[0].score_id = scores_.entryAt(i).scoreId;
            break;
        }
    }
    meshtastic_MeshPacket *p = host.gameAllocDataPacket();
    p->to = NODENUM_BROADCAST;
    p->channel = 0;
    pb_ostream_t stream = pb_ostream_from_buffer(p->decoded.payload.bytes, sizeof(p->decoded.payload.bytes));
    if (pb_encode(&stream, meshtastic_GameLeaderboard_fields, &lb)) {
        p->decoded.payload.size = static_cast<pb_size_t>(stream.bytes_written);
        service->sendToMesh(p);
        LOG_INFO("Snake: broadcast score %lu", static_cast<unsigned long>(score));
    } else {
        LOG_WARN("Snake: pb_encode score failed");
        packetPool.release(p);
    }
}

#endif // GAMES_ANNOUNCE_HIGH_SCORE

#endif // HAS_SCREEN && BASEUI_HAS_GAMES
