#pragma once

// The subset of SdFat's SdFs/FsFile the map code uses, over an Arduino filesystem: the SD_MMC card that setupSDCard()
// mounts, or portduino's data folder. SdFat drives cards over SPI only, and neither has a chip select for it to use.

#include "configuration.h"

#if (defined(HAS_SD_MMC) && defined(ARCH_ESP32)) || defined(ARCH_PORTDUINO)

#ifdef ARCH_PORTDUINO
#include "FSCommon.h"
#define MapCardFs FSCom
#else
#include <SD_MMC.h>
#define MapCardFs SD_MMC
#endif
#include <fcntl.h>
#include <string.h>

namespace NicheGraphics::MapTiles
{

class FsFile
{
  public:
    FsFile() = default;
    explicit FsFile(fs::File f) : file(f) {}

    explicit operator bool() { return (bool)file; }
    void close() { file.close(); }
    int read(void *buf, size_t n) { return (int)file.read(static_cast<uint8_t *>(buf), n); }
    size_t write(const void *buf, size_t n) { return file.write(static_cast<const uint8_t *>(buf), n); }
    bool seekSet(uint64_t pos) { return file.seek((uint32_t)pos, fs::SeekSet); }
    uint64_t fileSize() { return file.size(); }
    bool isDir() { return file && file.isDirectory(); }

    // The next entry of `dir`; false at the end.
    bool openNext(FsFile *dir, int)
    {
        file = dir->file.openNextFile();
        return (bool)file;
    }

    // As SdFat's: 0 when the name does not fit. Portduino names an entry by its whole path, so take the last part.
    size_t getName(char *name, size_t size)
    {
        const char *full = file ? file.name() : "";
        const char *slash = strrchr(full, '/');
        const char *last = slash ? slash + 1 : full;
        const size_t len = strlen(last);
        if (len >= size)
            return 0;
        memcpy(name, last, len + 1);
        return len;
    }

  private:
    fs::File file;
};

class SdFs
{
  public:
    FsFile open(const char *path, int oflag)
    {
        if ((oflag & O_ACCMODE) == O_RDONLY)
            return MapCardFs.exists(path) ? FsFile(MapCardFs.open(path, FILE_READ)) : FsFile();
        return FsFile(MapCardFs.open(path, (oflag & O_TRUNC) ? FILE_WRITE : FILE_APPEND));
    }

    bool exists(const char *path) { return MapCardFs.exists(path); }
    bool remove(const char *path) { return MapCardFs.exists(path) && MapCardFs.remove(path); }
    bool rename(const char *from, const char *to) { return MapCardFs.rename(from, to); }

    // With `parents`, each missing folder on the way down is made too.
    bool mkdir(const char *path, bool parents = true)
    {
        if (!parents)
            return MapCardFs.mkdir(path);
        char partial[96];
        const size_t len = strlen(path);
        if (len >= sizeof(partial))
            return false;
        for (size_t i = 1; i <= len; i++) {
            if (path[i] != '/' && path[i] != '\0')
                continue;
            memcpy(partial, path, i);
            partial[i] = '\0';
            if (!MapCardFs.exists(partial) && !MapCardFs.mkdir(partial))
                return false;
        }
        return true;
    }
};

#ifdef ARCH_PORTDUINO
// Always there, so nothing to mount.
inline SdFs *mapSdCard()
{
    static SdFs folder;
    return &folder;
}
#endif

} // namespace NicheGraphics::MapTiles

#endif
