#include "PulseAudio.h"

#if defined(PORTDUINO_PULSE_AUDIO)

#include "configuration.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <pulse/error.h>
#include <pulse/simple.h>
#include <pulse/timeval.h>
#include <thread>
#include <vector>

namespace portduino_audio::pulse
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr uint32_t kBufferMs = 100;                  // held by the server, so also how long clear() can take to be heard
constexpr uint32_t kWriteMs = 25;                    // written at a time, between looks at clear()
constexpr auto kIdleClose = std::chrono::seconds(3); // an open stream keeps the amplifier powered
constexpr auto kRetryAfter = std::chrono::seconds(5);
constexpr auto kExitWait = std::chrono::seconds(1); // long enough for the shutdown melody

class Player
{
  public:
    Player()
    {
        std::thread(&Player::loop, this).detach();
        atexit([] { instance().finish(); });
    }

    // Never destroyed: the thread may still be inside libpulse as the process exits.
    static Player &instance()
    {
        static Player *player = new Player();
        return *player;
    }

    void queue(const int16_t *samples, size_t count, uint32_t sampleRate)
    {
        std::lock_guard<std::mutex> g(mutex);
        if (exiting || Clock::now() < retryAt)
            return;
        rate = sampleRate;
        pending.insert(pending.end(), samples, samples + count);
        playing = true;
        changed.notify_all();
    }

    bool busy()
    {
        std::lock_guard<std::mutex> g(mutex);
        return playing;
    }

    void clear()
    {
        std::lock_guard<std::mutex> g(mutex);
        pending.clear();
        flush = playing;
        changed.notify_all();
    }

  private:
    void loop()
    {
        std::unique_lock<std::mutex> lock(mutex);
        while (true) {
            if (!playing) {
                const auto wanted = [this] { return playing; };
                if (!stream) {
                    changed.wait(lock, wanted);
                } else if (!changed.wait_for(lock, kIdleClose, wanted)) {
                    lock.unlock();
                    close();
                    lock.lock();
                }
                continue;
            }

            const bool flushNow = flush;
            flush = false;
            const uint32_t sampleRate = rate;
            const size_t n = std::min<size_t>(pending.size(), sampleRate * kWriteMs / 1000);
            const std::vector<int16_t> chunk(pending.begin(), pending.begin() + n);
            pending.erase(pending.begin(), pending.begin() + n);

            lock.unlock();
            const bool ok = play(chunk, flushNow, sampleRate);
            lock.lock();

            if (!ok) {
                pending.clear();
                retryAt = Clock::now() + kRetryAfter;
            }
            // An empty chunk means the drain is over; anything queued during it goes round again.
            if (!ok || (chunk.empty() && pending.empty())) {
                playing = flush = false;
                changed.notify_all();
            }
        }
    }

    // Writes the chunk, or with nothing left to write waits until all of it has been heard.
    bool play(const std::vector<int16_t> &chunk, bool flushFirst, uint32_t sampleRate)
    {
        int error = 0;
        if (!stream) {
            if (chunk.empty())
                return true;
            const pa_sample_spec spec = {PA_SAMPLE_S16NE, sampleRate, 1};
            pa_buffer_attr buffer;
            buffer.maxlength = buffer.prebuf = buffer.minreq = buffer.fragsize = (uint32_t)-1;
            buffer.tlength = (uint32_t)pa_usec_to_bytes(kBufferMs * PA_USEC_PER_MSEC, &spec);
            stream = pa_simple_new(nullptr, "Meshtastic", PA_STREAM_PLAYBACK, nullptr, "Sounds", &spec, nullptr, &buffer, &error);
            if (!stream) {
                LOG_WARN("Sound: can't reach the sound server: %s", pa_strerror(error));
                return false;
            }
        }

        bool ok = !flushFirst || pa_simple_flush(stream, &error) == 0;
        if (ok && !chunk.empty())
            ok = pa_simple_write(stream, chunk.data(), chunk.size() * sizeof(int16_t), &error) == 0;
        else if (ok)
            ok = pa_simple_drain(stream, &error) == 0; // also what starts a sound shorter than the buffer
        if (!ok) {
            LOG_WARN("Sound: playback failed: %s", pa_strerror(error));
            close();
        }
        return ok;
    }

    void close()
    {
        pa_simple_free(stream);
        stream = nullptr;
    }

    void finish()
    {
        std::unique_lock<std::mutex> lock(mutex);
        exiting = true;
        changed.wait_for(lock, kExitWait, [this] { return !playing; });
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<int16_t> pending;
    uint32_t rate = 0;
    bool playing = false; // something is queued, being written or not yet heard
    bool flush = false;
    bool exiting = false;
    Clock::time_point retryAt{};
    pa_simple *stream = nullptr; // the thread's own
};
} // namespace

void queue(const int16_t *samples, size_t count, uint32_t sampleRate)
{
    Player::instance().queue(samples, count, sampleRate);
}

bool busy()
{
    return Player::instance().busy();
}

void clear()
{
    Player::instance().clear();
}

} // namespace portduino_audio::pulse

#endif
