/*
 * MOUNT v3 (RFC 1813, appendix I): hands out the root's file handle. The only export is "/".
 */
#pragma once
#include <nfs/inode_table.h>
#include <nfs/rpc_server.h>

namespace daq::nfs
{

class MountProgram
{
public:
    static constexpr uint32_t Number = 100005;
    static constexpr uint32_t Version = 3;

    explicit MountProgram(std::shared_ptr<InodeTable> inodes);

    std::string call(RpcCall& request);

private:
    std::shared_ptr<InodeTable> inodes;
};

}
