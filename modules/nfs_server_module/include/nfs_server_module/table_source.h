#pragma once
#include <nfs_server_module/common.h>
#include <nfs_server_module/sample_logs.h>
#include <nfs_server_module/signal_source.h>
#include <opendaq/device_ptr.h>
#include <opendaq/multi_reader2_ptr.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

// All channels of a device as one CSV table: a header, then the time and a column per channel, a row being one moment.
// MultiReader2 aligns the signals. It reads equal rates only: a channel it cannot align leaves its cells empty until it
// fits again, the others go on.
class TableSource final : public SampleSource
{
public:
    struct Column
    {
        std::string name;
        SignalPtr signal;
    };

    explicit TableSource(const std::vector<Column>& columns);

    void readInto(std::string& text) override;

    static std::vector<Column> columnsOf(const DevicePtr& device);

private:
    void applyStatus(const MultiReader2StatusPtr& status);

    std::string header;
    MultiReader2Ptr reader;
    std::vector<std::vector<double>> values;  // a buffer per column
    std::vector<bool> healthy;
    std::optional<TickConverter> converter;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
