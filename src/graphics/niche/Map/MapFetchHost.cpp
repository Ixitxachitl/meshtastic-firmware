#include "./MapFetchHost.h"

#if BASEUI_MAP_ONLINE_TILES && defined(ARCH_PORTDUINO)

#include "DebugConfiguration.h"

#include <atomic>
#include <chrono>
#include <curl/curl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>

namespace NicheGraphics::MapTiles::Fetch
{
namespace
{

constexpr long kConnectTimeoutMs = 10000; // DNS and the TLS handshake included
constexpr long kTransferLimitMs = 120000;

std::atomic<bool> stopping{false};
HostWorker *running = nullptr;

struct Sink {
    uint8_t *dst;
    size_t cap, len;
};

// Taking less than offered makes curl fail the transfer, so a reply that does not fit is never used cut short.
size_t receive(char *data, size_t size, size_t count, void *user)
{
    auto *sink = static_cast<Sink *>(user);
    const size_t n = size * count;
    if (n > sink->cap - sink->len)
        return 0;
    memcpy(sink->dst + sink->len, data, n);
    sink->len += n;
    return n;
}

int abortWhenStopping(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return stopping ? 1 : 0;
}

} // namespace

bool hostOnline()
{
    ifaddrs *list = nullptr;
    if (getifaddrs(&list) != 0)
        return false;
    bool online = false;
    for (const ifaddrs *i = list; i && !online; i = i->ifa_next) {
        if (!i->ifa_addr || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_RUNNING))
            continue;
        if (i->ifa_addr->sa_family == AF_INET)
            online = true;
        else if (i->ifa_addr->sa_family == AF_INET6) // a link-local address alone reaches no server
            online = !IN6_IS_ADDR_LINKLOCAL(&reinterpret_cast<const sockaddr_in6 *>(i->ifa_addr)->sin6_addr);
    }
    freeifaddrs(list);
    return online;
}

size_t hostDownload(const char *url, uint8_t *dst, size_t cap, uint32_t timeoutMs, const char *userAgent)
{
    static CURL *const curl = curl_easy_init();
    if (!curl)
        return 0;

    char reason[CURL_ERROR_SIZE] = "";
    Sink sink{dst, cap, 0};
    curl_easy_reset(curl); // options only; open connections stay for the next request to the same server
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, userAgent);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, kConnectTimeoutMs);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, kTransferLimitMs);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, (long)(timeoutMs + 999) / 1000);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abortWhenStopping);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, reason);

    const CURLcode rc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, nullptr);
    if (stopping)
        return 0;
    if (rc != CURLE_OK) {
        LOG_WARN("Map: fetching %s failed: %s", url, reason[0] ? reason : curl_easy_strerror(rc));
        return 0;
    }
    if (status != 200) {
        LOG_WARN("Map: fetch got %ld for %s", status, url);
        return 0;
    }
    return sink.len;
}

void HostWorker::start()
{
    curl_global_init(CURL_GLOBAL_DEFAULT); // before there is a second thread
    running = this;
    thread = std::thread(&HostWorker::loop, this);
    atexit(stopAtExit);
}

void HostWorker::wake()
{
    {
        std::lock_guard<std::mutex> g(mutex);
        woken = true;
    }
    wakeup.notify_one();
}

void HostWorker::loop()
{
    while (!stopping) {
        const int32_t delayMs = runOnce();
        std::unique_lock<std::mutex> lock(mutex);
        wakeup.wait_for(lock, std::chrono::milliseconds(delayMs > 0 ? delayMs : 0), [this] { return woken || stopping; });
        woken = false;
    }
}

// Before the filesystem and log objects this thread uses are destroyed.
void HostWorker::stopAtExit()
{
    stopping = true;
    running->wake();
    if (running->thread.joinable() && running->thread.get_id() != std::this_thread::get_id())
        running->thread.join();
}

} // namespace NicheGraphics::MapTiles::Fetch

#endif
