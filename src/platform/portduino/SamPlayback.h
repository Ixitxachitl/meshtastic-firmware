#pragma once
// Native/portduino speech. Unlike the ESP32 I2S path (AudioThread/SamPcm), there is no DMA
// deadline to feed: a background thread renders the text a phrase at a time into SdlAudio's
// queue, rather than porting the ring-buffer/FreeRTOS-task machinery that exists to bound
// memory on boards without PSRAM.
#if defined(USE_SDL_AUDIO) && defined(MESHTASTIC_ENABLE_TTS)
namespace portduino_audio
{
/// Speak `text` with SAM on a background thread; returns immediately. Ignored (not queued)
/// if a previous utterance is still rendering - SAM keeps its synthesis state in file-scope
/// globals, so only one render may run at a time.
void readAloud(const char *text);
} // namespace portduino_audio
#endif
