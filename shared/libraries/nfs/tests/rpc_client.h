#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <nfs/xdr.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdexcept>
#include <string>

namespace daq::nfs::test
{

class RpcClient
{
public:
    explicit RpcClient(uint16_t port)
        : socket(::socket(AF_INET, SOCK_STREAM, 0))
    {
        sockaddr_in endpoint{};
        endpoint.sin_family = AF_INET;
        endpoint.sin_port = htons(port);
        endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (connect(socket, reinterpret_cast<sockaddr*>(&endpoint), sizeof(endpoint)) != 0)
            throw std::runtime_error("connect");
        const timeval timeout{10, 0};
        setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    }

    ~RpcClient()
    {
        close(socket);
    }

    void sendRaw(const std::string& bytes)
    {
        (void) !::send(socket, bytes.data(), bytes.size(), MSG_NOSIGNAL);
    }

    void sendRecord(const std::string& payload)
    {
        sendRaw(XdrWriter().u32(0x80000000u | static_cast<uint32_t>(payload.size())).raw(payload).take());
    }

    void sendCall(uint32_t xid, uint32_t program, uint32_t version, uint32_t procedure, const std::string& arguments = {})
    {
        XdrWriter call;
        call.u32(xid).u32(0).u32(2).u32(program).u32(version).u32(procedure);
        call.u32(0).u32(0).u32(0).u32(0);  // AUTH_NONE twice
        sendRecord(call.raw(arguments).take());
    }

    // Empty when the server closed the connection
    std::string receive()
    {
        std::string header = receiveExactly(4);
        return header.empty() ? "" : receiveExactly(XdrReader(header).u32() & 0x7FFFFFFF);
    }

private:
    std::string receiveExactly(size_t length)
    {
        std::string data(length, '\0');
        for (size_t done = 0; done < length;)
        {
            const auto count = recv(socket, data.data() + done, length - done, 0);
            if (count <= 0)
                return {};
            done += static_cast<size_t>(count);
        }
        return data;
    }

    const int socket;
};

struct RpcReply
{
    explicit RpcReply(std::string bytes)
        : bytes(std::move(bytes))
        , reader(this->bytes)
        , xid(reader.u32())
    {
        reader.fixed(16);  // reply, accepted, verifier
        acceptStatus = reader.u32();
    }
    RpcReply(const RpcReply&) = delete;

    const std::string bytes;
    XdrReader reader;
    uint32_t xid;
    uint32_t acceptStatus = 0;
};

}
