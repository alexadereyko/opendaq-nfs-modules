#include <gtest/gtest.h>
#include <nfs_server_module/component_nodes.h>
#include <nfs_server_module/signal_source.h>
#include <nfs_server_module/text_format.h>
#include <opendaq/opendaq.h>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <fstream>
#include <thread>

using namespace daq;
using namespace daq::modules::nfs_server_module;

static InstancePtr createInstance()
{
    return InstanceBuilder().addModulePath(CORE_MODULES_DIR).addModulePath(NFS_MODULE_DIR).setGlobalLogLevel(LogLevel::Error).build();
}

static PropertyObjectPtr anyPort(const InstancePtr& instance)
{
    auto config = instance.getAvailableServerTypes().get("OpenDAQNFS").createDefaultConfig();
    config.setPropertyValue("Port", 0);
    return config;
}

TEST(NfsServerModuleTest, ServerTypeIsAvailable)
{
    const auto instance = createInstance();
    ASSERT_TRUE(instance.getAvailableServerTypes().hasKey("OpenDAQNFS"));
    const auto config = instance.getAvailableServerTypes().get("OpenDAQNFS").createDefaultConfig();
    EXPECT_EQ(config.getPropertyValue("Port"), 20490);
    EXPECT_EQ(config.getPropertyValue("BindAddress"), "127.0.0.1");
}

TEST(NfsServerModuleTest, ServerTypeTransportOptions)
{
    const auto instance = createInstance();
    const auto options = instance.getAvailableServerTypes().get("OpenDAQNFS").getAvailableTransportOptions();
    ASSERT_EQ(options.getKeyList(), List<IString>("tcp"));
    EXPECT_EQ(options.get("tcp").getPort(), 20490);
    EXPECT_EQ(options.get("tcp").getSecurityMode(), SecurityMode::None);
}

TEST(NfsServerModuleTest, ServerIsAddedAndRemoved)
{
    const auto instance = createInstance();
    const auto server = instance.addServer("OpenDAQNFS", anyPort(instance));
    EXPECT_EQ(instance.getServers().getCount(), 1u);
    instance.removeServer(server);
    EXPECT_EQ(instance.getServers().getCount(), 0u);
    instance.addServer("OpenDAQNFS", anyPort(instance));  // destroyed with the instance
}

TEST(NfsServerModuleTest, BusyPortIsAnError)
{
    const auto instance = createInstance();
    auto config = anyPort(instance);
    config.setPropertyValue("BindAddress", "203.0.113.1");  // not an address of this machine
    EXPECT_ANY_THROW(instance.addServer("OpenDAQNFS", config));
}

TEST(NfsServerModuleTest, WorksNextToTheOtherServers)
{
    const auto instance = createInstance();
    instance.addDevice("daqref://device0");
    for (const auto* const type : {"OpenDAQNativeStreaming", "OpenDAQOPCUA", "OpenDAQLTStreaming"})
        EXPECT_NO_THROW(instance.addServer(type, nullptr)) << type;
    EXPECT_NO_THROW(instance.addServer("OpenDAQNFS", anyPort(instance)));
}

// An openDAQ client connected to the device over native learns from the device info where its tree is mounted
TEST(NfsServerModuleTest, ListsItselfInTheDeviceInfo)
{
    const auto device = createInstance();
    auto native = device.getAvailableServerTypes().get("OpenDAQNativeStreaming").createDefaultConfig();
    native.setPropertyValue("NativeStreamingPort", 7431);
    device.addServer("OpenDAQNativeStreaming", native);
    const auto server = device.addServer("OpenDAQNFS", anyPort(device));

    const auto local = device.getInfo().getServerCapability("OpenDAQNFS");
    const Int port = local.getAvailableTransportOptions().get("tcp").getPort();
    EXPECT_GT(port, 0);  // the port the server got, not the 0 it was asked for
    EXPECT_EQ(local.getPrefix(), "nfs");
    EXPECT_EQ(local.getProtocolType(), ProtocolType::Unknown);

    {
        const auto client = createInstance();
        const auto remote = client.addDevice("daq.nd://127.0.0.1:7431");
        ASSERT_TRUE(remote.getInfo().hasServerCapability("OpenDAQNFS"));
        const auto seen = remote.getInfo().getServerCapability("OpenDAQNFS");
        EXPECT_EQ(seen.getAvailableTransportOptions().get("tcp").getPort(), port);
        EXPECT_EQ(seen.getConnectionString(), "nfs://127.0.0.1:" + std::to_string(port) + "/");  // completed by this module
    }

    device.removeServer(server);
    EXPECT_FALSE(device.getInfo().hasServerCapability("OpenDAQNFS"));
}

