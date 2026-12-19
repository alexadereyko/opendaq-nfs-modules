#include <nfs/xdr.h>

namespace daq::nfs
{

static size_t paddingOf(size_t length)
{
    return (4 - length % 4) % 4;
}

XdrWriter& XdrWriter::u32(uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        buffer.push_back(static_cast<char>(value >> shift));
    return *this;
}

XdrWriter& XdrWriter::u64(uint64_t value)
{
    return u32(static_cast<uint32_t>(value >> 32)).u32(static_cast<uint32_t>(value));
}

XdrWriter& XdrWriter::boolean(bool value)
{
    return u32(value ? 1 : 0);
}

XdrWriter& XdrWriter::fixed(std::string_view data)
{
    buffer.append(data).append(paddingOf(data.size()), '\0');
    return *this;
}

XdrWriter& XdrWriter::opaque(std::string_view data)
{
    return u32(static_cast<uint32_t>(data.size())).fixed(data);
}

XdrWriter& XdrWriter::raw(std::string_view encoded)
{
    buffer.append(encoded);
    return *this;
}

size_t XdrWriter::size() const
{
    return buffer.size();
}

std::string XdrWriter::take()
{
    return std::move(buffer);
}

XdrReader::XdrReader(std::string_view data)
    : data(data)
{
}

uint32_t XdrReader::u32()
{
    uint32_t value = 0;
    for (const char byte : fixed(4))
        value = value << 8 | static_cast<uint8_t>(byte);
    return value;
}

uint64_t XdrReader::u64()
{
    const uint64_t high = u32();
    return high << 32 | u32();
}

bool XdrReader::boolean()
{
    return u32() != 0;
}

std::string_view XdrReader::fixed(size_t length)
{
    const size_t padded = length + paddingOf(length);
    if (padded > data.size())
        throw XdrError("XDR data is truncated");
    const auto value = data.substr(0, length);
    data.remove_prefix(padded);
    return value;
}

std::string_view XdrReader::opaque(size_t maxLength)
{
    const size_t length = u32();
    if (length > maxLength)
        throw XdrError("XDR field is too long");
    return fixed(length);
}

}
