#include <nfs/mount_program.h>

namespace daq::nfs
{

static constexpr size_t MaxPath = 1024;
static constexpr uint32_t NoSuchExport = 2;
static constexpr uint32_t AuthUnix = 1;

MountProgram::MountProgram(std::shared_ptr<InodeTable> inodes)
    : inodes(std::move(inodes))
{
}

std::string MountProgram::call(RpcCall& request)
{
    enum Procedure { Null, Mount, Dump, Unmount, UnmountAll, Export };

    XdrWriter result;
    switch (request.procedure)
    {
        case Null:
        case Unmount:
        case UnmountAll:
            break;
        case Mount:
            if (splitPath(request.arguments.opaque(MaxPath)).empty())
                result.u32(0).opaque(inodes->handleOf(*inodes->byPath("/"))).u32(1).u32(AuthUnix);
            else
                result.u32(NoSuchExport);
            break;
        case Dump:
            result.boolean(false);  // nobody is tracked
            break;
        case Export:
            result.boolean(true).opaque("/").boolean(false).boolean(false);  // "/" for everyone, end of list
            break;
        default:
            throw UnknownProcedure();
    }
    return result.take();
}

}
