#include <nfs_server_module/component_nodes.h>
#include <nfs_server_module/property_nodes.h>
#include <nfs_server_module/signal_source.h>
#include <nfs_server_module/text_format.h>

#include <coreobjects/property_factory.h>
#include <coreobjects/property_object_factory.h>
#include <coretypes/json_serializer_factory.h>
#include <opendaq/function_block_ptr.h>
#include <opendaq/input_port_ptr.h>
#include <opendaq/server_ptr.h>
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

[[noreturn]] void refuse(const std::string& what, const std::exception& error)
{
    const bool denied = dynamic_cast<const AccessDeniedException*>(&error) != nullptr;
    throw nfs::FsError(denied ? EACCES : EINVAL, what + ": " + error.what());
}

// What openDAQ answers to a getter; with a setter the file is writable
class AttributeFile final : public nfs::TextFile
{
public:
    using Getter = std::function<std::string()>;
    using Setter = std::function<void(const std::string&)>;

    AttributeFile(std::string name, Getter get, Setter set = nullptr)
        : TextFile(std::move(name))
        , get(std::move(get))
        , set(std::move(set))
    {
    }

    std::string content() override
    {
        const auto text = get();
        return text.empty() || text.back() != '\n' ? text + "\n" : text;
    }

    bool isWritable() const override
    {
        return static_cast<bool>(set);
    }

    void write(const std::string& text) override
    {
        const bool hasNewline = !text.empty() && text.back() == '\n';
        try
        {
            set(text.substr(0, text.size() - (hasNewline ? 1 : 0)));
        }
        catch (const nfs::FsError&)
        {
            throw;
        }
        catch (const std::exception& e)
        {
            refuse("Attribute '" + name + "'", e);
        }
    }

private:
    const Getter get;
    const Setter set;
};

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

// Identifies the signal in the key of a log. The path alone would not do: a block that was removed and added again has the
// same path, but its old signal is dead.
std::string keyOf(const SignalPtr& signal)
{
    return toText(signal.getGlobalId()) + "@" + std::to_string(reinterpret_cast<uintptr_t>(signal.getObject()));
}

// What a directory of any component shows besides its children. Plain folders are components too, but only group others.
std::vector<nfs::NodePtr> detailsOf(const ComponentPtr& component)
{
    if (component.supportsInterface<IFolder>() && !ownsBlocks(component) && !component.supportsInterface<IServer>())
        return {};

    std::vector<nfs::NodePtr> nodes;
    const auto locked = component.getLockedAttributes();
    const auto add = [&](const std::string& name, AttributeFile::Getter get, AttributeFile::Setter set) {
        const bool isLocked = std::any_of(locked.begin(), locked.end(), [&](const StringPtr& attribute) { return attribute == name; });
        nodes.push_back(std::make_shared<AttributeFile>(name, std::move(get), isLocked ? nullptr : std::move(set)));
    };
    add("Name", [component] { return toText(component.getName()); }, [component](const std::string& text) { component.setName(text); });
    add("Description",
        [component] { return toText(component.getDescription()); },
        [component](const std::string& text) { component.setDescription(text); });
    add("Active",
        [component] { return toText(component.getActive()); },
        [component](const std::string& text) { component.setActive(parseBool(text)); });

    if (const auto container = component.getStatusContainer(); container.assigned() && container.getStatuses().getCount() > 0)
    {
        nodes.push_back(std::make_shared<AttributeFile>("Status", [container] {
            std::string text;
            for (const auto& [name, value] : container.getStatuses())
            {
                const auto message = toText(container.getStatusMessage(name));
                text += toText(name) + ": " + toText(value) + (message.empty() ? "" : ": " + message) + "\n";
            }
            return text;
        }));
    }
    if (!component.getVisibleProperties().empty())
        nodes.push_back(std::make_shared<PropertiesDirectory>("props", component));
    return nodes;
}

