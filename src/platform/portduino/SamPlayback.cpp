#include "SamPlayback.h"

#if defined(USE_SDL_AUDIO) && defined(MESHTASTIC_ENABLE_TTS)

#include "SdlAudio.h"
#include "audio/sam/ESP8266SAM.h"
#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace portduino_audio
{
namespace
{
// ESP8266SAM::OutputByte() already widens SAM's 8-bit unsigned output to signed 16-bit and
// duplicates it to both channels before calling ConsumeSample(), so sample[0] is ready to
// queue as-is - see ESP8266SAM.cpp.
class VectorSink : public SamAudioOut
{
  public:
    std::vector<int16_t> samples;
    bool begin() override { return true; }
    bool SetRate(int) override { return true; }     // fixed at 22050Hz, matching SdlAudio's device
    bool SetChannels(int) override { return true; } // mono
    bool ConsumeSample(int16_t sample[2]) override
    {
        samples.push_back(sample[0]);
        return true;
    }
};

std::atomic<bool> g_speaking{false};

// SAM loops forever or says nothing when a text makes more phonemes than its buffers hold, so it gets a phrase at a time.
constexpr size_t kMaxPhrase = 60;

// Takes the next phrase off text: up to a sentence end, else a space, else cut at the limit.
std::string nextPhrase(std::string &text)
{
    size_t n = text.size();
    if (n > kMaxPhrase) {
        n = text.find_last_of(".,;:?!\n", kMaxPhrase - 1);
        if (n == std::string::npos)
            n = text.find_last_of(' ', kMaxPhrase - 1);
        n = n == std::string::npos ? kMaxPhrase : n + 1;
    }
    std::string phrase = text.substr(0, n);
    text.erase(0, n);
    return phrase;
}

void renderAndQueue(std::string text)
{
    while (!text.empty()) {
        VectorSink sink;
        ESP8266SAM sam;
        sam.Say(&sink, nextPhrase(text).c_str());
        if (!sink.samples.empty())
            queuePcm(sink.samples.data(), sink.samples.size());
    }
    g_speaking.store(false, std::memory_order_release);
}
} // namespace

void readAloud(const char *text)
{
    if (!text || !text[0])
        return;

    bool expected = false;
    if (!g_speaking.compare_exchange_strong(expected, true))
        return; // previous utterance still rendering

    std::thread(renderAndQueue, std::string(text)).detach();
}

} // namespace portduino_audio

#endif
