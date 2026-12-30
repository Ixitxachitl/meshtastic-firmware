#include "Tetris.h"

#if HAS_SCREEN && BASEUI_HAS_GAMES

#include "GameUtils.h"
#include "MeshService.h"
#include "NodeDB.h"
#include "buzz/buzz.h"
#include "graphics/Screen.h"
#include "graphics/ScreenFonts.h"
#include "graphics/TFTColorRegions.h"
#include "graphics/TFTPalette.h"
#include "graphics/images.h"
#include "main.h"
#include "mesh/generated/meshtastic/game.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>

static constexpr int16_t TETRIS_CELL_PX = 4; // smallest cell

// Text-driven panel widths, each with a 2 px margin to the well: a 7-digit score on the left, the
// "NXT" / "HLD" labels on the right.
static int16_t scorePanelW(OLEDDisplay *display)
{
    display->setFont(FONT_SMALL);
    return static_cast<int16_t>(display->getStringWidth("0000000") + 2);
}

static int16_t previewPanelW(OLEDDisplay *display)
{
    display->setFont(FONT_SMALL);
    const int16_t nxt = display->getStringWidth("NXT");
    const int16_t hld = display->getStringWidth("HLD");
    return static_cast<int16_t>((nxt > hld ? nxt : hld) + 2);
}

// Square cell size in pixels: fills the height with BOARD_ROWS, or smaller where the panels need the width
// (start() then adds rows). 128x64 gives 4 px x 16 rows, 128x128 6 px x 20, 320x240 15 px x 16.
static int16_t cellSize(OLEDDisplay *display)
{
    const int16_t byHeight = display->getHeight() / TetrisGame::BOARD_ROWS;
    const int16_t byWidth = (display->getWidth() - scorePanelW(display) - previewPanelW(display)) / TetrisGame::BOARD_COLS;
    const int16_t px = byHeight < byWidth ? byHeight : byWidth;
    return px < TETRIS_CELL_PX ? TETRIS_CELL_PX : px;
}

// Left edge of the well: centred, or moved right as far as the score needs and the preview panel allows.
static int16_t wellX(OLEDDisplay *display, int16_t boardW)
{
    const int16_t centred = (display->getWidth() - boardW) / 2;
    const int16_t forScore = scorePanelW(display);
    const int16_t forPreview = display->getWidth() - boardW - previewPanelW(display);
    const int16_t wanted = forScore < forPreview ? forScore : forPreview;
    return wanted > centred ? wanted : centred;
}

Tetris::Tetris()
{
    scores_.load();
}

void Tetris::start(uint32_t seed)
{
    OLEDDisplay *display = screen ? screen->getDisplayDevice() : nullptr;
    if (display)
        game.setRows(display->getHeight() / cellSize(display));
    game.reset(seed);
    lockDelayActive = false;
    pendingLineClearChirp = false;
}

int32_t Tetris::tickIntervalMs() const
{
    // Speed ramps with level: 600 ms base, 45 ms per level, floor 50 ms.
    const int32_t iv = 600 - static_cast<int32_t>(game.level()) * 45;
    return iv < 50 ? 50 : iv;
}

