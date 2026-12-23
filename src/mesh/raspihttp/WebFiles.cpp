#ifdef ARCH_PORTDUINO
#include "WebFiles.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <strings.h>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
constexpr const char *BAD_PATH = "that path is not allowed";

std::string quoted(const std::string &text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), "\\u%04x", c);
            out += escaped;
        } else {
            out += c;
        }
    }
    return out + "\"";
}

WebFiles::Reply ok(const std::string &extra = "")
{
    return {200, "{\"status\":\"ok\"" + extra + "}"};
}

WebFiles::Reply failed(int status, const std::string &why)
{
    return {status, "{\"status\":\"Error\",\"error\":" + quoted(why) + "}"};
}

bool endsWith(const std::string &name, const char *suffix)
{
    const size_t length = strlen(suffix);
    return name.size() >= length && strcasecmp(name.c_str() + name.size() - length, suffix) == 0;
}

/// What the node keeps at the top of the data folder: keys, settings and messages.
bool isPrivate(const std::string &topName)
{
    for (const char *name : {"ssl", "prefs", "backups"})
        if (strcasecmp(topName.c_str(), name) == 0)
            return true;
    return endsWith(topName, ".msgs") || endsWith(topName, ".wpts");
}

/// Appends or overwrites at offset. Returns an errno, 0 when every byte reached the file.
int writeAt(const std::string &file, const char *mode, uint64_t offset, const void *data, size_t length)
{
    errno = 0;
    FILE *f = fopen(file.c_str(), mode);
    if (!f)
        return errno ? errno : EIO;
    const bool written =
        fseeko(f, static_cast<off_t>(offset), SEEK_SET) == 0 && (length == 0 || fwrite(data, 1, length, f) == length);
    int error = written ? 0 : (errno ? errno : EIO);
    if (fclose(f) != 0 && !error)
        error = errno ? errno : EIO; // a full disk may only show up when the buffer is flushed
    return error;
}
} // namespace

std::string WebFiles::resolve(const std::string &path) const
{
    std::string real = root;
    bool top = true;
    size_t at = 0;
    while (at < path.size()) {
        const size_t slash = path.find('/', at);
        const std::string part = path.substr(at, slash == std::string::npos ? slash : slash - at);
        at = slash == std::string::npos ? path.size() : slash + 1;
        if (part.empty())
            continue;
        if (part == "." || part == ".." || part.find('\\') != std::string::npos || part.find('\0') != std::string::npos)
            return "";
        if (top && isPrivate(part))
            return "";
        top = false;
        real += "/" + part;
    }
    return real;
}

WebFiles::Reply WebFiles::list(const std::string &path) const
{
    const std::string dir = resolve(path);
    if (dir.empty())
        return failed(400, BAD_PATH);
    std::error_code error;
    fs::directory_iterator entry(dir, error);
    if (error)
        return failed(404, error.message());

    std::string files;
    const bool top = dir == root;
    while (entry != fs::directory_iterator()) {
        const std::string name = entry->path().filename().string();
        if (!top || !isPrivate(name)) {
            std::error_code ignored;
            const bool isDir = entry->is_directory(ignored);
            const uintmax_t size = entry->is_regular_file(ignored) ? entry->file_size(ignored) : 0;
            files += files.empty() ? "" : ",";
            files += "{\"name\":" + quoted(name) + ",\"size\":" + std::to_string(ignored ? 0 : size) +
                     ",\"dir\":" + (isDir ? "true" : "false") + "}";
        }
        entry.increment(error);
        if (error)
            return failed(500, error.message());
    }

    fs::space_info space = fs::space(dir, error);
    if (error)
        space = {0, 0, 0};
    return ok(",\"data\":{\"path\":" + quoted(path) + ",\"files\":[" + files +
              "],\"filesystem\":{\"free\":" + std::to_string(space.available) + ",\"total\":" + std::to_string(space.capacity) +
              ",\"used\":" + std::to_string(space.capacity - space.available) + "}}");
}

WebFiles::Reply WebFiles::remove(const std::string &path) const
{
    const std::string real = resolve(path);
    if (real.empty())
        return failed(400, BAD_PATH);
    if (real == root)
        return failed(400, "refusing to delete the data folder");
    std::error_code error;
    const uintmax_t removed = fs::remove_all(real, error); // removes a symlink, never what it points at
    if (error)
        return failed(500, error.message());
    if (removed == 0)
        return failed(404, "no such file or folder");
    return ok(",\"removed\":" + std::to_string(removed));
}

WebFiles::Reply WebFiles::makeFolder(const std::string &path) const
{
    const std::string real = resolve(path);
    if (real.empty())
        return failed(400, BAD_PATH);
    std::error_code error;
    if (fs::create_directory(real, error))
        return ok();
    return error ? failed(500, error.message()) : failed(409, "already exists");
}

WebFiles::Reply WebFiles::move(const std::string &from, const std::string &to) const
{
    const std::string source = resolve(from);
    std::string target = resolve(to);
    if (source.empty() || target.empty())
        return failed(400, BAD_PATH);

    std::error_code error;
    if (!fs::exists(fs::symlink_status(source, error)))
        return failed(404, "no such file or folder");
    if (target != source && fs::is_directory(target, error)) {
        // Resolved again: at the top level the name it arrives under may be one of the node's own.
        target = resolve(to + "/" + fs::path(source).filename().string());
        if (target.empty())
            return failed(400, BAD_PATH);
    }
    if (target == source)
        return failed(409, "it is already there");
    if (target.compare(0, source.size() + 1, source + "/") == 0)
        return failed(400, "a folder can't move into itself");
    if (fs::exists(fs::symlink_status(target, error)))
        return failed(409, "something there already has that name");
    fs::rename(source, target, error);
    return error ? failed(500, error.message()) : ok();
}

bool WebFiles::hasFileOfSize(const std::string &path, uint64_t size) const
{
    const std::string real = resolve(path);
    std::error_code error;
    return !real.empty() && fs::is_regular_file(real, error) && fs::file_size(real, error) == size && !error;
}

WebFiles::Reply WebFiles::writeSlice(const std::string &path, uint64_t offset, const void *data, size_t length) const
{
    const std::string real = resolve(path);
    if (real.empty() || real == root || path.back() == '/')
        return failed(400, BAD_PATH);
    std::error_code error;
    if (fs::is_directory(real, error))
        return failed(409, "a folder has that name");

    if (offset > 0) {
        const uint64_t have = fs::is_regular_file(real, error) ? fs::file_size(real, error) : 0;
        if (offset > have)
            return {409, "{\"status\":\"Error\",\"error\":\"offset mismatch\",\"have\":" + std::to_string(have) + "}"};
        if (const int problem = writeAt(real, "r+b", offset, data, length))
            return failed(500, strerror(problem));
    } else {
        fs::create_directories(fs::path(real).parent_path(), error);
        if (error)
            return failed(500, error.message());
        // Written beside the old file and swapped in, so a failed write leaves the old one.
        const std::string partial = real + ".part~";
        int problem = writeAt(partial, "wb", 0, data, length);
        if (!problem && rename(partial.c_str(), real.c_str()) != 0)
            problem = errno;
        if (problem) {
            fs::remove(partial, error);
            return failed(500, strerror(problem));
        }
    }
    return ok(",\"written\":" + std::to_string(length) + ",\"size\":" + std::to_string(offset + length));
}
#endif
