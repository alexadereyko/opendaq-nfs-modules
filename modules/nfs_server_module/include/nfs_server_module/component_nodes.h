/*
 * The openDAQ component tree as files. A directory is a component or a folder of components, so the global ID of a component
 * is its path. Everything else is named after what openDAQ calls it:
 *
 *   <component>/Name, Description, Active    attributes, writable unless the component locks them
 *   <component>/Status                       the statuses of a component that reports any
 *   <component>/props/<Property>             a value, see PropertyFile
 *   <signal>/Descriptor, LastValue           the descriptor is in the JSON of openDAQ
 *   <signal>/DomainSignal                    link to the signal with the time
 *   <port>/Signal                            link to the connected signal: `ln -s` connects, `rm` disconnects
 *   <device or block>/AvailableFunctionBlockTypes
 *   <block>/FunctionBlockType                link to the type ID the block was made from
 *   <device>/ConnectionString                link to the connection string of the device
 *   <device>/Logs/<name>                     the log files the device gives, read-only
 *
 * A component is added in two steps, since a link in reply to SYMLINK must be a link: `mkdir FB/<id>` makes a draft that only
 * the server knows, `ln -s <type ID> FB/<id>/FunctionBlockType` adds the block. In `Dev/` the link is
 * `ConnectionString` and points to a connection string. `rmdir` removes the component or the draft.
 *
 * Three names are made up: `props`, since a property may be called like a child component, `Logs`, since openDAQ has no
 * folder for log files, and
 *
 *   <signal>/data.csv                        the samples, see SampleLogs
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
