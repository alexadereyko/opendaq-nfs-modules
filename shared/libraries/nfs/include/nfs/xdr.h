/*
 * XDR (RFC 4506): big-endian, everything is padded to 4 bytes.
 */
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace daq::nfs
{

class XdrError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class XdrWriter
{
public:
    XdrWriter& u32(uint32_t value);
    XdrWriter& u64(uint64_t value);
    XdrWriter& boolean(bool value);
    XdrWriter& fixed(std::string_view data);   // opaque[N]: no length
    XdrWriter& opaque(std::string_view data);  // opaque<>, string<>: length first
    XdrWriter& raw(std::string_view encoded);  // already encoded, as is

    size_t size() const;
    std::string take();

private:
    std::string buffer;
};

// Reads from a buffer it does not own; throws XdrError when the data runs out.
class XdrReader
{
public:
    explicit XdrReader(std::string_view data);

    uint32_t u32();
    uint64_t u64();
    bool boolean();
    std::string_view fixed(size_t length);
    std::string_view opaque(size_t maxLength);

private:
    std::string_view data;
};

}
