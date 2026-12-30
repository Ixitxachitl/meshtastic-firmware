#include "Breakout.h"
#include <cstring> // strcmp, for the stick-source test in isPolledStickRepeat()

// ===========================================================================
// Pure BreakoutGame logic (no display/FS dependencies; always compiled)
// ===========================================================================

uint32_t BreakoutGame::nextRandom()
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x;
    return x;
}

void BreakoutGame::buildBricks()
{
    for (uint8_t r = 0; r < BRICK_ROWS; r++)
        for (uint8_t c = 0; c < BRICK_COLS; c++)
            bricks[r][c] = 1;
    bricksLeft = static_cast<uint16_t>(BRICK_ROWS) * BRICK_COLS;
}

void BreakoutGame::serveBall()
{
    // Park the ball on the paddle, aimed upward at a slight angle whose side is chosen randomly so
    // successive serves are not identical. The paddle stays where the player left it.
    ballPxX = static_cast<int32_t>(BOARD_W / 2) * SUBPX;
    ballPxY = static_cast<int32_t>(paddleY() - 2) * SUBPX;
    ballVx = (nextRandom() & 1u) ? 14 : -14;
    ballVy = -BALL_VY;
    ballDocked = true; // wait for the player to fire before the ball moves
}

void BreakoutGame::launchBall()
{
    if (alive)
        ballDocked = false;
}

void BreakoutGame::nextLevel()
{
    levelNum++;
    buildBricks();
    serveBall();
}

void BreakoutGame::reset(uint32_t seed)
{
    rng = seed ? seed : 0xA5A5A5A5u; // xorshift32 must never be seeded with 0
    points = 0;
    livesLeft = START_LIVES;
    levelNum = 1;
    alive = true;
    // A new game starts centred. serveBall() deliberately does NOT re-centre, so the paddle keeps
    // the player's position between lives.
    paddleLeft = (BOARD_W - PADDLE_W) / 2;
    buildBricks();
    serveBall();
}

void BreakoutGame::movePaddle(int16_t dxPx)
{
    if (!alive)
        return;
    paddleLeft += dxPx;
    if (paddleLeft < 0)
        paddleLeft = 0;
    else if (paddleLeft > BOARD_W - PADDLE_W)
        paddleLeft = BOARD_W - PADDLE_W;
}

void BreakoutGame::moveLeft()
{
    movePaddle(-PADDLE_STEP);
}

void BreakoutGame::moveRight()
{
    movePaddle(PADDLE_STEP);
}

bool BreakoutGame::step()
{
    if (!alive)
        return false;

    // Waiting to serve: the ball rides the centre of the paddle (so it still aims by sliding) and
    // no physics, collisions or life losses happen until the player fires it.
    if (ballDocked) {
        ballPxX = static_cast<int32_t>(paddleLeft + PADDLE_W / 2) * SUBPX;
        ballPxY = static_cast<int32_t>(paddleY() - 2) * SUBPX;
        return true;
    }

    // The ball moves every step at half the speed it once moved every other step: the same pace, drawn twice as
    // often, and collisions checked at twice the resolution.
    ballPxX += ballVx;
    ballPxY += ballVy;

    int16_t px = static_cast<int16_t>(ballPxX / SUBPX);
    int16_t py = static_cast<int16_t>(ballPxY / SUBPX);

    // Side walls.
    if (px <= 0) {
        ballPxX = 0;
        px = 0;
        ballVx = -ballVx;
    } else if (px >= BOARD_W - 1) {
        ballPxX = static_cast<int32_t>(BOARD_W - 1) * SUBPX;
        px = BOARD_W - 1;
        ballVx = -ballVx;
    }
    // Top wall (topWallY may be negative so the ball can travel through the score bar overlay).
    if (py <= topWallY) {
        ballPxY = static_cast<int32_t>(topWallY) * SUBPX;
        py = topWallY;
        ballVy = -ballVy;
    }

    // Bricks: at most one brick per step (single, blocky reflection off the bottom/top face).
    if (py >= brickTopY && py < brickTopY + BRICK_ROWS * brickH()) {
        const int r = (py - brickTopY) / brickH();
        const int c = px / BRICK_W;
        if (r >= 0 && r < BRICK_ROWS && c >= 0 && c < BRICK_COLS && bricks[r][c]) {
            bricks[r][c] = 0;
            bricksLeft--;
            points += POINTS_PER_BRICK;
            ballVy = -ballVy;
            if (bricksLeft == 0) {
                nextLevel();
                return true;
            }
        }
    }

    // Paddle: bounce up and steer horizontally based on where the ball struck.
    if (ballVy > 0 && py >= paddleY() - 1 && py <= paddleY() + PADDLE_H) {
        if (px >= paddleLeft && px < paddleLeft + PADDLE_W) {
            ballPxY = static_cast<int32_t>(paddleY() - 1) * SUBPX;
            ballVy = -BALL_VY;
            // Six zones across the paddle map to increasing outward angles; no zone is vertical.
            static const int16_t vxByZone[6] = {-24, -14, -4, 4, 14, 24};
            int zone = ((px - paddleLeft) * 6) / PADDLE_W;
            if (zone < 0)
                zone = 0;
            else if (zone > 5)
                zone = 5;
            ballVx = vxByZone[zone];
        }
    }

    // Ball lost past the bottom edge.
    if (py >= height) {
        if (livesLeft > 0)
            livesLeft--;
        if (livesLeft == 0) {
            alive = false;
            return false;
        }
        serveBall();
    }

    return alive;
}

