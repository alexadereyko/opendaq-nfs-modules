/*
 * The openDAQ component tree as files. The global ID of a component is its path:
 *
 *   <component>/props/<Property>     a value, see PropertyFile
 *   <signal>/data.csv, .xy, .f64     samples, see SampleLogs
 *   <signal>/last, unit, descriptor.json
 *   <signal>/time                    link to the domain signal
 *   <block>/IP/<port>                link to the connected signal: `ln -s` connects, `rm` disconnects
 *   <block>/IP/.ports                all ports, also those that are not connected
 *   <device>/data.csv               all channels of the device in one table, see TableSource
 *   <device>/FB/<TypeId>[_suffix]    `mkdir` adds a function block, `rmdir` removes it
 *   <device>/FB/.available           the types that can be added
 */
#pragma once
#include <nfs/vfs.h>
#include <nfs_server_module/common.h>
#include <nfs_server_module/sample_logs.h>
#include <opendaq/device_ptr.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

// Holds the device weakly: requests fail with ESTALE once it is gone.
nfs::NodePtr createRootDirectory(const DevicePtr& device, std::shared_ptr<SampleLogs> logs);

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
