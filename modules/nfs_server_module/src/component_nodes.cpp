#include <nfs_server_module/component_nodes.h>
#include <nfs_server_module/property_nodes.h>
#include <nfs_server_module/signal_source.h>
#include <nfs_server_module/table_source.h>
#include <nfs_server_module/text_format.h>

#include <coreobjects/property_factory.h>
#include <coreobjects/property_object_factory.h>
#include <opendaq/function_block_ptr.h>
#include <opendaq/input_port_ptr.h>
#include <opendaq/sample_type_traits.h>
#include <algorithm>
#include <cerrno>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

namespace
{
// What every node needs: where the tree starts and where samples are collected
struct Tree
{
    std::string rootId;
    std::shared_ptr<SampleLogs> logs;
};

class ComputedFile final : public nfs::TextFile
{
public:
    ComputedFile(std::string name, std::function<std::string()> compute)
        : TextFile(std::move(name))
        , compute(std::move(compute))
    {
    }

    std::string content() override
    {
        return compute();
    }

private:
    const std::function<std::string()> compute;
};

nfs::NodePtr file(std::string name, std::function<std::string()> compute)
{
    return std::make_shared<ComputedFile>(std::move(name), std::move(compute));
}

bool isInTree(const Tree& tree, const ComponentPtr& component)
{
    return component.getGlobalId().toStdString().rfind(tree.rootId + "/", 0) == 0;
}

// Links are relative, since the server does not know where it is mounted
std::string relativePath(const ComponentPtr& fromDirectory, const ComponentPtr& to)
{
    const auto from = nfs::splitPath(fromDirectory.getGlobalId().toStdString());
    const auto target = nfs::splitPath(to.getGlobalId().toStdString());
    size_t common = 0;
    while (common < from.size() && common < target.size() && from[common] == target[common])
        ++common;

    std::string path;
    for (size_t i = common; i < from.size(); ++i)
        path += "../";
    for (size_t i = common; i < target.size(); ++i)
        path += target[i] + (i + 1 < target.size() ? "/" : "");
    return path;
}

// Calls `action` with the device or function block behind a component, the two that own function blocks
template <typename Action>
auto withBlockOwner(const ComponentPtr& component, Action action)
{
    if (const auto device = component.asPtrOrNull<IDevice>(); device.assigned())
        return action(device);
    return action(component.asPtr<IFunctionBlock>());
}

bool ownsBlocks(const ComponentPtr& component)
{
    return component.supportsInterface<IDevice>() || component.supportsInterface<IFunctionBlock>();
}

[[noreturn]] void refuse(const std::string& what, const std::exception& error)
{
    const bool denied = dynamic_cast<const AccessDeniedException*>(&error) != nullptr;
    throw nfs::FsError(denied ? EACCES : EINVAL, what + ": " + error.what());
}

// Identifies the signal in the key of a log. The path alone would not do: a block that was removed and added again has the
// same path, but its old signal is dead.
std::string keyOf(const SignalPtr& signal)
{
    return toText(signal.getGlobalId()) + "@" + std::to_string(reinterpret_cast<uintptr_t>(signal.getObject()));
}

// --- signals ---

std::string describeSignal(const SignalPtr& signal)
{
    const auto describe = [](const DataDescriptorPtr& descriptor) {
        std::string json = "\"sample_type\": " + toJsonString(convertSampleTypeToString(descriptor.getSampleType()));
        if (const auto unit = descriptor.getUnit(); unit.assigned())
            json += ", \"unit\": " + toJsonString(toText(unit.getSymbol()));
        if (const auto origin = descriptor.getOrigin(); origin.assigned())
            json += ", \"origin\": " + toJsonString(toText(origin));
        if (const auto resolution = descriptor.getTickResolution(); resolution.assigned())
            json += ", \"tick_resolution\": " + toJsonString(toText(resolution));
        if (const auto rule = descriptor.getRule(); rule.assigned() && rule.getParameters().assigned())
            for (const auto& [name, value] : rule.getParameters())
                json += ", " + toJsonString("rule_" + toText(name)) + ": " + toJsonString(toText(value));
        json += ", \"dimensions\": [";
        for (const auto& dimension : descriptor.getDimensions())
            json += (json.back() == '[' ? "" : ", ") + std::to_string(dimension.getSize());
        return "{" + json + "]}";
    };

    std::string json = "{\n  \"global_id\": " + toJsonString(toText(signal.getGlobalId()));
    if (const auto descriptor = signal.getDescriptor(); descriptor.assigned())
        json += ",\n  \"value\": " + describe(descriptor);
    if (const auto domain = signal.getDomainSignal(); domain.assigned() && domain.getDescriptor().assigned())
        json += ",\n  \"domain\": " + describe(domain.getDescriptor());
    return json + "\n}\n";
}

class SignalDirectory final : public nfs::Directory
{
public:
    SignalDirectory(std::string name, const Tree& tree, SignalPtr signal)
        : Directory(std::move(name))
        , tree(tree)
        , signal(std::move(signal))
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        std::vector<nfs::NodePtr> nodes;
        if (SignalSource::isReadable(signal))
        {
            nodes.push_back(samples("data.csv", SampleFormat::Csv));
            nodes.push_back(samples("data.xy", SampleFormat::Xy));
            nodes.push_back(samples("data.f64", SampleFormat::Raw));
        }
        nodes.push_back(file("last", [signal = signal] { return toText(signal.getLastValue()) + "\n"; }));
        nodes.push_back(file("descriptor.json", [signal = signal] { return describeSignal(signal); }));
        nodes.push_back(file("unit", [signal = signal] {
            const auto descriptor = signal.getDescriptor();
            const auto unit = descriptor.assigned() ? descriptor.getUnit() : nullptr;
            return (unit.assigned() ? toText(unit.getSymbol()) : "") + "\n";
        }));
        if (const auto domain = signal.getDomainSignal(); domain.assigned() && isInTree(tree, domain))
            nodes.push_back(std::make_shared<nfs::Link>("time", relativePath(signal, domain)));
        if (!signal.getVisibleProperties().empty())
            nodes.push_back(std::make_shared<PropertiesDirectory>("props", signal));
        return nodes;
    }

private:
    nfs::NodePtr samples(const std::string& fileName, SampleFormat format) const
    {
        return std::make_shared<SampleFile>(fileName, tree.logs, keyOf(signal) + "/" + fileName, [signal = signal, format] {
            return std::make_unique<SignalSource>(signal, format);
        });
    }

