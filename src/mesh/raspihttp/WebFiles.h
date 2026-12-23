#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

/// The file browser's operations on the app's data folder. Paths are the page's: absolute, with "/" the data folder.
/// Safe on the web server's own threads: nothing here touches the main loop's state.
class WebFiles
{
  public:
    struct Reply {
        int status;
        std::string json;
    };

    explicit WebFiles(const std::string &root) : root(root) {}

    /// The real path for a page path; "" for one that leaves the folder or names the node's keys, settings or messages.
    std::string resolve(const std::string &path) const;

    Reply list(const std::string &path) const;
    Reply remove(const std::string &path) const;
    Reply makeFolder(const std::string &path) const;
    /// A `to` naming an existing folder receives `from` under its own name.
    Reply move(const std::string &from, const std::string &to) const;

    /// One slice of an upload. Offset 0 replaces the file; a later one must not start past the file's end (409).
    Reply writeSlice(const std::string &path, uint64_t offset, const void *data, size_t length) const;
    /// Whether an upload can be skipped because a file of that size is already there.
    bool hasFileOfSize(const std::string &path, uint64_t size) const;

  private:
    std::string root;
};
