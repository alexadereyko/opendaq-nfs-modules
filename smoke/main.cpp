// Checks the environment: the core package builds against and works with the simulator.
#include <opendaq/opendaq.h>

#include <iostream>

int main(int argc, char** argv)
{
    const daq::InstancePtr instance = daq::Instance(argc > 1 ? argv[1] : "/opt/opendaq/lib");

    for (const auto& [id, type] : instance.getAvailableServerTypes())
        std::cout << "server type: " << id << "\n";
    for (const auto& module : instance.getModuleManager().getModules())
        std::cout << "module: " << module.getModuleInfo().getName() << "\n";

    const auto device = instance.addDevice("daqref://device0");
    const auto signal = device.getSignalsRecursive()[0];
    std::cout << "signal: " << signal.getGlobalId() << "\n";
    std::cout << "operation mode: " << static_cast<int>(device.getOperationMode()) << "\n";

    // 3.50 starts devices in the Operation mode: setting properties and adding blocks must work in it too
    const auto channel = device.getChannelsRecursive()[0];
    channel.setPropertyValue("Waveform", 1);
    std::cout << "waveform: " << channel.getPropertySelectionValue("Waveform") << "\n";
    std::cout << "function block: " << instance.addFunctionBlock("RefFBModuleStatistics").getGlobalId() << "\n";

    const auto reader = daq::StreamReader<double>(signal);
    double samples[100];
    daq::SizeT count = 100;
    // The first read may return only the descriptor event
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        count = 100;
        reader.read(samples, &count, 1000);
        if (count > 0)
            break;
    }
    std::cout << "samples read: " << count << "\n";
    return count > 0 ? 0 : 1;
}
