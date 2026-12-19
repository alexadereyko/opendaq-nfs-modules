#include <nfs_server_module/signal_source.h>
#include <nfs_server_module/text_format.h>

#include <opendaq/reader_factory.h>
#include <opendaq/reader_utils.h>
#include <vector>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

namespace
{
bool isNumeric(SampleType type)
{
    switch (type)
    {
        case SampleType::Float32:
        case SampleType::Float64:
        case SampleType::UInt8:
        case SampleType::Int8:
        case SampleType::UInt16:
        case SampleType::Int16:
        case SampleType::UInt32:
        case SampleType::Int32:
        case SampleType::UInt64:
        case SampleType::Int64:
            return true;
        default:
            return false;
    }
}

template <typename To, typename From>
std::vector<To> convert(const void* data, size_t count)
{
    const auto* const values = static_cast<const From*>(data);
    return std::vector<To>(values, values + count);
}

// The scaled data of a packet; empty for types that are not numbers
template <typename To>
std::vector<To> valuesOf(const DataPacketPtr& packet, size_t count)
{
    const void* const data = packet.getData();
    if (!data)
        return {};
    switch (packet.getDataDescriptor().getSampleType())
    {
        case SampleType::Float32:
            return convert<To, float>(data, count);
        case SampleType::Float64:
            return convert<To, double>(data, count);
        case SampleType::UInt8:
            return convert<To, uint8_t>(data, count);
        case SampleType::Int8:
            return convert<To, int8_t>(data, count);
        case SampleType::UInt16:
            return convert<To, uint16_t>(data, count);
        case SampleType::Int16:
            return convert<To, int16_t>(data, count);
        case SampleType::UInt32:
            return convert<To, uint32_t>(data, count);
        case SampleType::Int32:
            return convert<To, int32_t>(data, count);
        case SampleType::UInt64:
            return convert<To, uint64_t>(data, count);
        case SampleType::Int64:
            return convert<To, int64_t>(data, count);
        default:
            return {};
    }
}

size_t valuesPerSample(const DataDescriptorPtr& descriptor)
{
    size_t count = 1;
    for (const auto& dimension : descriptor.getDimensions())
        count *= dimension.getSize();
    return count;
}
}

bool TickConverter::isTime(const DataDescriptorPtr& domain)
{
    return domain.assigned() && isNumeric(domain.getSampleType()) && domain.getTickResolution().assigned() && domain.getUnit().assigned() &&
           domain.getUnit().getSymbol() == "s";
}

TickConverter::TickConverter(const DataDescriptorPtr& domain)
{
    const RatioPtr resolution = domain.getTickResolution().simplify();
    numerator = resolution.getNumerator();
    denominator = resolution.getDenominator();
    if (const auto origin = domain.getOrigin(); origin.assigned() && origin.getLength() > 0)
        originNs = std::chrono::duration_cast<std::chrono::nanoseconds>(reader::parseEpoch(origin).time_since_epoch()).count();
}

int64_t TickConverter::toUnixNs(int64_t tick) const
{
    __extension__ using Wide = __int128;
    return originNs + static_cast<int64_t>(static_cast<Wide>(tick) * numerator * 1'000'000'000 / denominator);
}

SignalSource::SignalSource(const SignalPtr& signal, SampleFormat format)
    : reader(PacketReader(signal))
    , format(format)
{
}

bool SignalSource::isReadable(const SignalPtr& signal)
{
    const auto descriptor = signal.getDescriptor();
    return descriptor.assigned() && isNumeric(descriptor.getSampleType());
}

void SignalSource::readInto(std::string& text)
{
    for (const auto& packet : reader.readAll())
        if (packet.getType() == PacketType::Data)
            append(text, packet.asPtr<IDataPacket>(true));
}

void SignalSource::append(std::string& text, const DataPacketPtr& packet)
{
    const size_t samples = packet.getSampleCount();
    const size_t width = valuesPerSample(packet.getDataDescriptor());
    const auto values = valuesOf<double>(packet, samples * width);
    if (values.empty())
        return;

    if (format == SampleFormat::Raw)
    {
        text.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(double));
        return;
    }

    std::vector<int64_t> times;
    if (const auto domain = packet.getDomainPacket(); domain.assigned() && TickConverter::isTime(domain.getDataDescriptor()))
    {
        times = valuesOf<int64_t>(domain, samples);
        const TickConverter converter(domain.getDataDescriptor());
        for (auto& time : times)
            time = converter.toUnixNs(time);
        if (!firstNs && !times.empty())
            firstNs = times.front();
    }

    const char separator = format == SampleFormat::Csv ? ',' : ' ';
    for (size_t sample = 0; sample < samples; ++sample)
    {
        if (!times.empty())
        {
            if (format == SampleFormat::Csv)
                appendTime(text, times[sample]);
            else
                appendNumber(text, static_cast<double>(times[sample] - *firstNs) / 1e9);
            text.push_back(separator);
        }
        for (size_t i = 0; i < width; ++i)
        {
            if (i > 0)
                text.push_back(separator);
            appendNumber(text, values[sample * width + i]);
        }
        text.push_back('\n');
    }
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