    const Tree tree;
    const SignalPtr signal;
};

// --- input ports ---

class PortsDirectory final : public nfs::Directory
{
public:
    PortsDirectory(const Tree& tree, FolderPtr folder)
        : Directory("IP")
        , tree(tree)
        , folder(std::move(folder))
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        // A port without a signal is absent, so that `ln -s` can create it
        std::vector<nfs::NodePtr> nodes;
        for (const auto& port : ports())
            if (const auto signal = port.getSignal(); signal.assigned())
                nodes.push_back(std::make_shared<nfs::Link>(port.getLocalId(), relativePath(folder, signal)));
        nodes.push_back(file(".ports", [tree = tree, folder = folder] {
            std::string text;
            for (const auto& port : PortsDirectory(tree, folder).ports())
                text += toText(port.getLocalId()) + (port.getSignal().assigned() ? " connected\n" : " free\n");
            return text;
        }));
        return nodes;
    }

    bool isWritable() const override
    {
        return true;
    }

    void makeLink(const std::string& childName, const std::string& target) override
    {
        const auto port = portCalled(childName);
        const auto signal = findSignal(target);
        try
        {
            port.connect(signal);
        }
        catch (const std::exception& e)
        {
            refuse("Port '" + childName + "' does not take the signal", e);
        }
    }

    void removeLink(const std::string& childName) override
    {
        portCalled(childName).disconnect();
    }

