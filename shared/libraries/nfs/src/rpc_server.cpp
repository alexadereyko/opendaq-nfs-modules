#include <nfs/rpc_server.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <system_error>

namespace daq::nfs
{

namespace
{
constexpr size_t WorkerCount = 8;
constexpr size_t MaxConnections = 64;
constexpr size_t MaxQueuedCalls = 1024;
constexpr size_t MaxRecord = 1 << 20;  // well above the largest WRITE announced in FSINFO
constexpr size_t MaxAuthBody = 400;    // RFC 5531
constexpr int SendTimeoutSeconds = 5;

constexpr uint32_t MessageCall = 0, MessageReply = 1;
constexpr uint32_t ReplyAccepted = 0, ReplyDenied = 1;
constexpr uint32_t Success = 0, ProgramUnavailable = 1, ProgramMismatch = 2, ProcedureUnavailable = 3, GarbageArguments = 4,
                   SystemError = 5;
constexpr uint32_t AuthUnix = 1;
constexpr uint32_t Nobody = 65534;

#ifdef MSG_NOSIGNAL
constexpr int SendFlags = MSG_NOSIGNAL;
#else
constexpr int SendFlags = 0;  // macOS: SO_NOSIGPIPE is set on the socket instead
#endif

void setTimeout(int socket, int option, int seconds)
{
    const timeval timeout{seconds, 0};
    setsockopt(socket, SOL_SOCKET, option, &timeout, sizeof(timeout));
}

bool receiveExactly(int socket, char* data, size_t length)
{
    while (length > 0)
    {
        const auto received = recv(socket, data, length, 0);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            return false;
        data += received;
        length -= static_cast<size_t>(received);
    }
    return true;
}

// Record marking: a record is a list of fragments, the top bit of the length marks the last one.
std::optional<std::string> receiveRecord(int socket)
{
    std::string record;
    for (;;)
    {
        char header[4];
        if (!receiveExactly(socket, header, sizeof(header)))
            return std::nullopt;
        const uint32_t marker = XdrReader({header, sizeof(header)}).u32();
        const size_t length = marker & 0x7FFFFFFFu;
        if (length > MaxRecord - record.size())
            return std::nullopt;
        const size_t offset = record.size();
        record.resize(offset + length);
        if (!receiveExactly(socket, record.data() + offset, length))
            return std::nullopt;
        if (marker & 0x80000000u)
            return record;
        if (length == 0)
            return std::nullopt;  // endless empty fragments
    }
}

std::string accepted(uint32_t xid, uint32_t status, std::string_view result = {})
{
    XdrWriter reply;
    reply.u32(xid).u32(MessageReply).u32(ReplyAccepted);
    reply.u32(0).u32(0);  // verifier: AUTH_NONE
    return reply.u32(status).raw(result).take();
}

}

struct RpcServer::Connection
{
    explicit Connection(int socket)
        : socket(socket)
    {
    }

    ~Connection()
    {
        close(socket);
    }

    void send(const std::string& payload)
    {
        XdrWriter record;
        record.u32(0x80000000u | static_cast<uint32_t>(payload.size())).raw(payload);
        const std::string bytes = record.take();

        std::scoped_lock lock(sendMutex);
        for (size_t sent = 0; sent < bytes.size();)
        {
            const auto count = ::send(socket, bytes.data() + sent, bytes.size() - sent, SendFlags);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
            {
                // Part of a record may be out, the stream cannot be continued
                shutdown(socket, SHUT_RDWR);
                return;
            }
            sent += static_cast<size_t>(count);
        }
    }

    const int socket;
    std::mutex sendMutex;
};

struct RpcServer::Shared
{
    struct Work
    {
        std::shared_ptr<Connection> connection;
        std::string record;
    };

    std::string dispatch(uint32_t xid, XdrReader& reader);

    Log log;
    std::map<uint32_t, std::map<uint32_t, RpcProgram>> programs;  // by number, then version
    int listener = -1;

    std::mutex mutex;
    std::condition_variable workAdded;
    std::condition_variable workTaken;
    std::condition_variable receiverDone;
    std::deque<Work> queue;
    std::map<Connection*, std::weak_ptr<Connection>> connections;
    size_t receivers = 0;
    std::atomic<bool> stopping{false};
};

std::string RpcServer::Shared::dispatch(uint32_t xid, XdrReader& reader)
{
    if (reader.u32() != 2)  // RPC version
    {
        XdrWriter denied;
        denied.u32(xid).u32(MessageReply).u32(ReplyDenied).u32(0).u32(2).u32(2);
        return denied.take();
    }

    const uint32_t number = reader.u32();
    const uint32_t version = reader.u32();
    const uint32_t procedure = reader.u32();

    const uint32_t flavor = reader.u32();
    XdrReader credentials(reader.opaque(MaxAuthBody));
    reader.u32();  // verifier
    reader.opaque(MaxAuthBody);

    RpcCall call{procedure, Nobody, Nobody, reader};
    if (flavor == AuthUnix)
    {
        credentials.u32();        // stamp
        credentials.opaque(255);  // machine name
        call.uid = credentials.u32();
        call.gid = credentials.u32();
    }

    const auto versions = programs.find(number);
    if (versions == programs.end())
        return accepted(xid, ProgramUnavailable);
    const auto program = versions->second.find(version);
    if (program == versions->second.end())
    {
        XdrWriter range;
        range.u32(versions->second.begin()->first).u32(versions->second.rbegin()->first);
        return accepted(xid, ProgramMismatch, range.take());
    }

    try
    {
        return accepted(xid, Success, program->second(call));
    }
    catch (const UnknownProcedure&)
    {
        return accepted(xid, ProcedureUnavailable);
    }
}

RpcServer::RpcServer(Log log)
    : shared(std::make_shared<Shared>())
{
    shared->log = std::move(log);
}

RpcServer::~RpcServer()
{
    stop();
}

void RpcServer::addProgram(uint32_t number, uint32_t version, RpcProgram program)
{
    shared->programs[number][version] = std::move(program);
}

void RpcServer::start(const std::string& address, uint16_t port)
{
    sockaddr_in endpoint{};
    endpoint.sin_family = AF_INET;
    endpoint.sin_port = htons(port);
    if (inet_pton(AF_INET, address.c_str(), &endpoint.sin_addr) != 1)
        throw std::system_error(EINVAL, std::generic_category(), "Not an IPv4 address: " + address);

    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0)
        throw std::system_error(errno, std::generic_category(), "Cannot create a socket");

