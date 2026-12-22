#include <nfs_server_module/nfs_server_impl.h>
#include <nfs_server_module/nfs_server_module_impl.h>
#include <nfs_server_module/version.h>

#include <coretypes/version_info_factory.h>
#include <opendaq/address_info_factory.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

NfsServerModule::NfsServerModule(ContextPtr context)
    : Module("OpenDAQNFSServerModule",
             daq::VersionInfo(NFS_SERVER_MODULE_MAJOR_VERSION, NFS_SERVER_MODULE_MINOR_VERSION, NFS_SERVER_MODULE_PATCH_VERSION),
             std::move(context),
             "OpenDAQNFSServerModule")
{
}

DictPtr<IString, IServerType> NfsServerModule::onGetAvailableServerTypes()
{
    const auto type = NfsServerImpl::createType(context);
    return Dict<IString, IServerType>({{type.getId(), type}});
}

ServerPtr NfsServerModule::onCreateServer(const StringPtr& /*serverType*/,
                                          const PropertyObjectPtr& serverConfig,
                                          const DevicePtr& rootDevice)
{
    return createWithImplementation<IServer, NfsServerImpl>(rootDevice, NfsServerImpl::completeConfig(serverConfig, context), context);
}

// On the client side: the device lists the NFS server with its port only, as it doesn't know under which address the client
// reaches it. The address is the one the client connected over, as the native client module does for its own capabilities.
Bool NfsServerModule::onCompleteServerCapability(const ServerCapabilityPtr& source, const ServerCapabilityConfigPtr& target)
{
    if (target.getProtocolId() != NfsServerImpl::TypeId || source.getConnectionType() != "TCP/IP")
        return false;
    const auto addresses = source.getAddressInfo();
    if (!addresses.assigned())
        return false;

    const Int port = target.getPort();
    for (const auto& address : addresses)
    {
        const std::string host = address.getAddress();
        const auto url = "nfs://" + (address.getType() == "IPv6" ? "[" + host + "]" : host) + ":" + std::to_string(port) + "/";
        target.addAddressInfo(AddressInfoBuilder()
                                  .setAddress(host)
                                  .setType(address.getType())
                                  .setReachabilityStatus(address.getReachabilityStatus())
                                  .setConnectionString(url)
                                  .build())
            .setConnectionString(url)
            .addAddress(host);
    }
    return true;
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
