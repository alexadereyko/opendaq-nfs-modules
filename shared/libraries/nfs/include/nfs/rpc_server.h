/*
 * ONC RPC (RFC 5531) over TCP. Calls are routed by the program number, so MOUNT and NFS share one port and no rpcbind is
 * needed. A client pipelines calls on one connection; they are handled by a pool and answered in any order, which RPC
 * allows, so a slow call does not hold up the others.
 */
#pragma once
#include <nfs/xdr.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace daq::nfs
{

struct RpcCall
{
    uint32_t procedure;
    uint32_t uid;  // of the calling user, as the client claims
    uint32_t gid;
    XdrReader& arguments;
};

// Returns the encoded result, or throws XdrError for malformed arguments and UnknownProcedure.
using RpcProgram = std::function<std::string(RpcCall&)>;

class UnknownProcedure : public std::exception
{
};

class RpcServer
{
public:
    using Log = std::function<void(const std::string&)>;

    explicit RpcServer(Log log);
    ~RpcServer();

    void addProgram(uint32_t number, uint32_t version, RpcProgram program);  // before start()

    // Port 0 picks a free one. Throws std::system_error if the address cannot be bound.
    void start(const std::string& address, uint16_t port);
    void stop();
    uint16_t port() const;

private:
    struct Connection;
    struct Shared;

    static void acceptLoop(const std::shared_ptr<Shared>& shared);
    static void receiveLoop(const std::shared_ptr<Shared>& shared, const std::shared_ptr<Connection>& connection);
    static void workLoop(const std::shared_ptr<Shared>& shared);

    std::shared_ptr<Shared> shared;  // owned by the threads too, see stop()
    std::vector<std::thread> threads;
    uint16_t boundPort = 0;
};

}
