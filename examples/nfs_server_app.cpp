// Publishes a device as a file system: nfs_server_app [port] [address] [connection string...]
#include <opendaq/opendaq.h>
#include <csignal>
#include <iostream>

int main(int argc, char** argv)
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);  // before openDAQ starts its threads

    const auto instance = daq::InstanceBuilder()
                              .addModulePath(CORE_MODULES_DIR)
                              .addModulePath(NFS_MODULE_DIR)
                              .addDiscoveryServer("mdns")  // announces the tree as an NFS service, see enableDiscovery
                              .setGlobalLogLevel(daq::LogLevel::Warn)
                              .build();
    for (int i = 3; i < argc; ++i)
        instance.addDevice(argv[i]);
    if (argc <= 3)
        instance.addDevice("daqref://device0");

    auto config = instance.getAvailableServerTypes().get("OpenDAQNFS").createDefaultConfig();
    if (argc > 1)
        config.setPropertyValue("Port", std::stoi(argv[1]));
    if (argc > 2)
        config.setPropertyValue("BindAddress", argv[2]);
    instance.addServer("OpenDAQNFS", config).enableDiscovery();
    std::cout << "ready" << std::endl;

    int signal = 0;
    sigwait(&signals, &signal);
    return 0;
}