TEST(TextFormatTest, Time)
{
    std::string text;
    appendTime(text, 1'766'134'934'291'555'840);
    EXPECT_EQ(text, "2025-12-19T09:02:14.291555840");
    text.clear();
    appendTime(text, -1);
    EXPECT_EQ(text, "1969-12-31T23:59:59.999999999");
}

TEST(TextFormatTest, Values)
{
    EXPECT_EQ(toText(Floating(0.1)), "0.1");
    EXPECT_EQ(toText(Floating(NAN)), "nan");
    EXPECT_EQ(toText(Integer(-5)), "-5");
    EXPECT_EQ(toText(Boolean(true)), "true");
    EXPECT_EQ(toText(nullptr), "");
}

class SignalSourceTest : public testing::Test
{
protected:
    void SetUp() override
    {
        time.setDescriptor(DataDescriptorBuilder()
                               .setSampleType(SampleType::Int64)
                               .setTickResolution(Ratio(1, 1000))
                               .setOrigin("2026-01-01T00:00:00Z")
                               .setUnit(Unit("s", -1, "seconds", "time"))
                               .setRule(LinearDataRule(10, 0))
                               .build());
        signal.setDomainSignal(time);
    }

    void send(const DataDescriptorPtr& descriptor, SizeT count, const std::vector<int32_t>& values, Int offset)
    {
        const auto packet = DataPacketWithDomain(DataPacket(time.getDescriptor(), count, offset), descriptor, count);
        std::copy(values.begin(), values.end(), static_cast<int32_t*>(packet.getRawData()));
        signal.sendPacket(packet);
    }

    const ContextPtr context = NullContext();
    const SignalConfigPtr time = Signal(context, nullptr, "time");
    const SignalConfigPtr signal = Signal(context, nullptr, "value");
};

TEST_F(SignalSourceTest, ScalesAndFollowsDescriptorChanges)
{
    const auto scaled = DataDescriptorBuilder()
                            .setSampleType(SampleType::Float64)
                            .setPostScaling(LinearScaling(0.5, 1, SampleType::Int32, ScaledSampleType::Float64))
                            .build();
    const auto pairs = DataDescriptorBuilder()
                           .setSampleType(SampleType::Int32)
                           .setDimensions(List<IDimension>(Dimension(LinearDimensionRule(1, 0, 2))))
                           .build();
    signal.setDescriptor(scaled);
    SignalSource source(signal);

    send(scaled, 2, {1, 2}, 100);
    signal.setDescriptor(pairs);
    send(pairs, 1, {7, 8}, 120);

    std::string text;
    source.readInto(text);
    EXPECT_EQ(text, "2026-01-01T00:00:00.100000000,1.5\n2026-01-01T00:00:00.110000000,2\n2026-01-01T00:00:00.120000000,7,8\n");
}

class TreeTest : public testing::Test
{
protected:
    void SetUp() override
    {
        instance = createInstance();
        instance.addDevice("daqref://device0");
        root = createRootDirectory(instance.getRootDevice(), logs);
    }

    void TearDown() override
    {
        logs->stop();
    }

    template <typename T>
    std::shared_ptr<T> at(const std::string& path)
    {
        return std::dynamic_pointer_cast<T>(nfs::resolve(root, path));
    }

