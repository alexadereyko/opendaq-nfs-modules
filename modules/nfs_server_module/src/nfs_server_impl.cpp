#include <nfs_server_module/component_nodes.h>
#include <nfs_server_module/nfs_server_impl.h>

#include <nfs/mount_program.h>
#include <nfs/nfs_program.h>

#include <coreobjects/property_factory.h>
#include <coreobjects/property_object_factory.h>
#include <opendaq/custom_log.h>
#include <opendaq/component_type_builder_factory.h>
#include <opendaq/device_info_internal_ptr.h>
#include <opendaq/device_info_factory.h>
#include <opendaq/server_type_factory.h>
#include <opendaq/transport_option_factory.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

static constexpr const char* Prefix = "nfs";  // nfs://host:port/ as in RFC 2224, which libnfs and the Finder take
static constexpr const char* ServiceName = "_nfs._tcp.local.";  // the Bonjour type of NFS, path in the TXT record

static DictPtr<IString, ITransportOption> transportOptions(Int port)
{
    auto options = Dict<IString, ITransportOption>();
    options.set("tcp", TransportOptionBuilder("tcp").setPort(port).setDescription("NFS v3 over TCP").build());
    return options;
}

NfsServerImpl::NfsServerImpl(const DevicePtr& rootDevice, const PropertyObjectPtr& config, const ContextPtr& context)
    : Server(createType(context), config, rootDevice, context)
{
    const auto loggerComponent = context.getLogger().getOrAddComponent("NfsServer");
    const auto log = [loggerComponent](const std::string& message) { LOG_W("{}", message); };

    const auto treeLock = std::make_shared<nfs::TreeLock>();
    sampleLogs = std::make_shared<SampleLogs>(treeLock, log);
    const auto inodes = std::make_shared<nfs::InodeTable>();
    const auto mount = std::make_shared<nfs::MountProgram>(inodes);
    const auto program = std::make_shared<nfs::NfsProgram>(createRootDirectory(rootDevice, sampleLogs), inodes, treeLock, log);

    rpcServer = std::make_unique<nfs::RpcServer>(log);
    rpcServer->addProgram(mount->Number, mount->Version, [mount](nfs::RpcCall& call) { return mount->call(call); });
    rpcServer->addProgram(program->Number, program->Version, [program](nfs::RpcCall& call) { return program->call(call); });

    const std::string address = config.getPropertyValue("BindAddress");
    const Int port = config.getPropertyValue("Port");
    rpcServer->start(address, static_cast<uint16_t>(port));
    LOG_I("The device tree is published over NFS v3 on {}:{}", address, rpcServer->port());
    addServerCapability(rootDevice);
}

NfsServerImpl::~NfsServerImpl()
{
    stopServing();
}

void NfsServerImpl::onStopServer()
{
    stopServing();
}

void NfsServerImpl::stopServing()
{
    rpcServer->stop();
    sampleLogs->stop();
    removeServerCapability();
}

// Like the native server, the server lists itself in the root device's info, so that an openDAQ client connected to the
// device learns where to mount its tree. The protocol is neither configuration nor streaming for openDAQ: Unknown.
void NfsServerImpl::addServerCapability(const DevicePtr& rootDevice)
{
    const Int port = rpcServer->port();
    const auto capability = ServerCapability(TypeId, "openDAQ NFS", ProtocolType::Unknown)
                                .setPrefix(Prefix)
                                .setConnectionType("TCP/IP")
                                .setAvailableTransportOptions(transportOptions(port));
    rootDevice.getInfo().asPtr<IDeviceInfoInternal>(true).addServerCapability(capability);
}

void NfsServerImpl::removeServerCapability()
{
    const DevicePtr rootDevice = rootDeviceRef.assigned() ? rootDeviceRef.getRef() : nullptr;
    if (!rootDevice.assigned() || rootDevice.isRemoved())
        return;
    if (const auto info = rootDevice.getInfo(); info.hasServerCapability(TypeId))
        info.asPtr<IDeviceInfoInternal>(true).removeServerCapability(TypeId);
}

// Announced as a plain NFS service, which dns-sd and avahi-browse list with the name and serial number of the device. mDNS
// gives the addresses of the machine, so a server that listens on the loopback address only is not announced: without a
// service name the discovery server skips it.
PropertyObjectPtr NfsServerImpl::getDiscoveryConfig()
{
    auto discoveryConfig = PropertyObject();
    const std::string address = config.getPropertyValue("BindAddress");
    if (address.rfind("127.", 0) == 0 || address == "::1" || address == "localhost")
        return discoveryConfig;
    discoveryConfig.addProperty(StringProperty("ServiceName", ServiceName));
    discoveryConfig.addProperty(StringProperty("ServiceCap", "NFS"));
    discoveryConfig.addProperty(StringProperty("Path", "/"));
    discoveryConfig.addProperty(IntProperty("Port", static_cast<Int>(rpcServer->port())));
    discoveryConfig.addProperty(StringProperty("ProtocolVersion", "3"));
    return discoveryConfig;
}

PropertyObjectPtr NfsServerImpl::createDefaultConfig(const ContextPtr& context)
{
    auto config = PropertyObject();
    config.addProperty(IntPropertyBuilder("Port", 20490).setMinValue(0).setMaxValue(65535).build());
    config.addProperty(StringProperty("BindAddress", "127.0.0.1"));

    if (context.assigned())
        for (const auto& [name, value] : context.getModuleOptions("OpenDAQNFSServerModule"))
            if (config.hasProperty(name))
                config.setPropertyValue(name, value);
    return config;
}

PropertyObjectPtr NfsServerImpl::completeConfig(const PropertyObjectPtr& config, const ContextPtr& context)
{
    const auto complete = createDefaultConfig(context);
    if (config.assigned())
        for (const auto& property : complete.getAllProperties())
            if (const auto name = property.getName(); config.hasProperty(name))
                complete.setPropertyValue(name, config.getPropertyValue(name));
    return complete;
}

// The one transport, at the default port, as the servers of openDAQ 3.50 list theirs
ServerTypePtr NfsServerImpl::createType(const ContextPtr& context)
{
    const auto config = createDefaultConfig(context);
    return ServerTypeBuilder()
        .setId(TypeId)
        .setName("openDAQ NFS server")
        .setDescription("Publishes the device tree as a file system over NFS v3")
        .setServerKind(ServerKind::Adapter)
        .setDefaultConfig(config)
        .setAvailableTransportOptions(transportOptions(config.getPropertyValue("Port")))
        .build()
        .asPtr<IServerType>();
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
