// A device to connect to over the network, set up like the quick start simulator of openDAQ:
// remote_device_app [native port] [ID] [log file]
// The ID is the root's, so the device is called that on the connecting side. Its reference device RefDev0 gives the log of the
// process, so the tree shows the log of a remote machine under Dev/<ID>/Dev/RefDev0/Logs. The quick start makes the reference
// device the root instead, which openDAQ 3.50 no longer allows. The native server listens on all addresses.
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

    const int port = argc > 1 ? std::stoi(argv[1]) : 7420;
    const std::string id = argc > 2 ? argv[2] : "RefDevSimulator";
    const std::string logFile = argc > 3 ? argv[3] : "ref_device_simulator.log";

    auto config = daq::PropertyObject();  // for the reference device
    config.addProperty(daq::BoolProperty("EnableLogging", true));
    config.addProperty(daq::StringProperty("LoggingPath", logFile));

    const auto instance = daq::InstanceBuilder()
                              .addModulePath(CORE_MODULES_DIR)
                              .setDefaultRootDeviceLocalId(id)
                              .setLogger(daq::Logger(logFile, daq::LogLevel::Info))
                              .build();
    instance.getContext().getLogger().flushOnLevel(daq::LogLevel::Info);  // else lines reach the file in blocks, late
    instance.addDevice("daqref://device0", config);

    auto server = instance.getAvailableServerTypes().get("OpenDAQNativeStreaming").createDefaultConfig();
    server.setPropertyValue("NativeStreamingPort", port);
    instance.addServer("OpenDAQNativeStreaming", server);
    std::cout << "ready" << std::endl;

    int signal = 0;
    sigwait(&signals, &signal);
    return 0;
}