    const int enable = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable));
    socklen_t length = sizeof(endpoint);
    if (bind(listener, reinterpret_cast<sockaddr*>(&endpoint), length) != 0 || listen(listener, 128) != 0 ||
        getsockname(listener, reinterpret_cast<sockaddr*>(&endpoint), &length) != 0)
    {
        const int error = errno;
        close(listener);
        throw std::system_error(error, std::generic_category(), "Cannot listen on " + address + ":" + std::to_string(port));
    }

    boundPort = ntohs(endpoint.sin_port);
    shared->listener = listener;
    threads.emplace_back(acceptLoop, shared);
    for (size_t i = 0; i < WorkerCount; ++i)
        threads.emplace_back(workLoop, shared);
}

// A call may release the last reference to whatever owns this server, so stop() can run on a worker. That worker is
// detached instead of joined; it touches nothing but `shared` afterwards.
void RpcServer::stop()
{
    if (threads.empty())
        return;

    {
        std::scoped_lock lock(shared->mutex);
        shared->stopping = true;
        for (const auto& [_, weak] : shared->connections)
            if (const auto connection = weak.lock())
                shutdown(connection->socket, SHUT_RDWR);
    }
    shared->workAdded.notify_all();
    shared->workTaken.notify_all();

    for (auto& thread : threads)
    {
        if (thread.get_id() == std::this_thread::get_id())
            thread.detach();
        else
            thread.join();
    }
    threads.clear();

    std::unique_lock lock(shared->mutex);
    shared->receiverDone.wait(lock, [this] { return shared->receivers == 0; });
    shared->queue.clear();
}

uint16_t RpcServer::port() const
{
    return boundPort;
}

void RpcServer::acceptLoop(const std::shared_ptr<Shared>& shared)
{
    // Closing a listener does not wake accept() on every system, so the loop looks at `stopping` ten times a second
    const timeval pollInterval{0, 100'000};
    while (!shared->stopping)
    {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(shared->listener, &ready);
        timeval timeout = pollInterval;
        if (select(shared->listener + 1, &ready, nullptr, nullptr, &timeout) <= 0)
            continue;

        const int socket = accept(shared->listener, nullptr, nullptr);
        if (socket < 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));  // e.g. out of descriptors
            continue;
        }

        const int enable = 1;
        setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &enable, sizeof(enable));
#ifdef SO_NOSIGPIPE
        setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enable, sizeof(enable));
#endif
        setTimeout(socket, SO_SNDTIMEO, SendTimeoutSeconds);
        auto connection = std::make_shared<Connection>(socket);

        std::scoped_lock lock(shared->mutex);
        if (shared->stopping)
            break;
        if (shared->receivers >= MaxConnections)
        {
            shared->log("Too many connections, one is refused");
            continue;
        }
        shared->connections[connection.get()] = connection;
        ++shared->receivers;
        std::thread(receiveLoop, shared, std::move(connection)).detach();  // stop() waits for `receivers`
    }
    close(shared->listener);
}

void RpcServer::receiveLoop(const std::shared_ptr<Shared>& shared, const std::shared_ptr<Connection>& connection)
{
    while (auto record = receiveRecord(connection->socket))
    {
        std::unique_lock lock(shared->mutex);
        shared->workTaken.wait(lock, [&] { return shared->stopping || shared->queue.size() < MaxQueuedCalls; });
        if (shared->stopping)
            break;
        shared->queue.push_back({connection, std::move(*record)});
        shared->workAdded.notify_one();
    }

    shutdown(connection->socket, SHUT_RDWR);
    std::scoped_lock lock(shared->mutex);
    shared->connections.erase(connection.get());
    --shared->receivers;
    shared->receiverDone.notify_all();
}

void RpcServer::workLoop(const std::shared_ptr<Shared>& shared)
{
    for (;;)
    {
        Shared::Work work;
        {
            std::unique_lock lock(shared->mutex);
            shared->workAdded.wait(lock, [&] { return shared->stopping || !shared->queue.empty(); });
            if (shared->stopping)
                return;
            work = std::move(shared->queue.front());
            shared->queue.pop_front();
        }
        shared->workTaken.notify_one();

        uint32_t xid = 0;
        try
        {
            XdrReader reader(work.record);
            xid = reader.u32();
            if (reader.u32() == MessageCall)
                work.connection->send(shared->dispatch(xid, reader));
        }
        catch (const XdrError&)
        {
            work.connection->send(accepted(xid, GarbageArguments));
        }
        catch (const std::exception& e)
        {
            shared->log(std::string("A call failed: ") + e.what());
            work.connection->send(accepted(xid, SystemError));
        }
    }
}

}
