#include "SnakeGame.h"

void SnakeGame::configure(uint8_t w, uint8_t h)
{
    if (static_cast<uint16_t>(w) * h > MAX_CELLS) {
        // Scale down proportionally until it fits.
        while (static_cast<uint16_t>(w) * h > MAX_CELLS) {
            w--;
            h--;
        }
    }
    w_ = w > 0 ? w : 1;
    h_ = h > 0 ? h : 1;
}

void SnakeGame::setRows(int16_t rows)
{
    configure(GRID_W, rows < GRID_H ? GRID_H : (rows > MAX_GRID_H ? MAX_GRID_H : static_cast<uint8_t>(rows)));
}

void SnakeGame::reset(uint32_t seed)
{
    memset(occ, 0, sizeof(occ));
    len = 0;
    points = 0;
    alive = true;
    won = false;
    rng = seed ? seed : 0xA5A5A5A5u; // xorshift32 must never be seeded with 0

    // Spawn a START_LEN snake horizontally in the middle of the board, heading right, with the
    // head at the centre and the body trailing to its left.
    const uint8_t cx = w_ / 2;
    const uint8_t cy = h_ / 2;
    dir = DIR_RIGHT;
    turnCount = 0;
    tailIdx = 0;
    for (uint8_t i = 0; i < START_LEN; i++) {
        const uint8_t x = static_cast<uint8_t>(cx - (START_LEN - 1) + i);
        body[i] = {x, cy};
        setOcc(cellIndex(x, cy));
        len++;
    }
    headIdx = static_cast<uint16_t>(START_LEN - 1);

    placeFood();
}

bool SnakeGame::isReverse(Direction a, Direction b)
{
    return (a == DIR_UP && b == DIR_DOWN) || (a == DIR_DOWN && b == DIR_UP) || (a == DIR_LEFT && b == DIR_RIGHT) ||
           (a == DIR_RIGHT && b == DIR_LEFT);
}

bool SnakeGame::setDirection(Direction d)
{
    const Direction last = turnCount ? turns[turnCount - 1] : dir;
    if (d == last)
        return true; // already heading there (e.g. a held key repeating)
    if (isReverse(last, d)) {
        if (turnCount == 0)
            return false;
        // d is perpendicular to the heading before the turn it replaces, so it can't be a reversal
        turns[turnCount - 1] = d;
        return true;
    }
    if (turnCount == MAX_TURNS)
        return false;
    turns[turnCount++] = d;
    return true;
}

void SnakeGame::turn(bool clockwise)
{
    // Indexed by Direction (UP, DOWN, LEFT, RIGHT). Screen space has y growing downward, so the
    // clockwise cycle the player sees is UP -> RIGHT -> DOWN -> LEFT.
    static constexpr Direction CW[4] = {DIR_RIGHT, DIR_LEFT, DIR_UP, DIR_DOWN};
    static constexpr Direction CCW[4] = {DIR_LEFT, DIR_RIGHT, DIR_DOWN, DIR_UP};
    const Direction last = turnCount ? turns[turnCount - 1] : dir;
    setDirection(clockwise ? CW[last] : CCW[last]);
}

uint32_t SnakeGame::nextRandom()
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng = x;
    return x;
}

bool SnakeGame::placeFood()
{
    const uint16_t free = static_cast<uint16_t>(cellCount() - len);
    if (free == 0)
        return false;

    uint16_t k = static_cast<uint16_t>(nextRandom() % free);
    for (uint16_t idx = 0; idx < cellCount(); idx++) {
        if (!getOcc(idx)) {
            if (k == 0) {
                foodCell = {static_cast<uint8_t>(idx % w_), static_cast<uint8_t>(idx / w_)};
                return true;
            }
            k--;
        }
    }
    return false; // unreachable while free > 0
}

bool SnakeGame::step()
{
    if (!alive)
        return false;

    if (turnCount) { // commit one queued turn
        dir = turns[0];
        turns[0] = turns[1];
        turnCount--;
    }

    const Cell h = body[headIdx];
    int16_t nx = h.x;
    int16_t ny = h.y;
    switch (dir) {
    case DIR_UP:
        ny--;
        break;
    case DIR_DOWN:
        ny++;
        break;
    case DIR_LEFT:
        nx--;
        break;
    case DIR_RIGHT:
        nx++;
        break;
    }

    // Wall collision (signed math catches the 0-- underflow too).
    if (nx < 0 || nx >= w_ || ny < 0 || ny >= h_) {
        alive = false;
        return false;
    }

    const uint16_t nidx = cellIndex(static_cast<uint8_t>(nx), static_cast<uint8_t>(ny));
    const bool eating = (nx == foodCell.x && ny == foodCell.y);

    // When not eating the tail vacates this tick, so free it first: moving into the cell the
    // tail is leaving is legal (classic snake), moving into any other body cell is fatal.
    if (!eating) {
        clearOcc(cellIndex(body[tailIdx].x, body[tailIdx].y));
        tailIdx = static_cast<uint16_t>((tailIdx + 1) % CAP);
        len--;
    }

    if (getOcc(nidx)) {
        alive = false;
        return false;
    }

    // Advance the head into the new cell.
    headIdx = static_cast<uint16_t>((headIdx + 1) % CAP);
    body[headIdx] = {static_cast<uint8_t>(nx), static_cast<uint8_t>(ny)};
    setOcc(nidx);
    len++;

    if (eating) {
        points++;
        if (!placeFood()) {
            won = true;
            alive = false; // board completely filled -- the player won
        }
    }

    return alive;
}
