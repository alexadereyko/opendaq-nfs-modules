#include <nfs_server_module/text_format.h>

#include <nfs/vfs.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <ctime>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

template <typename T>
static void append(std::string& text, T value)
{
    std::array<char, 32> buffer;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    text.append(buffer.data(), result.ptr);
}

void appendNumber(std::string& text, double value)
{
    append(text, value);
}

void appendNumber(std::string& text, int64_t value)
{
    append(text, value);
}

void appendTime(std::string& text, int64_t unixNs)
{
    constexpr int64_t Second = 1'000'000'000;
    int64_t seconds = unixNs / Second;
    int64_t fraction = unixNs % Second;
    if (fraction < 0)
    {
        --seconds;
        fraction += Second;
    }

    // Neighbouring samples mostly share the second
    thread_local int64_t cachedSeconds = -1;
    thread_local std::string cachedText;
    if (seconds != cachedSeconds || cachedText.empty())
    {
        const auto time = static_cast<time_t>(seconds);
        tm parts{};
        gmtime_r(&time, &parts);
        std::array<char, 40> buffer;
        cachedText.assign(buffer.data(), strftime(buffer.data(), buffer.size(), "%Y-%m-%dT%H:%M:%S.", &parts));
        cachedSeconds = seconds;
    }

    std::array<char, 9> digits;
    for (size_t i = digits.size(); i-- > 0; fraction /= 10)
        digits[i] = static_cast<char>('0' + fraction % 10);
    text.append(cachedText).append(digits.data(), digits.size());
}

std::string toText(const BaseObjectPtr& value)
{
    if (!value.assigned())
        return "";

    std::string text;
    switch (value.getCoreType())
    {
        case ctBool:
            return static_cast<bool>(value) ? "true" : "false";
        case ctInt:
            appendNumber(text, static_cast<int64_t>(static_cast<Int>(value)));
            return text;
        case ctFloat:
            appendNumber(text, static_cast<Float>(value));
            return text;
        default:
            return value.toString();
    }
}

bool parseBool(const std::string& text)
{
    for (const auto* const word : {"true", "True", "1", "on", "yes"})
        if (text == word)
            return true;
    for (const auto* const word : {"false", "False", "0", "off", "no"})
        if (text == word)
            return false;
    throw nfs::FsError(EINVAL, "'" + text + "' is neither true nor false");
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
