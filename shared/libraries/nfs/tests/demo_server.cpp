#include <nfs/mount_program.h>
#include <nfs/nfs_program.h>
#include "memory_tree.h"

#include <csignal>
#include <cstdlib>
#include <iostream>

using namespace daq::nfs;

int main(int argc, char** argv)
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    const auto log = [](const std::string& message) { std::cerr << message << std::endl; };
    const auto inodes = std::make_shared<InodeTable>();
    MountProgram mount(inodes);
    NfsProgram nfs(test::makeTree(), inodes, std::make_shared<TreeLock>(), log);

    RpcServer server(log);
    server.addProgram(MountProgram::Number, MountProgram::Version, [&](RpcCall& call) { return mount.call(call); });
    server.addProgram(NfsProgram::Number, NfsProgram::Version, [&](RpcCall& call) { return nfs.call(call); });
    server.start("127.0.0.1", static_cast<uint16_t>(argc > 1 ? std::atoi(argv[1]) : 0));
    std::cout << "port " << server.port() << std::endl;

    int signal = 0;
    sigwait(&signals, &signal);
    server.stop();
    return 0;
}