private:
    std::vector<InputPortPtr> ports() const
    {
        std::vector<InputPortPtr> result;
        for (const auto& item : folder.getItems())
            if (const auto port = item.asPtrOrNull<IInputPort>(); port.assigned())
                result.push_back(port);
        return result;
    }

    InputPortPtr portCalled(const std::string& childName) const
    {
        for (const auto& port : ports())
            if (port.getLocalId() == childName)
                return port;
        throw nfs::FsError(ENOENT, "No such input port: " + childName);
    }

    // `target` is whatever the user typed after `ln -s`: relative to the link, or an absolute path of the client. How much of
    // the latter is the mount point is unknown, so the longest tail that leads to a signal is taken.
    SignalPtr findSignal(const std::string& target) const
    {
        ComponentPtr root = folder;
        while (root.getGlobalId() != tree.rootId)
            root = root.getParent();

        auto parts = nfs::splitPath(target);
        if (target.front() != '/')
        {
            auto path = nfs::splitPath(folder.getGlobalId().toStdString().substr(tree.rootId.size()));
            for (const auto& part : parts)
            {
                if (part == ".." && !path.empty())
                    path.pop_back();
                else if (part != "." && part != "..")
                    path.push_back(part);
            }
            if (auto signal = signalAt(root, path.begin(), path.end()); signal.assigned())
                return signal;
        }
        for (auto begin = parts.begin(); begin != parts.end(); ++begin)
            if (auto signal = signalAt(root, begin, parts.end()); signal.assigned())
                return signal;
        throw nfs::FsError(EINVAL, "'" + target + "' is not a signal of this device");
    }

    using Parts = std::vector<std::string>::const_iterator;

    static SignalPtr signalAt(ComponentPtr component, Parts begin, Parts end)
    {
        for (; begin != end; ++begin)
        {
            const auto parent = component.asPtrOrNull<IFolder>();
            if (!parent.assigned() || !parent.hasItem(*begin))
                return nullptr;
            component = parent.getItem(*begin);
        }
        return component.asPtrOrNull<ISignal>();
    }

    const Tree tree;
    const FolderPtr folder;
};

// --- components ---

nfs::NodePtr nodeOf(const Tree& tree, const FolderPtr& folder, const ComponentPtr& item, const ComponentPtr& owner);
std::vector<nfs::NodePtr> nodesOf(const Tree& tree, const FolderPtr& folder, const ComponentPtr& owner);

class BlocksDirectory final : public nfs::Directory
{
public:
    BlocksDirectory(const Tree& tree, FolderPtr folder, ComponentPtr owner)
        : Directory("FB")
        , tree(tree)
        , folder(std::move(folder))
        , owner(std::move(owner))
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        auto nodes = nodesOf(tree, folder, owner);
        nodes.push_back(file(".available", [owner = owner] {
            std::vector<std::string> ids;
            for (const auto& [id, _] : withBlockOwner(owner, [](const auto& parent) { return parent.getAvailableFunctionBlockTypes(); }))
                ids.push_back(id);
            std::sort(ids.begin(), ids.end());
            std::string text;
            for (const auto& id : ids)
                text += id + "\n";
            return text;
        }));
        return nodes;
    }

    bool isWritable() const override
    {
        return true;
    }

    void makeDirectory(const std::string& childName) override
    {
        withBlockOwner(owner, [&](const auto& parent) {
            std::string typeId;
            for (const auto& [id, _] : parent.getAvailableFunctionBlockTypes())
            {
                const std::string candidate = id;
                const bool matches = childName == candidate || childName.rfind(candidate + "_", 0) == 0;
                if (matches && candidate.size() > typeId.size())
                    typeId = candidate;
            }
            if (typeId.empty())
                throw nfs::FsError(EINVAL, "No function block type is called '" + childName + "', see .available");

            // Without an ID the core would pick its own, and the new directory would not have the requested name
            auto config = parent.getAvailableFunctionBlockTypes().get(typeId).createDefaultConfig();
            if (!config.assigned())
                config = PropertyObject();
            if (!config.hasProperty("LocalId"))
                config.addProperty(StringProperty("LocalId", ""));
            config.setPropertyValue("LocalId", childName);
            try
            {
                parent.addFunctionBlock(typeId, config);
            }
            catch (const std::exception& e)
            {
                refuse("Cannot add '" + childName + "'", e);
            }
        });
    }

    void removeDirectory(const std::string& childName) override
    {
        withBlockOwner(owner, [&](const auto& parent) {
            for (const auto& block : parent.getFunctionBlocks())
            {
                if (block.getLocalId() != childName)
                    continue;
                try
                {
                    parent.removeFunctionBlock(block);
                }
                catch (const std::exception& e)
                {
                    refuse("Cannot remove '" + childName + "'", e);
                }
                return;
            }
            throw nfs::FsError(ENOENT, "No such function block: " + childName);
        });
    }

private:
    const Tree tree;
    const FolderPtr folder;
    const ComponentPtr owner;
};