// --- signals ---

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
        auto nodes = detailsOf(signal);
        nodes.push_back(std::make_shared<AttributeFile>("LastValue", [signal = signal] { return toText(signal.getLastValue()); }));
        nodes.push_back(std::make_shared<AttributeFile>("Descriptor", [signal = signal] {
            const auto descriptor = signal.getDescriptor();
            if (!descriptor.assigned())
                return std::string();
            const auto serializer = JsonSerializer(True);
            descriptor.serialize(serializer);
            return toText(serializer.getOutput());
        }));
        if (const auto domain = signal.getDomainSignal(); domain.assigned() && isInTree(tree, domain))
            nodes.push_back(std::make_shared<nfs::Link>("DomainSignal", relativePath(signal, domain)));
        if (SignalSource::isReadable(signal))
            nodes.push_back(std::make_shared<SampleFile>(
                "data.csv", tree.logs, keyOf(signal), [signal = signal] { return std::make_unique<SignalSource>(signal); }));
        return nodes;
    }

private:
    const Tree tree;
    const SignalPtr signal;
};

// --- input ports ---

class PortDirectory final : public nfs::Directory
{
public:
    PortDirectory(std::string name, const Tree& tree, InputPortPtr port)
        : Directory(std::move(name))
        , tree(tree)
        , port(std::move(port))
    {
    }

    std::vector<nfs::NodePtr> children() override
    {
        auto nodes = detailsOf(port);
        if (const auto signal = port.getSignal(); signal.assigned())
            nodes.push_back(std::make_shared<nfs::Link>(SignalName, relativePath(port, signal)));
        return nodes;
    }

    bool isWritable() const override
    {
        return true;
    }

    void makeLink(const std::string& childName, const std::string& target) override
    {
        if (childName != SignalName)
            throw nfs::FsError(EINVAL, "The link in an input port is called 'Signal', not '" + childName + "'");
        const auto signal = findSignal(target);
        try
        {
            port.connect(signal);
        }
        catch (const std::exception& e)
        {
            refuse("Port '" + name + "' does not take the signal", e);
        }
    }

    void removeLink(const std::string& childName) override
    {
        if (childName != SignalName)
            throw nfs::FsError(EACCES, "Cannot be removed: " + childName);
        port.disconnect();
    }

private:
    static constexpr const char* SignalName = "Signal";

    // `target` is whatever the user typed after `ln -s`: relative to the link, or an absolute path of the client. How much of
    // the latter is the mount point is unknown, so the longest tail that leads to a signal is taken.
    SignalPtr findSignal(const std::string& target) const
    {
        ComponentPtr root = port;
        while (root.getGlobalId() != tree.rootId)
            root = root.getParent();

        auto parts = nfs::splitPath(target);
        if (target.front() != '/')
        {
            auto path = nfs::splitPath(port.getGlobalId().toStdString().substr(tree.rootId.size()));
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
    const InputPortPtr port;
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
        return nodesOf(tree, folder, owner);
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
                throw nfs::FsError(EINVAL, "No function block type is called '" + childName + "', see AvailableFunctionBlockTypes");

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
        for (auto& node : details())
            nodes.push_back(std::move(node));
        return nodes;
    }

    // Goes straight to the child, as every path is walked this way. Invisible components are found too, though they are not
    // listed: links lead to them, since domain signals are often invisible.
    nfs::NodePtr find(const std::string& childName) override
    {
        if (const auto folder = component.asPtrOrNull<IFolder>(); folder.assigned() && folder.hasItem(childName))
            return nodeOf(tree, folder, folder.getItem(childName), blockOwner());
        for (auto& node : details())
            if (node->name == childName)
                return node;
        return nullptr;
    }

private:
    ComponentPtr blockOwner() const
    {
        return ownsBlocks(component) ? component : owner;
    }

    std::vector<nfs::NodePtr> details() const
    {
        auto nodes = detailsOf(component);
        if (ownsBlocks(component))
            nodes.push_back(std::make_shared<AttributeFile>("AvailableFunctionBlockTypes", [component = component] {
                std::vector<std::string> ids;
                for (const auto& [id, _] : withBlockOwner(component, [](const auto& parent) { return parent.getAvailableFunctionBlockTypes(); }))
                    ids.push_back(id);
                std::sort(ids.begin(), ids.end());
                std::string text;
                for (const auto& id : ids)
                    text += id + "\n";
                return text;
            }));
        return nodes;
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
    if (const auto port = item.asPtrOrNull<IInputPort>(); port.assigned())
        return std::make_shared<PortDirectory>(id, tree, port);

    const auto subfolder = item.asPtrOrNull<IFolder>();
    if (id == "FB" && subfolder.assigned() && ownsBlocks(folder))
        return std::make_shared<BlocksDirectory>(tree, subfolder, owner);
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
