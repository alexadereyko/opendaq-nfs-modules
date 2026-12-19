#pragma once
#include <nfs_server_module/common.h>
#include <nfs_server_module/sample_logs.h>
#include <opendaq/data_packet_ptr.h>
#include <opendaq/packet_reader_ptr.h>
#include <opendaq/signal_ptr.h>
#include <optional>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

enum class SampleFormat
{
    Csv,  // iso_time,value[,value...]
    Xy,   // seconds_since_the_first_sample value[ value...]
    Raw   // float64 in the byte order of the server
};

// Converts domain ticks to time; nothing is assumed about signals whose domain is not a time.
class TickConverter
{
public:
    explicit TickConverter(const DataDescriptorPtr& domain);

    int64_t toUnixNs(int64_t tick) const;

    static bool isTime(const DataDescriptorPtr& domain);

private:
    int64_t originNs = 0;
    int64_t numerator = 1;
    int64_t denominator = 1;
};

// The samples of one signal, read packet by packet: each carries its own descriptor, so a change of the sample type, the
// rate or the number of values in a sample needs no special handling.
class SignalSource final : public SampleSource
{
public:
    SignalSource(const SignalPtr& signal, SampleFormat format);

    void readInto(std::string& text) override;

    static bool isReadable(const SignalPtr& signal);

private:
    void append(std::string& text, const DataPacketPtr& packet);

    const PacketReaderPtr reader;
    const SampleFormat format;
    std::optional<int64_t> firstNs;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