// ===========================================================================
// Breakout adapter (display + persistence; BaseUI games build only)
// ===========================================================================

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
#include "mesh/Throttle.h"
#include "mesh/generated/meshtastic/game.pb.h"
#include <pb_decode.h>
#include <pb_encode.h>
#if ARCH_PORTDUINO
#include "input/ArcadeBonnet.h"
#endif
#if ARCH_PORTDUINO && defined(__linux__)
#include "input/LinuxJoystick.h"
#elif HAS_TFT && ARCH_PORTDUINO
#include "graphics/TFTDisplay.h"
#endif
#if defined(M5STACK_CARDPUTER_ADV)
#include "input/cardKbI2cImpl.h"
#endif

// Paddle pixels moved per tick while a joystick direction is held (continuous polling path).
static constexpr int16_t PADDLE_POLL_STEP = 3;

#if GRAPHICS_TFT_COLORING_ENABLED
// Classic Breakout brick-wall colours, top row to bottom.
static uint16_t brickRowColor(uint8_t row)
{
    using namespace graphics;
    switch (row) {
    case 0:
        return TFTPalette::Red;
    case 1:
        return TFTPalette::Orange;
    case 2:
        return TFTPalette::Yellow;
    case 3:
        return TFTPalette::Green;
    default:
        return TFTPalette::Cyan;
    }
}
#endif

Breakout::Breakout()
{
    scores_.load();
}

// Height of the score bar above the playfield. On small displays (OLED) reserve no vertical space for it -
// score overlays the game and the full height is used.  On larger displays a fixed 16-px bar avoids squish.
static int16_t scoreBarH(int16_t displayH)
{
    return displayH < 100 ? 0 : 16;
}

void Breakout::start(uint32_t seed)
{
    // Wider displays scale the default board up; one no wider than the board gets a taller board instead.
    OLEDDisplay *display = screen ? screen->getDisplayDevice() : nullptr;
    if (display) {
        const int16_t dH = display->getHeight();
        game.setHeight(display->getWidth() > BreakoutGame::BOARD_W ? BreakoutGame::BOARD_H
                                                                   : static_cast<int16_t>(dH - scoreBarH(dH)));
    }
    game.reset(seed);
    paddleVel = 0; // a latched direction must not carry into the next game
}

int32_t Breakout::tickIntervalMs() const
{
    // The ball and paddle both advance every step(), so this is also the redraw rate. Speed ramps with
    // level: ~22 ms base, floor 10 ms.
    int32_t iv = 45 - static_cast<int32_t>(game.level() - 1) * 5;
    if (iv < 20)
        iv = 20;
    return iv / 2;
}

