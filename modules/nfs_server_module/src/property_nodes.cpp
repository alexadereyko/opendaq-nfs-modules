#include <nfs_server_module/property_nodes.h>
#include <nfs_server_module/text_format.h>

#include <coreobjects/property_ptr.h>
#include <coretypes/coretypes.h>
#include <cerrno>
#include <charconv>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

namespace
{
template <typename T>
T parseNumber(const std::string& text)
{
    T value{};
    const auto* const end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc() || result.ptr != end)
        throw nfs::FsError(EINVAL, "'" + text + "' is not a valid number");
    return value;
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

// The stored value of the choice called `text`: its position in a list or its key in a dictionary
BaseObjectPtr findChoice(const BaseObjectPtr& choices, const std::string& text)
{
    if (const auto list = choices.asPtrOrNull<IList>(); list.assigned())
    {
        Int index = 0;
        for (const auto& choice : list)
        {
            if (toText(choice) == text)
                return index;
            ++index;
        }
    }
    else if (const auto dict = choices.asPtrOrNull<IDict>(); dict.assigned())
    {
        for (const auto& [key, choice] : dict)
            if (toText(choice) == text)
                return key;
    }
    return nullptr;
}
}

PropertiesDirectory::PropertiesDirectory(std::string name, PropertyObjectPtr object)
    : Directory(std::move(name))
    , object(std::move(object))
{
}

std::vector<nfs::NodePtr> PropertiesDirectory::children()
{
    std::vector<nfs::NodePtr> nodes;
    for (const auto& property : object.getVisibleProperties())
    {
        const std::string propertyName = property.getName();
        const auto type = property.getValueType();
        if (propertyName.find('/') != std::string::npos || type == ctFunc || type == ctProc)
            continue;

        if (type == ctObject)
        {
            const auto nested = object.getPropertyValue(propertyName).asPtrOrNull<IPropertyObject>();
            if (nested.assigned())
                nodes.push_back(std::make_shared<PropertiesDirectory>(propertyName, nested));
        }
        else
        {
            nodes.push_back(std::make_shared<PropertyFile>(object, property));
        }
    }
    return nodes;
}

PropertyFile::PropertyFile(PropertyObjectPtr object, PropertyPtr property)
    : TextFile(property.getName())
    , object(std::move(object))
    , property(std::move(property))
{
}

std::string PropertyFile::content()
{
    if (property.getSelectionValues().assigned())
    {
        try
        {
            return toText(object.getPropertySelectionValue(name)) + "\n";
        }
        catch (const std::exception&)
        {
            // The number matches no choice, e.g. there are no choices yet: show the number
        }
    }
    return toText(object.getPropertyValue(name)) + "\n";
}

bool PropertyFile::isWritable() const
{
    if (property.getReadOnly())
        return false;
    switch (property.getValueType())
    {
        case ctBool:
        case ctInt:
        case ctFloat:
        case ctString:
            return true;
        default:
            return false;
    }
}

BaseObjectPtr PropertyFile::parse(const std::string& text) const
{
    if (const auto choices = property.getSelectionValues(); choices.assigned())
        if (auto choice = findChoice(choices, text); choice.assigned())
            return choice;

    switch (property.getValueType())
    {
        case ctBool:
            return Boolean(parseBool(text));
        case ctInt:
            return Integer(parseNumber<Int>(text));
        case ctFloat:
            return Floating(parseNumber<Float>(text));
        default:
            return String(text);
    }
}

void PropertyFile::write(const std::string& text)
{
    const bool hasNewline = !text.empty() && text.back() == '\n';
    const auto value = parse(text.substr(0, text.size() - (hasNewline ? 1 : 0)));
    try
    {
        object.setPropertyValue(name, value);
    }
    catch (const AccessDeniedException& e)
    {
        throw nfs::FsError(EACCES, "Property '" + name + "': " + e.what());
    }
    catch (const std::exception& e)
    {
        throw nfs::FsError(EINVAL, "Property '" + name + "': " + e.what());
    }
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
