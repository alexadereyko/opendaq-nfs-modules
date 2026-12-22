#pragma once
#include <nfs/rpc_server.h>
#include <nfs_server_module/common.h>
#include <nfs_server_module/sample_logs.h>
#include <opendaq/device_ptr.h>
#include <opendaq/server_impl.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

// Publishes the device tree as a file system over NFS v3. There is no authentication: whoever reaches the port can read
// and configure the device, so by default the server listens on the loopback address only.
class NfsServerImpl final : public Server
{
public:
    NfsServerImpl(const DevicePtr& rootDevice, const PropertyObjectPtr& config, const ContextPtr& context);
    ~NfsServerImpl() override;

    static constexpr const char* TypeId = "OpenDAQNFS";  // of the server type and of its server capability

    static ServerTypePtr createType(const ContextPtr& context);
    static PropertyObjectPtr createDefaultConfig(const ContextPtr& context);
    static PropertyObjectPtr completeConfig(const PropertyObjectPtr& config, const ContextPtr& context);

protected:
    void onStopServer() override;
    PropertyObjectPtr getDiscoveryConfig() override;

private:
    void stopServing();
    void addServerCapability(const DevicePtr& rootDevice);
    void removeServerCapability();

    std::shared_ptr<SampleLogs> sampleLogs;
    std::unique_ptr<nfs::RpcServer> rpcServer;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