#if ARCH_PORTDUINO
// The held horizontal zone (-1 / 0 / +1) of whichever polled stick is pushed: the USB gamepad's
// D-pad, the Arcade Bonnet's joystick, or the desktop SDL window's arrow keys. All report it the
// instant the stick moves, independent of their slow typematic repeat.
static int heldPaddleZone()
{
#if defined(__linux__)
    if (aLinuxJoystick && aLinuxJoystick->heldXZone() != 0)
        return aLinuxJoystick->heldXZone();
#elif HAS_TFT
    // Desktop SDL window (e.g. native-windows-tft) always has the host's physical keyboard (see
    // main.cpp's kb_found comment). TB_LEFT/TB_RIGHT are not real GPIO on this build (portduino's
    // generic RPi-trackball default), so tick() takes this path instead of the GPIO one.
    if (TFTDisplay::heldXZone() != 0)
        return TFTDisplay::heldXZone();
#endif
    if (arcadeBonnet && arcadeBonnet->heldXZone() != 0)
        return arcadeBonnet->heldXZone();
    return 0;
}

// True if this LEFT/RIGHT is a polled stick's own repeat while that stick is held, which tick()
// already turns into paddle movement. All three parts are load-bearing:
//   source  -- the event actually came from that stick. Without it, LEFT/RIGHT from the keyboard
//              or touchscreen is swallowed too; aLinuxJoystick is constructed on every Linux host
//              whether or not a gamepad is configured, so a pointer check alone is true even with
//              nothing attached.
//   kbchar  -- no button produced it, so it is the stick axis. A shoulder button mapped to
//              left/right is a discrete press the axis poll knows nothing about, and must still
//              nudge the paddle.
//   heldX   -- the axis is what is driving right now, so tick() already has it covered.
static bool isPolledStickRepeat(const InputEvent *event)
{
    if (event->kbchar != 0 || !event->source)
        return false;
#if defined(__linux__)
    if (aLinuxJoystick && aLinuxJoystick->originName() && strcmp(event->source, aLinuxJoystick->originName()) == 0)
        return aLinuxJoystick->heldXZone() != 0;
#endif
    if (arcadeBonnet && arcadeBonnet->originName() && strcmp(event->source, arcadeBonnet->originName()) == 0)
        return arcadeBonnet->heldXZone() != 0;
    return false;
}
#endif

