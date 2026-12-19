#include <nfs_server_module/nfs_server_impl.h>
#include <nfs_server_module/nfs_server_module_impl.h>
#include <nfs_server_module/version.h>

#include <coretypes/version_info_factory.h>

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

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
