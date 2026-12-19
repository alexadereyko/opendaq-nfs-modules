/*
 * File handles. NFS v3 has no open(): a client keeps a handle and may come back with it at any time, while tree nodes live
 * for one call. The table maps a handle to a path and remembers what the client was last told about the file.
 */
#pragma once
#include <nfs/vfs.h>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace daq::nfs
{

struct Inode
{
    const uint64_t id;
    const std::string path;

    std::mutex mutex;  // guards the rest
    std::string content;  // of a text file, or the names in a directory
    std::chrono::steady_clock::time_point readAt{};
    uint64_t revision = 0;  // of the tree when `content` was read
    int64_t changedNs = 0;  // mtime: moves when `content` does, which makes clients drop their cache
    std::string pendingWrite;
};

using InodePtr = std::shared_ptr<Inode>;

class InodeTable
{
public:
    InodeTable();

    InodePtr byPath(const std::string& path);
    InodePtr byHandle(std::string_view handle);  // throws FsError(ESTALE)
    std::string handleOf(const Inode& inode) const;
    void forget(const std::string& path);  // with everything below it

private:
    const uint64_t generation;  // handles do not outlive the server
    std::mutex mutex;
    uint64_t nextId = 1;
    std::unordered_map<std::string, InodePtr> inodesByPath;
    std::unordered_map<uint64_t, InodePtr> inodesById;
};

}