    static int errorOf(const std::function<void()>& action)
    {
        try
        {
            action();
        }
        catch (const nfs::FsError& e)
        {
            return e.code;
        }
        return 0;
    }

    const std::string channel = "/Dev/RefDev0/IO/AI/RefCh0/";
    std::shared_ptr<SampleLogs> logs = std::make_shared<SampleLogs>(std::make_shared<nfs::TreeLock>(), [](const std::string&) {});
    InstancePtr instance;
    nfs::NodePtr root;
};

TEST_F(TreeTest, EveryListedNodeIsFoundByItsPath)
{
    size_t count = 0;
    const std::function<void(const std::string&, const nfs::NodePtr&)> visit = [&](const std::string& path, const nfs::NodePtr& node) {
        ++count;
        EXPECT_NO_THROW(nfs::resolve(root, path)) << path;
        if (const auto text = std::dynamic_pointer_cast<nfs::TextFile>(node))
            EXPECT_NO_THROW(text->content()) << path;
        if (const auto directory = std::dynamic_pointer_cast<nfs::Directory>(node))
            for (const auto& child : directory->children())
                visit(path + "/" + child->name, child);
    };
    visit("", root);
    EXPECT_GT(count, 50u);  // the walk did go into the device
}

TEST_F(TreeTest, WritesProperties)
{
    at<nfs::TextFile>(channel + "props/Waveform")->write("Rect\n");
    EXPECT_EQ(at<nfs::TextFile>(channel + "props/Waveform")->content(), "Rect\n");
    at<nfs::TextFile>(channel + "props/Waveform")->write("0");
    EXPECT_EQ(at<nfs::TextFile>(channel + "props/Waveform")->content(), "Sine\n");

    EXPECT_EQ(errorOf([&] { at<nfs::TextFile>(channel + "props/Waveform")->write("Nonsense"); }), EINVAL);
    EXPECT_EQ(errorOf([&] { at<nfs::TextFile>(channel + "props/Amplitude")->write("1.5x"); }), EINVAL);

    at<nfs::TextFile>(channel + "props/Amplitude")->write("1e9");  // the core limits the value instead of refusing it
    EXPECT_EQ(at<nfs::TextFile>(channel + "props/Amplitude")->content(), "10\n");
    EXPECT_FALSE(at<nfs::TextFile>(channel + "props/TestReadOnly")->isWritable());
}

TEST_F(TreeTest, ShowsAndWritesAttributes)
{
    EXPECT_EQ(at<nfs::TextFile>(channel + "Name")->content(), "RefCh0\n");
    at<nfs::TextFile>(channel + "Name")->write("Left\n");
    EXPECT_EQ(at<nfs::TextFile>(channel + "Name")->content(), "Left\n");
    EXPECT_NO_THROW(at<nfs::Directory>(channel));  // the path is made of IDs, not of names

    at<nfs::TextFile>(channel + "Active")->write("false");
    EXPECT_FALSE(instance.getChannelsRecursive()[0].getActive());
    EXPECT_EQ(errorOf([&] { at<nfs::TextFile>(channel + "Active")->write("maybe"); }), EINVAL);

    EXPECT_NE(at<nfs::TextFile>(channel + "Sig/AI0/Descriptor")->content().find("\"symbol\": \"V\""), std::string::npos);
    EXPECT_EQ(at<nfs::TextFile>(channel + "Status")->content(), "ComponentStatus: Ok\n");
    EXPECT_EQ(errorOf([&] { at<nfs::TextFile>("/IO/Name"); }), ENOENT);  // a plain folder
}

