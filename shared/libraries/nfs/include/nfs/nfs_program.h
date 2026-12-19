/*
 * NFS v3 (RFC 1813) over a tree of vfs nodes.
 */
#pragma once
#include <nfs/inode_table.h>
#include <nfs/rpc_server.h>
#include <nfs/tree_lock.h>
#include <nfs/vfs.h>
#include <atomic>

namespace daq::nfs
{

class NfsProgram
{
public:
    static constexpr uint32_t Number = 100003;
    static constexpr uint32_t Version = 3;

    NfsProgram(NodePtr root, std::shared_ptr<InodeTable> inodes, std::shared_ptr<TreeLock> treeLock, RpcServer::Log log);

    std::string call(RpcCall& request);

private:
    struct File  // a node with its inode, for the time of one call
    {
        InodePtr inode;
        NodePtr node;
    };

    using Procedure = void (NfsProgram::*)(RpcCall&, XdrWriter&);

    enum class Lock
    {
        Use,
        Change,
        Own  // the handler takes the lock itself
    };

    struct ProcedureInfo
    {
        const char* name;
        Procedure handler;
        size_t failureSize;  // bytes after the status in a failed reply: attributes marked as absent
        Lock lock = Lock::Use;
    };

    static const ProcedureInfo* procedureInfo(uint32_t number);

    void getAttributes(RpcCall& call, XdrWriter& reply);
    void setAttributes(RpcCall& call, XdrWriter& reply);
    void lookup(RpcCall& call, XdrWriter& reply);
    void access(RpcCall& call, XdrWriter& reply);
    void readLink(RpcCall& call, XdrWriter& reply);
    void read(RpcCall& call, XdrWriter& reply);
    void write(RpcCall& call, XdrWriter& reply);
    void create(RpcCall& call, XdrWriter& reply);
    void makeDirectory(RpcCall& call, XdrWriter& reply);
    void makeSymlink(RpcCall& call, XdrWriter& reply);
    void remove(RpcCall& call, XdrWriter& reply);
    void removeDirectory(RpcCall& call, XdrWriter& reply);
    void unsupported(RpcCall& call, XdrWriter& reply);
    void readDirectory(RpcCall& call, XdrWriter& reply);
    void readDirectoryPlus(RpcCall& call, XdrWriter& reply);
    void fsStat(RpcCall& call, XdrWriter& reply);
    void fsInfo(RpcCall& call, XdrWriter& reply);
    void pathConf(RpcCall& call, XdrWriter& reply);
    void commit(RpcCall& call, XdrWriter& reply);

    File fileArgument(RpcCall& call);
    std::pair<File, std::string> entryArgument(RpcCall& call);  // a directory and a name in it
    File child(const File& parent, const std::string& name);
    void replyCreated(const RpcCall& call, XdrWriter& reply, const File& parent, const std::string& name);
    void listDirectory(RpcCall& call, XdrWriter& reply, bool plus);

    std::string textOf(Inode& inode, TextFile& file);
    void writeAttributes(const RpcCall& call, XdrWriter& reply, const File& file);
    void writePostAttributes(const RpcCall& call, XdrWriter& reply, const File& file);
    void writeChange(const RpcCall& call, XdrWriter& reply, const File& file);

    const NodePtr root;
    const std::shared_ptr<InodeTable> inodes;
    const std::shared_ptr<TreeLock> treeLock;
    const RpcServer::Log log;
    std::atomic<uint64_t> revision{0};  // of the tree: a change through this server may affect any file
};

}