bool Breakout::tick()
{
#if BREAKOUT_TOGGLE_PADDLE
    // Presses only, no hold: handleInput() latches paddleVel, which runs until toggled off or a wall stops it.
    if (paddleVel != 0) {
        game.movePaddle(paddleVel);
        if ((paddleVel > 0 && game.paddleX() >= BreakoutGame::BOARD_W - BreakoutGame::PADDLE_W) ||
            (paddleVel < 0 && game.paddleX() <= 0))
            paddleVel = 0;
    }
#elif ARCH_PORTDUINO && (defined(__linux__) || HAS_TFT)
    // Poll the stick's held direction directly so the paddle glides continuously instead of
    // creeping along at the D-pad's slow auto-repeat rate.
    {
        const int held = heldPaddleZone();
        if (held < 0)
            game.movePaddle(-PADDLE_POLL_STEP);
        else if (held > 0)
            game.movePaddle(PADDLE_POLL_STEP);
    }
#elif defined(HAS_TRACKBALL)
#if defined(HAS_TRACKBALL) && defined(TB_THRESHOLD)
    // Optical trackball (TB_THRESHOLD set): velocity driven by handleInput() events.
    if (paddleVel != 0) {
        game.movePaddle(paddleVel);
        if ((paddleVel > 0 && game.paddleX() >= BreakoutGame::BOARD_W - BreakoutGame::PADDLE_W) ||
            (paddleVel < 0 && game.paddleX() <= 0))
            paddleVel = 0; // wall contact kills coast
        else if (!Throttle::isWithinTimespanMs(lastDirEventMs, PADDLE_COAST_MS))
            paddleVel += (paddleVel > 0) ? -1 : 1;
    }
#else
    // Device has discrete direction GPIO (INPUT_PULLUP, active-low) - poll pin state each tick
    // for true held detection and smooth acceleration. TB_LEFT/TB_RIGHT read 255 (unbound) on
    // portduino builds with no trackball wired in yaml (e.g. native-windows-tft, which inherits
    // HAS_TRACKBALL=1 from architecture.h's generic RPi-GPIO support) -- digitalRead() on an
    // unbound pin indexes past the simulated GPIO table, so fall back to the event-driven decay
    // path instead of touching it.
    if (TB_LEFT != 255 && TB_RIGHT != 255) {
        const bool heldLeft = !digitalRead(TB_LEFT);
        const bool heldRight = !digitalRead(TB_RIGHT);
        if (heldLeft && !heldRight) {
            if (paddleVel > 0)
                paddleVel = 0; // instant direction flip
            paddleVel = (paddleVel - 1 < -PADDLE_VEL_MAX) ? -PADDLE_VEL_MAX : static_cast<int16_t>(paddleVel - 1);
        } else if (heldRight && !heldLeft) {
            if (paddleVel < 0)
                paddleVel = 0;
            paddleVel = (paddleVel + 1 > PADDLE_VEL_MAX) ? PADDLE_VEL_MAX : static_cast<int16_t>(paddleVel + 1);
        } else {
            paddleVel = (paddleVel > 0) ? paddleVel - 1 : (paddleVel < 0) ? paddleVel + 1 : 0;
        }
        if (paddleVel != 0)
            game.movePaddle(paddleVel);
    } else if (paddleVel != 0) {
        game.movePaddle(paddleVel);
        paddleVel += (paddleVel > 0) ? -1 : 1;
    }
#endif
#elif defined(M5STACK_CARDPUTER_ADV)
    // Cardputer: poll the TCA8418 held-key state each tick for smooth continuous paddle movement.
    if (cardKbI2cImpl) {
        bool heldLeft = false, heldRight = false;
        cardKbI2cImpl->isNavKeyHeld(heldLeft, heldRight);
        if (heldLeft && !heldRight) {
            if (paddleVel > 0)
                paddleVel = 0;
            paddleVel = (paddleVel - 1 < -PADDLE_VEL_MAX) ? -PADDLE_VEL_MAX : static_cast<int16_t>(paddleVel - 1);
        } else if (heldRight && !heldLeft) {
            if (paddleVel < 0)
                paddleVel = 0;
            paddleVel = (paddleVel + 1 > PADDLE_VEL_MAX) ? PADDLE_VEL_MAX : static_cast<int16_t>(paddleVel + 1);
        } else {
            paddleVel = (paddleVel > 0) ? paddleVel - 1 : (paddleVel < 0) ? paddleVel + 1 : 0;
        }
        if (paddleVel != 0)
            game.movePaddle(paddleVel);
    }
#else
    // Fallback: event-driven velocity set by handleInput(), decay each tick.
    if (paddleVel != 0) {
        game.movePaddle(paddleVel);
        paddleVel += (paddleVel > 0) ? -1 : 1;
    }
#endif
    return game.step();
}

