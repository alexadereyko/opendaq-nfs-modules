#include <gtest/gtest.h>
#include <nfs/rpc_server.h>
#include "rpc_client.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <random>

using namespace daq::nfs;
using namespace daq::nfs::test;

static constexpr uint32_t Program = 300'000;

class RpcServerTest : public testing::Test
{
protected:
    void start(RpcProgram program)
    {
        server.addProgram(Program, 3, std::move(program));
        server.start("127.0.0.1", 0);
    }

    RpcServer server{[](const std::string&) {}};
};

TEST_F(RpcServerTest, RoutesCalls)
{
    start([](RpcCall& call) -> std::string {
        if (call.procedure == 9)
            throw UnknownProcedure();
        return XdrWriter().u32(call.arguments.u32() + 1).take();
    });
    RpcClient client(server.port());

    client.sendCall(1, Program, 3, 1, XdrWriter().u32(41).take());
    RpcReply success(client.receive());
    EXPECT_EQ(success.xid, 1u);
    EXPECT_EQ(success.acceptStatus, 0u);
    EXPECT_EQ(success.reader.u32(), 42u);

    client.sendCall(2, Program + 1, 3, 1);
    EXPECT_EQ(RpcReply(client.receive()).acceptStatus, 1u);
    client.sendCall(3, Program, 4, 1);
    EXPECT_EQ(RpcReply(client.receive()).acceptStatus, 2u);
    client.sendCall(4, Program, 3, 9);
    EXPECT_EQ(RpcReply(client.receive()).acceptStatus, 3u);
    client.sendCall(5, Program, 3, 1);  // no arguments
    EXPECT_EQ(RpcReply(client.receive()).acceptStatus, 4u);
}

TEST_F(RpcServerTest, SlowCallDoesNotBlockTheConnection)
{
    std::mutex mutex;
    std::condition_variable changed;
    bool released = false;
    start([&](RpcCall& call) -> std::string {
        std::unique_lock lock(mutex);
        if (call.procedure == 1)
            changed.wait_for(lock, std::chrono::seconds(5), [&] { return released; });
        return {};
    });
    RpcClient client(server.port());
    client.sendCall(1, Program, 3, 1);
    client.sendCall(2, Program, 3, 2);
    EXPECT_EQ(RpcReply(client.receive()).xid, 2u);
    {
        std::scoped_lock lock(mutex);
        released = true;
    }
    changed.notify_all();
    EXPECT_EQ(RpcReply(client.receive()).xid, 1u);
}

TEST_F(RpcServerTest, SurvivesGarbage)
{
    start([](RpcCall&) { return std::string(); });
    std::mt19937 random(1);
    for (int i = 0; i < 300; ++i)
    {
        RpcClient client(server.port());
        std::string garbage(random() % 200, '\0');
        for (auto& byte : garbage)
            byte = static_cast<char>(random());
        if (i % 2)
            client.sendRecord(garbage);
        else
            client.sendRaw(garbage);
    }
    RpcClient client(server.port());
    client.sendRaw(XdrWriter().u32(0xFFFFFFFF).take());  // a record of 2 GB
    EXPECT_EQ(client.receive(), "");

    RpcClient healthy(server.port());
    healthy.sendCall(7, Program, 3, 1);
    EXPECT_EQ(RpcReply(healthy.receive()).xid, 7u);
}

TEST_F(RpcServerTest, StopsWithOpenConnections)
{
    start([](RpcCall&) { return std::string(); });
    RpcClient client(server.port());
    client.sendCall(1, Program, 3, 1);
    client.receive();
    server.stop();
    EXPECT_EQ(client.receive(), "");
}

TEST(RpcServerLifetimeTest, CanBeDestroyedByItsOwnWorker)
{
    auto server = std::make_unique<RpcServer>([](const std::string&) {});
    std::atomic<bool> destroyed{false};
    server->addProgram(Program, 3, [&](RpcCall&) {
        server.reset();
        destroyed = true;
        return std::string();
    });
    server->start("127.0.0.1", 0);
    RpcClient client(server->port());
    client.sendCall(1, Program, 3, 1);
    client.receive();
    for (int i = 0; i < 100 && !destroyed; ++i)
        usleep(10'000);
    EXPECT_TRUE(destroyed);
}
