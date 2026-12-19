#include <nfs_server_module/table_source.h>
#include <nfs_server_module/text_format.h>

#include <opendaq/channel_ptr.h>
#include <opendaq/multi_reader2_factory.h>
#include <algorithm>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

static constexpr SizeT MaxRowsPerRead = 10'000;

TableSource::TableSource(const std::vector<Column>& columns)
    : header("time")
    , values(columns.size(), std::vector<double>(MaxRowsPerRead))
    , healthy(columns.size(), false)
{
    auto inputs = List<IComponent>();
    for (const auto& column : columns)
    {
        header += "," + column.name;
        inputs.pushBack(column.signal);
    }
    header += "\n";

    const auto params = MultiReader2Params();
    params.setInputs(inputs);
    params.setErrorPolicy(MultiReader2ErrorPolicy::Exclude);
    reader = MultiReader2(params);
}

std::vector<TableSource::Column> TableSource::columnsOf(const DevicePtr& device)
{
    std::vector<Column> columns;
    for (const auto& channel : device.getChannelsRecursive())
    {
        for (const auto& signal : channel.getSignals())
        {
            const auto domain = signal.getDomainSignal();
            if (SignalSource::isReadable(signal) && signal.getDescriptor().getDimensions().empty() && domain.assigned() &&
                TickConverter::isTime(domain.getDescriptor()))
                columns.push_back({toText(channel.getLocalId()) + "/" + toText(signal.getLocalId()), signal});
        }
    }
    return columns;
}

void TableSource::applyStatus(const MultiReader2StatusPtr& status)
{
    const auto inputs = status.getInputs();
    for (SizeT i = 0; i < healthy.size(); ++i)
        healthy[i] = inputs[i].getError() == MultiReader2InputError::None;
    if (status.getDomainDescriptorChanged() && TickConverter::isTime(status.getDomainDescriptor()))
        converter.emplace(status.getDomainDescriptor());
}

void TableSource::readInto(std::string& text)
{
    std::vector<void*> buffers;
    for (auto& column : values)
        buffers.push_back(column.data());
    std::vector<int64_t> ticks(MaxRowsPerRead);

    for (;;)
    {
        SizeT rows = std::min(reader.getAvailableCount(), MaxRowsPerRead);
        Int packetOffset = 0;
        const auto status = reader.read(rows > 0 ? buffers.data() : nullptr, rows > 0 ? ticks.data() : nullptr, &rows, 0, packetOffset);

        // The samples belong to the state before this status, so they go out first
        if (rows > 0 && converter)
        {
            text.append(std::exchange(header, ""));
            for (SizeT row = 0; row < rows; ++row)
            {
                appendTime(text, converter->toUnixNs(ticks[row]));
                for (SizeT i = 0; i < values.size(); ++i)
                {
                    text.push_back(',');
                    if (healthy[i])
                        appendNumber(text, values[i][row]);
                }
                text.push_back('\n');
            }
        }
        if (status.getHasChanges())
            applyStatus(status);
        else if (rows == 0)
            return;
    }
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
