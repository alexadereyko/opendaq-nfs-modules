#pragma once
#include <nfs_server_module/common.h>
#include <opendaq/module_impl.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

class NfsServerModule final : public Module
{
public:
    explicit NfsServerModule(ContextPtr context);

    DictPtr<IString, IServerType> onGetAvailableServerTypes() override;
    ServerPtr onCreateServer(const StringPtr& serverType, const PropertyObjectPtr& serverConfig, const DevicePtr& rootDevice) override;
    Bool onCompleteServerCapability(const ServerCapabilityPtr& source, const ServerCapabilityConfigPtr& target) override;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
