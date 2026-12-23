#pragma once

#include "configuration.h"

#if BASEUI_MAP_ONLINE_TILES && defined(ARCH_PORTDUINO)

#include <condition_variable>
#include <mutex>
#include <stddef.h>
#include <stdint.h>
#include <thread>

// The map fetcher's network and task on a Linux host: libcurl for the ESP32's HTTPClient, a thread for its FreeRTOS task.
namespace NicheGraphics::MapTiles::Fetch
{

/// Whether any network interface besides loopback is up with an address.
bool hostOnline();

/// Fetches url into dst. Returns the length, or 0 on any failure (already logged), a reply larger than cap included.
/// timeoutMs is how long the server may stay silent. Call from one thread only: the connection is kept between calls.
size_t hostDownload(const char *url, uint8_t *dst, size_t cap, uint32_t timeoutMs, const char *userAgent);

/// Calls runOnce() on its own thread, sleeping for the milliseconds it returns or until wake().
class HostWorker
{
  public:
    void wake();

  protected:
    ~HostWorker() = default; // never destroyed: made once, and stopped as the process exits
    /// Call from the final class's constructor.
    void start();
    virtual int32_t runOnce() = 0;

  private:
    void loop();
    static void stopAtExit();

    std::mutex mutex;
    std::condition_variable wakeup;
    bool woken = false;
    std::thread thread;
};

} // namespace NicheGraphics::MapTiles::Fetch

#endif