TEST_F(TreeTest, BuildsAProcessingGraph)
{
    at<nfs::Directory>("/FB")->makeDirectory("RefFBModuleStatistics_1a");
    at<nfs::Directory>("/FB/RefFBModuleStatistics_1a")->makeLink("FunctionBlockType", "RefFBModuleStatistics");
    const std::string portId = instance.getFunctionBlocks()[0].getInputPorts()[0].getLocalId();
    const auto port = at<nfs::Directory>("/FB/RefFBModuleStatistics_1a/IP/" + portId);

    for (const std::string& target : {std::string("/mnt/some where") + channel + "Sig/AI0", "../../../.." + channel + "Sig/AI0"})
    {
        port->makeLink("Signal", target);
        const auto link = std::dynamic_pointer_cast<nfs::Link>(port->find("Signal"));
        ASSERT_TRUE(link);
        EXPECT_EQ(link->target, "../../../.." + channel + "Sig/AI0");
        port->removeLink("Signal");
        EXPECT_FALSE(port->find("Signal"));
    }
    EXPECT_EQ(errorOf([&] { port->makeLink("Signal", "/etc/passwd"); }), EINVAL);
    EXPECT_EQ(errorOf([&] { port->makeLink("Signal", ""); }), EINVAL);
    EXPECT_EQ(errorOf([&] { port->makeLink("Other", channel + "Sig/AI0"); }), EINVAL);
    EXPECT_EQ(errorOf([&] { port->removeLink("Name"); }), EACCES);

    at<nfs::Directory>("/FB")->removeDirectory("RefFBModuleStatistics_1a");
    EXPECT_TRUE(instance.getFunctionBlocks().empty());
}

TEST_F(TreeTest, AddsComponentsFromDrafts)
{
    const auto blocks = at<nfs::Directory>("/FB");
    blocks->makeDirectory("stats");
    EXPECT_TRUE(at<nfs::Directory>("/FB/stats")->children().empty());
    EXPECT_TRUE(instance.getFunctionBlocks().empty());

    const auto draft = at<nfs::Directory>("/FB/stats");
    EXPECT_EQ(errorOf([&] { draft->makeLink("Type", "RefFBModuleStatistics"); }), EINVAL);
    EXPECT_EQ(errorOf([&] { draft->makeLink("FunctionBlockType", "Nonsense"); }), EINVAL);
    draft->makeLink("FunctionBlockType", "../../AvailableFunctionBlockTypes/RefFBModuleStatistics");
    ASSERT_EQ(instance.getFunctionBlocks().getCount(), 1u);
    EXPECT_EQ(instance.getFunctionBlocks()[0].getLocalId(), "stats");
    const auto type = std::dynamic_pointer_cast<nfs::Link>(draft->find("FunctionBlockType"));  // the node the request had
    ASSERT_TRUE(type);
    EXPECT_EQ(type->target, "RefFBModuleStatistics");

    blocks->makeDirectory("gone");
    blocks->removeDirectory("gone");
    EXPECT_FALSE(blocks->find("gone"));
    blocks->removeDirectory("stats");
    EXPECT_TRUE(instance.getFunctionBlocks().empty());

    const auto devices = at<nfs::Directory>("/Dev");
    devices->makeDirectory("sim");
    at<nfs::Directory>("/Dev/sim")->makeLink("ConnectionString", "daqref://device1");
    const auto link = std::dynamic_pointer_cast<nfs::Link>(at<nfs::Directory>("/Dev/sim")->find("ConnectionString"));
    ASSERT_TRUE(link);
    EXPECT_EQ(link->target, "daqref://device1");
    EXPECT_FALSE(at<nfs::Directory>("/")->find("ConnectionString"));
    devices->removeDirectory("sim");
    EXPECT_EQ(instance.getDevices().getCount(), 1u);
}

TEST_F(TreeTest, ShowsTheLogsOfADevice)
{
    EXPECT_TRUE(at<nfs::Directory>("/Dev/RefDev0/Logs")->children().empty());
    EXPECT_FALSE(at<nfs::Directory>("/")->find("Logs") == nullptr);  // the root is a device too

    // The reference device only gives a file that someone else writes, the log of the instance for example
    const std::string path = testing::TempDir() + "nfs_device.log";
    std::ofstream(path, std::ios::binary) << "first line\nsecond line\n";
    auto config = instance.getAvailableDeviceTypes().get("daqref").createDefaultConfig();
    config.setPropertyValue("LocalId", "logging");
    config.setPropertyValue("EnableLogging", true);
    config.setPropertyValue("LoggingPath", path);
    instance.addDevice("daqref://device1", config);

    const auto logs = at<nfs::Directory>("/Dev/logging/Logs")->children();
    ASSERT_EQ(logs.size(), 1u);
    EXPECT_EQ(logs[0]->name, "nfs_device.log");
    EXPECT_EQ(std::dynamic_pointer_cast<nfs::TextFile>(logs[0])->content(), "first line\nsecond line\n");
}

