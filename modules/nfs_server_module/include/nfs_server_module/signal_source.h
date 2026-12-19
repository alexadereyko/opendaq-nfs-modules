#pragma once
#include <nfs_server_module/common.h>
#include <nfs_server_module/sample_logs.h>
#include <opendaq/data_packet_ptr.h>
#include <opendaq/packet_reader_ptr.h>
#include <opendaq/signal_ptr.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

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

// The samples of one signal as lines `time,value[,value...]`. Each packet carries its own descriptor, so a change of the
// sample type, the rate or the number of values in a sample needs no special handling.
class SignalSource final : public SampleSource
{
public:
    explicit SignalSource(const SignalPtr& signal);

    void readInto(std::string& text) override;

    static bool isReadable(const SignalPtr& signal);

private:
    void append(std::string& text, const DataPacketPtr& packet);

    const PacketReaderPtr reader;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