bool Tetris::tick()
{
    if (pendingLineClearChirp) {
        pendingLineClearChirp = false;
        playChirp();
    }

    const uint32_t now = millis();

    if (game.isGrounded()) {
        if (!lockDelayActive) {
            lockDelayStartMs = now;
            lockDelayActive = true;
        } else if (now - lockDelayStartMs >= LOCK_DELAY_MS) {
            lockDelayActive = false;
            game.lockNow();
            if (!game.isPlaying())
                return false;
            if (game.lastLinesClearedCount() > 0)
                playChirp();
        }
        // Still in lock-delay window -- no gravity tick, just stay alive.
        return true;
    } else {
        lockDelayActive = false;
        game.tryGravity();
    }

    return game.isPlaying();
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void Tetris::handleInput(const InputEvent *event)
{
    switch (event->inputEvent) {
    case INPUT_BROKER_UP:
        if (game.rotate() && lockDelayActive)
            lockDelayStartMs = millis();
        break;
    case INPUT_BROKER_LEFT:
        if (game.moveLeft() && lockDelayActive)
            lockDelayStartMs = millis();
        break;
    case INPUT_BROKER_RIGHT:
        if (game.moveRight() && lockDelayActive)
            lockDelayStartMs = millis();
        break;
    case INPUT_BROKER_DOWN:
        if (game.tryGravity()) {
            lockDelayActive = false;
        } else if (lockDelayActive) {
            lockDelayStartMs = millis();
        }
        break;
    case INPUT_BROKER_SELECT:
        // Hard drop: bypass lock delay and lock immediately.
        lockDelayActive = false;
        game.hardDrop();
        if (game.lastLinesClearedCount() > 0)
            pendingLineClearChirp = true;
        break;
    case INPUT_BROKER_SELECT_LONG:
        // Hold / swap piece.
        if (game.holdPiece())
            lockDelayActive = false;
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void Tetris::drawAttract(OLEDDisplay *display, int16_t x, int16_t y)
{
    const int16_t w = display->getWidth();
    const int16_t dH = display->getHeight();
    const int16_t cx = x + w / 2;
    const int16_t scale = dH / 64;
    auto syOff = [&](int16_t gy) -> int16_t { return static_cast<int16_t>(y + static_cast<int32_t>(gy) * dH / 64); };
    display->setColor(WHITE);
    display->setFont(FONT_SMALL);
    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->drawString(cx, y, "T E T R I S");
    drawXbmScaled(display, x + (w - tetris_width * scale) / 2, syOff(15), tetris_width, tetris_height, tetris, scale);
#if GRAPHICS_TFT_COLORING_ENABLED
    {
        const uint16_t abg = graphics::getThemeBodyBg();
        const int16_t logoX = x + (w - tetris_width * scale) / 2;
        const int16_t logoY = syOff(15);
        graphics::registerTFTColorRegionDirect(logoX, logoY, tetris_width * scale, tetris_height * scale,
                                               graphics::TFTPalette::Blue, abg);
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

#if GRAPHICS_TFT_COLORING_ENABLED
// Map locked-cell colour index (piece type + 1) to a TFT palette colour.
static uint16_t tetrisPieceColor(uint8_t colorIdx)
{
    switch (colorIdx) {
    case 1:
        return graphics::TFTPalette::Cyan; // I
    case 2:
        return graphics::TFTPalette::Yellow; // O
    case 3:
        return graphics::TFTPalette::Magenta; // T
    case 4:
        return graphics::TFTPalette::Green; // S
    case 5:
        return graphics::TFTPalette::Red; // Z
    case 6:
        return graphics::TFTPalette::Blue; // J
    case 7:
        return graphics::TFTPalette::Orange; // L
    default:
        return graphics::TFTPalette::White;
    }
}
#endif

void Tetris::drawPlayfield(OLEDDisplay *display, int16_t x, int16_t y)
{
    const int16_t dW = display->getWidth();
    const int16_t dH = display->getHeight();
    const int16_t cellPx = cellSize(display);
    const int16_t boardW = static_cast<int16_t>(TetrisGame::BOARD_COLS * cellPx);
    const int16_t boardH = static_cast<int16_t>(game.rows() * cellPx);
    const int16_t ox = x + wellX(display, boardW);
    const int16_t oy = y + (dH > boardH ? dH - boardH : 0); // stands on the bottom of the display

    display->setColor(WHITE);

    // Board border lines.
    display->drawLine(ox - 1, oy, ox - 1, oy + boardH - 1);
    display->drawLine(ox + boardW, oy, ox + boardW, oy + boardH - 1);
    display->drawLine(ox - 1, oy + boardH - 1, ox + boardW, oy + boardH - 1);

    auto drawCell = [&](int8_t col, int8_t row) {
        if (col < 0 || row < 0 || col >= TetrisGame::BOARD_COLS || row >= game.rows())
            return;
        display->fillRect(ox + static_cast<int16_t>(col) * cellPx, oy + static_cast<int16_t>(row) * cellPx, cellPx - 1,
                          cellPx - 1);
    };

    // Locked cells.
    for (uint8_t r = 0; r < game.rows(); r++) {
        for (uint8_t c = 0; c < TetrisGame::BOARD_COLS; c++) {
            if (game.board[r][c]) {
                drawCell(static_cast<int8_t>(c), static_cast<int8_t>(r));
#if GRAPHICS_TFT_COLORING_ENABLED
                graphics::registerTFTColorRegionDirect(ox + static_cast<int16_t>(c) * cellPx,
                                                       oy + static_cast<int16_t>(r) * cellPx, cellPx - 1, cellPx - 1,
                                                       tetrisPieceColor(game.board[r][c]), graphics::TFTPalette::Black);
#endif
            }
        }
    }

    // Ghost piece.
    const TetrisGame::Piece &cur = game.current();
    const int8_t ghostR = game.ghostRow();
    if (ghostR != cur.row) {
        for (uint8_t pr = 0; pr < 4; pr++) {
            for (uint8_t pc = 0; pc < 4; pc++) {
                if (!TetrisGame::pieceCell(cur.type, cur.rot, pr, pc))
                    continue;
                const int8_t gc = static_cast<int8_t>(cur.col + pc);
                const int8_t gr = static_cast<int8_t>(ghostR + pr);
                if (gc < 0 || gr < 0 || gc >= TetrisGame::BOARD_COLS || gr >= game.rows())
                    continue;
                display->drawRect(ox + static_cast<int16_t>(gc) * cellPx, oy + static_cast<int16_t>(gr) * cellPx, cellPx - 1,
                                  cellPx - 1);
            }
        }
    }

    // Active piece.
#if GRAPHICS_TFT_COLORING_ENABLED
    const uint16_t curColor = tetrisPieceColor(static_cast<uint8_t>(cur.type + 1));
#endif
    for (uint8_t pr = 0; pr < 4; pr++) {
        for (uint8_t pc = 0; pc < 4; pc++) {
            if (!TetrisGame::pieceCell(cur.type, cur.rot, pr, pc))
                continue;
            const int8_t fc = static_cast<int8_t>(cur.col + pc);
            const int8_t fr = static_cast<int8_t>(cur.row + pr);
            drawCell(fc, fr);
#if GRAPHICS_TFT_COLORING_ENABLED
            if (fc >= 0 && fr >= 0 && fc < TetrisGame::BOARD_COLS && fr < game.rows())
                graphics::registerTFTColorRegionDirect(ox + static_cast<int16_t>(fc) * cellPx,
                                                       oy + static_cast<int16_t>(fr) * cellPx, cellPx - 1, cellPx - 1, curColor,
                                                       graphics::TFTPalette::Black);
#endif
        }
    }

    // Left panel: SCR and LVL.
    char buf[12];
    display->setFont(FONT_SMALL);
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->drawString(x + 1, y + 2, "SCR");
    snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(game.score()));
    display->drawString(x + 1, y + 2 + FONT_HEIGHT_SMALL, buf);
    display->drawString(x + 1, y + 2 + FONT_HEIGHT_SMALL * 2 + 2, "LVL");
    snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(game.level()));
    display->drawString(x + 1, y + 2 + FONT_HEIGHT_SMALL * 3 + 2, buf);

    // Right panel: NXT and HLD previews.
    const int16_t rpx = ox + boardW + 2;
    const int16_t rpanelW = x + dW - rpx;
    const int16_t rcx = rpx + rpanelW / 2;
    // px per preview cell: 3/4 of a board cell, but the 4-cell box must fit the panel
    const int16_t wantedPrevPx = static_cast<int16_t>(cellPx * 3 / 4);
    const int16_t prevPx = wantedPrevPx < rpanelW / 4 ? wantedPrevPx : static_cast<int16_t>(rpanelW / 4);
    const int16_t previewW = static_cast<int16_t>(4 * prevPx);
    const int16_t previewX = rpx + (rpanelW - previewW) / 2;

    display->setTextAlignment(TEXT_ALIGN_CENTER);

    display->drawString(rcx, y + 2, "NXT");
    const int16_t nxtY = y + 2 + FONT_HEIGHT_SMALL;
    const TetrisGame::Piece &nxt = game.next();
#if GRAPHICS_TFT_COLORING_ENABLED
    const uint16_t nxtColor = tetrisPieceColor(static_cast<uint8_t>(nxt.type + 1));
#endif
    for (uint8_t pr = 0; pr < 4; pr++)
        for (uint8_t pc = 0; pc < 4; pc++)
            if (TetrisGame::pieceCell(nxt.type, nxt.rot, pr, pc)) {
                display->fillRect(previewX + static_cast<int16_t>(pc) * prevPx, nxtY + static_cast<int16_t>(pr) * prevPx,
                                  prevPx - 1, prevPx - 1);
#if GRAPHICS_TFT_COLORING_ENABLED
                graphics::registerTFTColorRegionDirect(previewX + static_cast<int16_t>(pc) * prevPx,
                                                       nxtY + static_cast<int16_t>(pr) * prevPx, prevPx - 1, prevPx - 1, nxtColor,
                                                       graphics::TFTPalette::Black);
#endif
            }

    const int16_t hldLabelY = static_cast<int16_t>(nxtY + 4 * prevPx + 3);
    display->drawString(rcx, hldLabelY, "HLD");
    const int16_t hldY = hldLabelY + FONT_HEIGHT_SMALL;
    const uint8_t heldType = game.heldPieceType();
    if (heldType != 255u) {
#if GRAPHICS_TFT_COLORING_ENABLED
        const uint16_t hldColor = tetrisPieceColor(static_cast<uint8_t>(heldType + 1));
#endif
        for (uint8_t pr = 0; pr < 4; pr++)
            for (uint8_t pc = 0; pc < 4; pc++)
                if (TetrisGame::pieceCell(heldType, 0, pr, pc)) {
                    display->fillRect(previewX + static_cast<int16_t>(pc) * prevPx, hldY + static_cast<int16_t>(pr) * prevPx,
                                      prevPx - 1, prevPx - 1);
#if GRAPHICS_TFT_COLORING_ENABLED
                    graphics::registerTFTColorRegionDirect(previewX + static_cast<int16_t>(pc) * prevPx,
                                                           hldY + static_cast<int16_t>(pr) * prevPx, prevPx - 1, prevPx - 1,
                                                           hldColor, graphics::TFTPalette::Black);
#endif
                }
    } else {
        display->drawString(rcx, hldY + prevPx, "---");
    }
}

void Tetris::drawPlaying(OLEDDisplay *display, int16_t x, int16_t y)
{
    drawPlayfield(display, x, y);
}

uint32_t Tetris::gameType() const
{
    return meshtastic_GameType_GAME_TETRIS;
}

#if GAMES_ANNOUNCE_HIGH_SCORE

void Tetris::onAnnounceScore(GamesModule &host, const char *initials, uint32_t score)
{
    if (score == 0 || !service)
        return;
    announceHighScore(host, score, initials);
}

void Tetris::announceHighScore(GamesModule &host, uint32_t score, const char *name)
{
    if (!service)
        return;
    meshtastic_GameLeaderboard lb = meshtastic_GameLeaderboard_init_default;
    lb.game = meshtastic_GameType_GAME_TETRIS;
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
        LOG_INFO("Tetris: broadcast score %lu", static_cast<unsigned long>(score));
    } else {
        LOG_WARN("Tetris: pb_encode score failed");
        packetPool.release(p);
    }
}

#endif // GAMES_ANNOUNCE_HIGH_SCORE

#endif // HAS_SCREEN && BASEUI_HAS_GAMES
