#pragma once
#if defined(PORTDUINO_PULSE_AUDIO)
#include <cstddef>
#include <cstdint>

// SdlAudio's output on Linux builds without SDL: mono 16-bit PCM to the PulseAudio (or PipeWire) server.
// Everything that can block happens on a thread of its own, so these all return at once.
namespace portduino_audio::pulse
{
/// Append samples to what is playing. Dropped while no sound server can be reached.
void queue(const int16_t *samples, size_t count, uint32_t sampleRate);

/// True until the last queued sample has been heard.
bool busy();

/// Drop whatever is queued or playing.
void clear();
} // namespace portduino_audio::pulse
#endif