class ComponentDirectory final : public nfs::Directory
{
public:
    ComponentDirectory(std::string name, const Tree& tree, ComponentPtr component, ComponentPtr owner)
        : Directory(std::move(name))
        , tree(tree)
        , component(std::move(component))
        , owner(std::move(owner))
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        std::vector<nfs::NodePtr> nodes;
        if (const auto folder = component.asPtrOrNull<IFolder>(); folder.assigned())
            nodes = nodesOf(tree, folder, blockOwner());
        for (auto node : {properties(), table()})
            if (node)
                nodes.push_back(std::move(node));
        return nodes;
    }

    // Goes straight to the child, as every path is walked this way. Invisible components are found too, though they are not
    // listed: links lead to them, since domain signals are often invisible.
    nfs::NodePtr find(const std::string& childName) override
    {
        if (childName == PropertiesName)
            return properties();
        if (childName == TableName)
            return table();
        const auto folder = component.asPtrOrNull<IFolder>();
        if (!folder.assigned() || !folder.hasItem(childName))
            return nullptr;
        return nodeOf(tree, folder, folder.getItem(childName), blockOwner());
    }

private:
    static constexpr const char* PropertiesName = "props";
    static constexpr const char* TableName = "data.csv";

    ComponentPtr blockOwner() const
    {
        return ownsBlocks(component) ? component : owner;
    }

    nfs::NodePtr properties() const
    {
        if (component.getVisibleProperties().empty())
            return nullptr;
        return std::make_shared<PropertiesDirectory>(PropertiesName, component);
    }

    nfs::NodePtr table() const
    {
        const auto device = component.asPtrOrNull<IDevice>();
        const auto columns = device.assigned() ? TableSource::columnsOf(device) : std::vector<TableSource::Column>();
        if (columns.empty())
            return nullptr;
        // Another set of channels is another table, hence a new log
        std::string key = toText(device.getGlobalId()) + "/" + TableName;
        for (const auto& column : columns)
            key += "\n" + keyOf(column.signal);
        return std::make_shared<SampleFile>(TableName, tree.logs, key, [columns] { return std::make_unique<TableSource>(columns); });
    }

    const Tree tree;
    const ComponentPtr component;
    const ComponentPtr owner;  // the closest device or function block above
};

nfs::NodePtr nodeOf(const Tree& tree, const FolderPtr& folder, const ComponentPtr& item, const ComponentPtr& owner)
{
    const std::string id = item.getLocalId();
    if (const auto signal = item.asPtrOrNull<ISignal>(); signal.assigned())
        return std::make_shared<SignalDirectory>(id, tree, signal);

    const auto subfolder = item.asPtrOrNull<IFolder>();
    if (id == "FB" && subfolder.assigned() && ownsBlocks(folder))
        return std::make_shared<BlocksDirectory>(tree, subfolder, owner);
    if (id == "IP" && subfolder.assigned())
        return std::make_shared<PortsDirectory>(tree, subfolder);
    return std::make_shared<ComponentDirectory>(id, tree, item, owner);
}

std::vector<nfs::NodePtr> nodesOf(const Tree& tree, const FolderPtr& folder, const ComponentPtr& owner)
{
    std::vector<nfs::NodePtr> nodes;
    for (const auto& item : folder.getItems())
        nodes.push_back(nodeOf(tree, folder, item, owner));
    return nodes;
}

class RootDirectory final : public nfs::Directory
{
public:
    RootDirectory(const DevicePtr& device, std::shared_ptr<SampleLogs> logs)
        : Directory("")
        , deviceRef(device)
        , tree{device.getGlobalId(), std::move(logs)}
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        return directory().children();
    }

    nfs::NodePtr find(const std::string& childName) override
    {
        return directory().find(childName);
    }

private:
    ComponentDirectory directory() const
    {
        const DevicePtr device = deviceRef.getRef();
        if (!device.assigned())
            throw nfs::FsError(ESTALE, "The device is gone");
        return ComponentDirectory("", tree, device, device);
    }

    const WeakRefPtr<IDevice> deviceRef;
    const Tree tree;
};
}

nfs::NodePtr createRootDirectory(const DevicePtr& device, std::shared_ptr<SampleLogs> logs)
{
    return std::make_shared<RootDirectory>(device, std::move(logs));
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