void Breakout::handleInput(const InputEvent *event)
{
    const input_broker_event ev = event->inputEvent;
    // Serve: B (CANCEL/BACK, forwarded here via wantsBackButton) or A (SELECT) fires a docked ball.
    if (ev == INPUT_BROKER_CANCEL || ev == INPUT_BROKER_BACK || ev == INPUT_BROKER_SELECT || ev == INPUT_BROKER_SELECT_LONG) {
        game.launchBall();
        return;
    }
#if BREAKOUT_TOGGLE_PADDLE
    // The same direction again stops the paddle; the other direction reverses it straight away.
    if (ev == INPUT_BROKER_LEFT)
        paddleVel = (paddleVel < 0) ? 0 : static_cast<int16_t>(-PADDLE_TOGGLE_VEL);
    else if (ev == INPUT_BROKER_RIGHT)
        paddleVel = (paddleVel > 0) ? 0 : PADDLE_TOGGLE_VEL;
#else
#if ARCH_PORTDUINO
    // While a polled stick is held, tick() moves the paddle itself; its repeats would double-move.
    if ((ev == INPUT_BROKER_LEFT || ev == INPUT_BROKER_RIGHT) && isPolledStickRepeat(event))
        return;
#endif
#if defined(HAS_TRACKBALL) && defined(TB_THRESHOLD)
    // Optical trackball (T-Deck): snap to full speed on each roll event.
    if (ev == INPUT_BROKER_LEFT) {
        paddleVel = -PADDLE_TB_VEL_MAX;
        lastDirEventMs = millis();
        return;
    } else if (ev == INPUT_BROKER_RIGHT) {
        paddleVel = PADDLE_TB_VEL_MAX;
        lastDirEventMs = millis();
        return;
    }
#endif
#if HAS_TFT && ARCH_PORTDUINO
    // tick() polls TFTDisplay::heldXZone() directly each frame for continuous hold-to-move input
    // (see tick()) -- ignore the discrete events here to avoid double-moving.
    if (ev == INPUT_BROKER_LEFT || ev == INPUT_BROKER_RIGHT)
        return;
#elif !defined(TB_THRESHOLD) && defined(HAS_TRACKBALL)
    // Paddle is polled every tick() via GPIO, but only when real pins are bound (see tick()) --
    // ignore LEFT/RIGHT here in that case to avoid double-moving on the key-release edge. When
    // unbound (TB_LEFT/TB_RIGHT == 255) tick() uses the event-driven path instead, so let these
    // events fall through to set paddleVel below.
    if ((ev == INPUT_BROKER_LEFT || ev == INPUT_BROKER_RIGHT) && TB_LEFT != 255 && TB_RIGHT != 255)
        return;
#elif defined(M5STACK_CARDPUTER_ADV)
    // Cardputer polls held-key state every tick(); ignore LEFT/RIGHT to avoid double-moving.
    if (ev == INPUT_BROKER_LEFT || ev == INPUT_BROKER_RIGHT)
        return;
#endif
    const uint32_t now = millis();
    switch (ev) {
    case INPUT_BROKER_LEFT: {
        const bool sameDir = (paddleVel < 0);
        const bool recent = Throttle::isWithinTimespanMs(lastDirEventMs, PADDLE_ACCEL_WINDOW_MS);
        if (sameDir && recent)
            paddleVel = (paddleVel - PADDLE_VEL_STEP < -PADDLE_VEL_MAX) ? -PADDLE_VEL_MAX
                                                                        : static_cast<int16_t>(paddleVel - PADDLE_VEL_STEP);
        else
            paddleVel = -PADDLE_VEL_STEP;
        lastDirEventMs = now;
        break;
    }
    case INPUT_BROKER_RIGHT: {
        const bool sameDir = (paddleVel > 0);
        const bool recent = Throttle::isWithinTimespanMs(lastDirEventMs, PADDLE_ACCEL_WINDOW_MS);
        if (sameDir && recent)
            paddleVel = (paddleVel + PADDLE_VEL_STEP > PADDLE_VEL_MAX) ? PADDLE_VEL_MAX
                                                                       : static_cast<int16_t>(paddleVel + PADDLE_VEL_STEP);
        else
            paddleVel = PADDLE_VEL_STEP;
        lastDirEventMs = now;
        break;
    }
    default:
        break;
    }
#endif // BREAKOUT_TOGGLE_PADDLE
}

