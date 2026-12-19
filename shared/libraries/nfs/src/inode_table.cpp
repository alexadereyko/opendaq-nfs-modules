#include <nfs/inode_table.h>
#include <nfs/xdr.h>

#include <cerrno>
#include <random>

namespace daq::nfs
{

static constexpr uint32_t HandleMagic = 0x44415146;  // "DAQF"
static constexpr size_t HandleSize = 20;

static uint64_t randomNumber()
{
    std::random_device random;
    return static_cast<uint64_t>(random()) << 32 | random();
}

InodeTable::InodeTable()
    : generation(randomNumber())
{
}

InodePtr InodeTable::byPath(const std::string& path)
{
    std::scoped_lock lock(mutex);
    auto& inode = inodesByPath[path];
    if (!inode)
    {
        inode = std::shared_ptr<Inode>(new Inode{nextId++, path, {}, {}, {}, 0, 0, {}});
        inodesById[inode->id] = inode;
    }
    return inode;
}

InodePtr InodeTable::byHandle(std::string_view handle)
{
    if (handle.size() == HandleSize)
    {
        XdrReader reader(handle);
        if (reader.u32() == HandleMagic && reader.u64() == generation)
        {
            std::scoped_lock lock(mutex);
            if (const auto found = inodesById.find(reader.u64()); found != inodesById.end())
                return found->second;
        }
    }
    throw FsError(ESTALE, "Unknown file handle");
}

std::string InodeTable::handleOf(const Inode& inode) const
{
    return XdrWriter().u32(HandleMagic).u64(generation).u64(inode.id).take();
}

void InodeTable::forget(const std::string& path)
{
    std::scoped_lock lock(mutex);
    const std::string below = path + "/";
    for (auto it = inodesByPath.begin(); it != inodesByPath.end();)
    {
        if (it->first == path || it->first.compare(0, below.size(), below) == 0)
        {
            inodesById.erase(it->second->id);
            it = inodesByPath.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

}