TEST_F(TreeTest, RequestsFailOnceTheDeviceIsGone)
{
    instance.release();
    EXPECT_EQ(errorOf([&] { at<nfs::Directory>("/Dev"); }), ESTALE);
}

TEST_F(TreeTest, ARecreatedBlockStartsANewLog)
{
    const std::string block = "RefFBModuleStatistics";
    const auto openSamples = [&] {
        at<nfs::Directory>("/FB")->makeDirectory(block);
        at<nfs::Directory>("/FB/" + block)->makeLink("FunctionBlockType", block);
        const std::string port = instance.getFunctionBlocks()[0].getInputPorts()[0].getLocalId();
        at<nfs::Directory>("/FB/" + block + "/IP/" + port)->makeLink("Signal", channel + "Sig/AI0");
        const std::string signal = instance.getFunctionBlocks()[0].getSignals()[0].getLocalId();
        std::shared_ptr<nfs::GrowingFile> file;
        for (int i = 0; i < 100 && !file; ++i)  // the file appears with the descriptor
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if (const auto node = at<nfs::Directory>("/FB/" + block + "/Sig/" + signal)->find("data.csv"))
                file = std::dynamic_pointer_cast<nfs::GrowingFile>(node);
        }
        return file;
    };

    const auto first = openSamples();
    ASSERT_TRUE(first);
    first->open();
    for (int i = 0; i < 100 && first->state().size == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_GT(first->state().size, 0u);

    at<nfs::Directory>("/FB")->removeDirectory(block);
    const auto second = openSamples();
    ASSERT_TRUE(second);
    EXPECT_EQ(second->state().size, 0u);
}

TEST_F(TreeTest, FollowsTheNumberOfChannels)
{
    at<nfs::TextFile>("/Dev/RefDev0/props/NumberOfChannels")->write("3");
    EXPECT_NO_THROW(at<nfs::Directory>("/Dev/RefDev0/IO/AI/RefCh2"));
    at<nfs::TextFile>("/Dev/RefDev0/props/NumberOfChannels")->write("1");
    EXPECT_EQ(errorOf([&] { at<nfs::Directory>("/Dev/RefDev0/IO/AI/RefCh2"); }), ENOENT);
}

// The application owns the devices and does not know about the requests in progress
TEST_F(TreeTest, SurvivesDevicesRemovedWhileTheyAreRead)
{
    std::atomic<bool> done = false;
    std::atomic<size_t> reads = 0;
    const auto readAll = [&] {
        while (!done)
        {
            for (const std::string path : {"Sig/AI0/data.csv", "Sig/AI0/LastValue", "Sig/AI0/Descriptor", "props/Waveform"})
            {
                try
                {
                    const auto node = nfs::resolve(root, channel + path);
                    if (const auto samples = std::dynamic_pointer_cast<nfs::GrowingFile>(node))
                    {
                        samples->open();
                        samples->read(0, 4096);
                    }
                    else if (const auto text = std::dynamic_pointer_cast<nfs::TextFile>(node))
                        text->content();
                    ++reads;
                }
                catch (const std::exception&)
                {
                    // The component is gone
                }
            }
        }
    };

    std::vector<std::thread> clients;
    for (int i = 0; i < 4; ++i)
        clients.emplace_back(readAll);
    for (int i = 0; i < 20; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        instance.removeDevice(instance.getDevices()[0]);
        instance.addDevice("daqref://device0");
    }
    done = true;
    for (auto& client : clients)
        client.join();
    EXPECT_GT(reads, 100u);
}
