#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/**
 * Pure, self-contained Snake game logic.
 *
 * Deliberately free of Arduino / Screen / heap dependencies so it can be unit-tested natively
 * (see test/test_snake) and reused by SnakeModule without pulling in the display stack.
 *
 * The board is gridW() x gridH() cells. The snake body lives in a ring buffer sized to the largest
 * board, plus an occupancy bitmap for O(1) collision and food-placement checks. No dynamic
 * allocation: total state is ~2.5 KB and statically sized.
 */
class SnakeGame
{
  public:
    // Playfield dimensions in cells - default chosen so that at 4 px a cell the board and its border
    // exactly fill a 128×64 OLED below a 16 px score bar.
    // Call configure(w, h) before reset() to use a different grid size (e.g. to fill a larger
    // TFT display). MAX_CELLS sizes the static arrays; no heap allocation.
    static constexpr uint8_t GRID_W = 31;
    static constexpr uint8_t GRID_H = 11;
    static constexpr uint8_t MAX_GRID_H = 27;      // tallest setRows() board
    static constexpr uint16_t MAX_CELLS = 48 * 24; // 1152 - ceiling for any supported display

    // Initial snake length at the start of a game.
    static constexpr uint8_t START_LEN = 3;

    /** Set the active grid size before calling reset(). Silently clamps to MAX_CELLS. */
    void configure(uint8_t w, uint8_t h);
    uint8_t gridW() const { return w_; }
    uint8_t gridH() const { return h_; }

    /// Default-width board of the given height, clamped to GRID_H..MAX_GRID_H. Call only before reset().
    void setRows(int16_t rows);
    uint8_t rows() const { return h_; }

    enum Direction : uint8_t { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT };

    struct Cell {
        uint8_t x;
        uint8_t y;
    };

    /**
     * (Re)start a game. The snake spawns horizontally in the middle of the board heading right,
     * and the first food is placed. `seed` drives deterministic food placement (xorshift32).
     */
    void reset(uint32_t seed);

    /**
     * Queue a heading. Each step() commits one, so a quick U-turn (two presses inside one tick)
     * takes both turns. A 180 of the last queued heading replaces it when that is legal, so a
     * mispress can be corrected. Returns false if ignored: a reversal into the neck, or a full queue.
     */
    bool setDirection(Direction d);

    /**
     * Steer relative to the current heading: a quarter turn clockwise, or counter-clockwise.
     * Clockwise is what the player sees on screen (UP -> RIGHT -> DOWN -> LEFT), remembering that
     * y grows downward. Relative to the last queued heading, so two presses inside one tick make
     * a U-turn over two steps.
     */
    void turn(bool clockwise);

    /**
     * Advance the simulation by one tick. Returns true if the snake is still alive afterwards,
     * false if this move ended the game (wall hit, self-collision, or board filled == win).
     * Once dead, further step() calls are no-ops returning false.
     */
    bool step();

    bool isPlaying() const { return alive; }
    bool isWon() const { return won; }
    uint16_t length() const { return len; }
    uint32_t score() const { return points; }

    Cell head() const { return body[headIdx]; }
    Cell food() const { return foodCell; }
    Direction direction() const { return dir; }

    /// True if cell (x,y) is currently part of the snake body.
    bool occupied(uint8_t x, uint8_t y) const { return getOcc(cellIndex(x, y)); }

    /// Iterate the body from tail (i == 0) to head (i == length()-1); used by the renderer.
    Cell bodyAt(uint16_t i) const { return body[(tailIdx + i) % CAP]; }

    /**
     * Test/aid seam: force the next food to a specific cell so unit tests can drive
     * deterministic growth. Unused in production. Caller must pass an unoccupied cell.
     */
    void placeFoodAt(uint8_t x, uint8_t y) { foodCell = {x, y}; }

  private:
    static constexpr uint16_t CAP = MAX_CELLS;

    uint8_t w_ = GRID_W; // active grid width  (set by configure())
    uint8_t h_ = GRID_H; // active grid height (set by configure())
    uint16_t cellCount() const { return static_cast<uint16_t>(w_) * h_; }

    Cell body[CAP] = {};
    uint16_t headIdx = 0;
    uint16_t tailIdx = 0;
    uint16_t len = 0;

    uint8_t occ[(MAX_CELLS + 7) / 8] = {}; // occupancy bitmap, indexed by cellIndex()

    Cell foodCell = {0, 0};
    Direction dir = DIR_RIGHT;
    static constexpr uint8_t MAX_TURNS = 2;
    Direction turns[MAX_TURNS] = {DIR_RIGHT, DIR_RIGHT}; // queued headings, oldest first
    uint8_t turnCount = 0;
    uint32_t points = 0;
    uint32_t rng = 1;
    bool alive = false;
    bool won = false;

    uint16_t cellIndex(uint8_t x, uint8_t y) const { return static_cast<uint16_t>(y) * w_ + x; }
    bool getOcc(uint16_t idx) const { return (occ[idx >> 3] >> (idx & 7)) & 1u; }
    void setOcc(uint16_t idx) { occ[idx >> 3] |= static_cast<uint8_t>(1u << (idx & 7)); }
    void clearOcc(uint16_t idx) { occ[idx >> 3] &= static_cast<uint8_t>(~(1u << (idx & 7))); }

    uint32_t nextRandom();
    bool placeFood(); // returns false if the board is full (no free cell -> win)
    static bool isReverse(Direction a, Direction b);
};
