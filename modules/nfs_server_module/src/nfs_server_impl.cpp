#include <nfs_server_module/component_nodes.h>
#include <nfs_server_module/nfs_server_impl.h>

#include <nfs/mount_program.h>
#include <nfs/nfs_program.h>

#include <coreobjects/property_factory.h>
#include <coreobjects/property_object_factory.h>
#include <opendaq/custom_log.h>
#include <opendaq/component_type_builder_factory.h>
#include <opendaq/server_type_factory.h>
#include <opendaq/transport_option_factory.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

static constexpr const char* TypeId = "OpenDAQNFS";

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
}

NfsServerImpl::~NfsServerImpl()
{
    rpcServer->stop();
    sampleLogs->stop();
}

void NfsServerImpl::onStopServer()
{
    rpcServer->stop();
    sampleLogs->stop();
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

// The one transport, at the default port, as the servers of openDAQ 3.50 list theirs. No openDAQ client connects over it, so
// there is no server capability: the tree is mounted, not added as a device.
ServerTypePtr NfsServerImpl::createType(const ContextPtr& context)
{
    const auto config = createDefaultConfig(context);
    auto transports = Dict<IString, ITransportOption>();
    transports.set("tcp", TransportOptionBuilder("tcp").setPort(config.getPropertyValue("Port")).setDescription("NFS v3 over TCP").build());
    return ServerTypeBuilder()
        .setId(TypeId)
        .setName("openDAQ NFS server")
        .setDescription("Publishes the device tree as a file system over NFS v3")
        .setServerKind(ServerKind::Adapter)
        .setDefaultConfig(config)
        .setAvailableTransportOptions(transports)
        .build()
        .asPtr<IServerType>();
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
