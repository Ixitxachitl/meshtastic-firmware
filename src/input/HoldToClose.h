#pragma once

#include <cstdint>

/// Tells a tap of the exit key from a hold that closes the app. A tap acts on release, once it can't become a hold.
class HoldToClose
{
  public:
    // The CardputerZero launcher's own timing: it ends the app after the same three seconds.
    static constexpr uint32_t HINT_MS = 500;
    static constexpr uint32_t CLOSE_MS = 3000;

    enum class Action : uint8_t { None, Tap, ShowHint, HideHint, Close };

    void press(uint32_t nowMs)
    {
        if (state != State::Idle)
            return;
        state = State::Pressed;
        pressedMs = nowMs;
    }

    Action release()
    {
        const State was = state;
        state = State::Idle;
        return was == State::Pressed ? Action::Tap : was == State::Hinting ? Action::HideHint : Action::None;
    }

    /// Call regularly. ShowHint comes once per second shown; secondsLeft() is the number to show.
    Action poll(uint32_t nowMs)
    {
        if (state != State::Pressed && state != State::Hinting)
            return Action::None;
        const uint32_t held = nowMs - pressedMs;
        if (held >= CLOSE_MS) {
            state = State::Closing;
            return Action::Close;
        }
        if (held < HINT_MS)
            return Action::None;
        const uint8_t seconds = (CLOSE_MS - held + 999) / 1000;
        if (state == State::Hinting && seconds == shownSeconds)
            return Action::None;
        state = State::Hinting;
        shownSeconds = seconds;
        return Action::ShowHint;
    }

    uint8_t secondsLeft() const { return shownSeconds; }

  private:
    enum class State : uint8_t { Idle, Pressed, Hinting, Closing };
    State state = State::Idle;
    uint32_t pressedMs = 0;
    uint8_t shownSeconds = 0;
};