void Breakout::drawAttract(OLEDDisplay *display, int16_t x, int16_t y)
{
    display->setColor(WHITE);
    const int16_t w = display->getWidth();
    const int16_t dH = display->getHeight();
    const int16_t cx = x + w / 2;
    const int16_t scale = dH / 64;
    auto syOff = [&](int16_t gy) -> int16_t { return static_cast<int16_t>(y + static_cast<int32_t>(gy) * dH / 64); };
    display->setFont(FONT_SMALL);
    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->drawString(cx, y, "B R E A K O U T");
    const int16_t logoX = x + (w - breakout_width * scale) / 2;
    const int16_t logoY = syOff(15);
    drawXbmScaled(display, logoX, logoY, breakout_width, breakout_height, breakout, scale);
#if GRAPHICS_TFT_COLORING_ENABLED
    // The glyph is three brick courses, a ball, and a paddle -- colour each to match the game.
    const uint16_t abg = graphics::getThemeBodyBg();
    graphics::registerTFTColorRegionDirect(logoX, logoY + 1 * scale, breakout_width * scale, 2 * scale, graphics::TFTPalette::Red,
                                           abg);
    graphics::registerTFTColorRegionDirect(logoX, logoY + 4 * scale, breakout_width * scale, 2 * scale,
                                           graphics::TFTPalette::Yellow, abg);
    graphics::registerTFTColorRegionDirect(logoX, logoY + 7 * scale, breakout_width * scale, 2 * scale,
                                           graphics::TFTPalette::Green, abg);
    graphics::registerTFTColorRegionDirect(logoX + 4 * scale, logoY + 14 * scale, 8 * scale, 2 * scale,
                                           graphics::TFTPalette::Blue, abg); // paddle
    graphics::registerTFTColorRegionDirect(logoX + 7 * scale, logoY + 10 * scale, 2 * scale, 2 * scale,
                                           graphics::TFTPalette::White, abg); // ball
#endif
    char hi[32];
    if (scores_.scoreAt(0) > 0 && scores_.nameAt(0)[0] != '\0')
        snprintf(hi, sizeof(hi), "High: %s %lu", scores_.nameAt(0), static_cast<unsigned long>(scores_.scoreAt(0)));
    else
        snprintf(hi, sizeof(hi), "High: %lu", static_cast<unsigned long>(scores_.scoreAt(0)));
    display->drawString(cx, syOff(34), hi);
    display->drawString(cx, syOff(48), "SEL=Play  Hold=Scores");
}

void Breakout::drawPlaying(OLEDDisplay *display, int16_t x, int16_t y)
{
    display->setColor(WHITE);
    display->setFont(FONT_SMALL);

    const int16_t dW = display->getWidth();
    const int16_t dH = display->getHeight();
    const int16_t SCORE_BAR_H = scoreBarH(dH);
    const int16_t gameH = static_cast<int16_t>(dH - SCORE_BAR_H);
    // Ball bounces off the physical top of the screen (passes through any score overlay).
    game.setTopWall(SCORE_BAR_H > 0 ? static_cast<int16_t>(-static_cast<int32_t>(SCORE_BAR_H) * game.boardH() / gameH)
                                    : static_cast<int16_t>(0));
    // Bricks: ~3-px gap below score bar on large displays; clear the 13-px font on OLED overlay.
    {
        const int16_t gap = SCORE_BAR_H > 0 ? static_cast<int16_t>(3) : static_cast<int16_t>(14);
        const int16_t bt = static_cast<int16_t>(gap * game.boardH() / gameH);
        game.setBrickTop(bt > BreakoutGame::BRICK_TOP ? bt : BreakoutGame::BRICK_TOP);
    }

    // Project game-space coordinates (BOARD_W x boardH()) to screen pixels.
    auto sx = [&](int16_t gx) -> int16_t {
        return static_cast<int16_t>(x + static_cast<int32_t>(gx) * dW / BreakoutGame::BOARD_W);
    };
    auto sy = [&](int16_t gy) -> int16_t {
        return static_cast<int16_t>(y + SCORE_BAR_H + static_cast<int32_t>(gy) * gameH / game.boardH());
    };
    auto sw = [&](int16_t gw) -> int16_t {
        const int16_t r = static_cast<int16_t>(static_cast<int32_t>(gw) * dW / BreakoutGame::BOARD_W);
        return r > 0 ? r : static_cast<int16_t>(1);
    };
    auto sh = [&](int16_t gh) -> int16_t {
        const int16_t r = static_cast<int16_t>(static_cast<int32_t>(gh) * gameH / game.boardH());
        return r > 0 ? r : static_cast<int16_t>(1);
    };

    // Score row (top-left), remaining lives as small squares (top-right) inside the score bar.
    char buf[16];
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    snprintf(buf, sizeof(buf), "Sc %lu", static_cast<unsigned long>(game.score()));
    display->drawString(x + 2, y, buf);
    for (uint8_t i = 0; i < game.lives(); i++)
        display->fillRect(x + dW - sw(3) - i * sw(4), y + 2, sw(2), sh(2));

    // Bricks.
    for (uint8_t r = 0; r < BreakoutGame::BRICK_ROWS; r++)
        for (uint8_t c = 0; c < BreakoutGame::BRICK_COLS; c++)
            if (game.brickAt(r, c))
                display->fillRect(sx(c * BreakoutGame::BRICK_W), sy(game.getBrickTop() + r * game.brickH()),
                                  sw(BreakoutGame::BRICK_W - 1), sh(game.brickH() - 1));

    // Paddle.
    display->fillRect(sx(game.paddleX()), sy(game.paddleY()), sw(BreakoutGame::PADDLE_W), sh(BreakoutGame::PADDLE_H));

    // Ball: square, sized to the shorter screen-space dimension of 2 game pixels.
    const int16_t _bmn = sw(2) < sh(2) ? sw(2) : sh(2);
    const int16_t ballPx = _bmn < 2 ? static_cast<int16_t>(2) : _bmn;
    // From the sub-pixel position, so the ball glides instead of snapping a whole scaled-up board pixel at a time.
    const int16_t ballSx =
        static_cast<int16_t>(x + game.ballSubX() * dW / (static_cast<int32_t>(BreakoutGame::BOARD_W) * BreakoutGame::SUBPX));
    const int16_t ballSy = static_cast<int16_t>(
        y + SCORE_BAR_H + game.ballSubY() * gameH / (static_cast<int32_t>(game.boardH()) * BreakoutGame::SUBPX));
    display->fillRect(ballSx, ballSy, ballPx, ballPx);

    // Waiting to serve: prompt the player (the ball rides the paddle until then).
    if (game.isBallDocked()) {
        display->setTextAlignment(TEXT_ALIGN_CENTER);
        display->drawString(x + dW / 2, sy(game.paddleY()) - FONT_HEIGHT_SMALL - 4, "B TO SERVE");
    }

#if GRAPHICS_TFT_COLORING_ENABLED
    // Colour the wall by row, plus a blue paddle and white ball.
    const uint16_t bg = graphics::getThemeBodyBg();
    for (uint8_t r = 0; r < BreakoutGame::BRICK_ROWS; r++)
        graphics::registerTFTColorRegionDirect(x, sy(game.getBrickTop() + r * game.brickH()), dW, sh(game.brickH() - 1),
                                               brickRowColor(r), bg);
    graphics::registerTFTColorRegionDirect(sx(game.paddleX()), sy(game.paddleY()), sw(BreakoutGame::PADDLE_W),
                                           sh(BreakoutGame::PADDLE_H), graphics::TFTPalette::Blue, bg);
    graphics::registerTFTColorRegionDirect(ballSx, ballSy, ballPx, ballPx, graphics::TFTPalette::White, bg);
#endif
}

// ---------------------------------------------------------------------------
uint32_t Breakout::gameType() const
{
    return meshtastic_GameType_GAME_BREAKOUT;
}

#if GAMES_ANNOUNCE_HIGH_SCORE

void Breakout::onAnnounceScore(GamesModule &host, const char *initials, uint32_t score)
{
    if (score == 0 || !service)
        return;
    announceHighScore(host, score, initials);
}

void Breakout::announceHighScore(GamesModule &host, uint32_t score, const char *name)
{
    if (!service)
        return;
    meshtastic_GameLeaderboard lb = meshtastic_GameLeaderboard_init_default;
    lb.game = meshtastic_GameType_GAME_BREAKOUT;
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
        LOG_INFO("Breakout: broadcast score %lu", static_cast<unsigned long>(score));
    } else {
        LOG_WARN("Breakout: pb_encode score failed");
        packetPool.release(p);
    }
}

#endif // GAMES_ANNOUNCE_HIGH_SCORE

#endif // HAS_SCREEN && BASEUI_HAS_GAMES
