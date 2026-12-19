#pragma once
#include <nfs/vfs.h>
#include <cerrno>
#include <map>
#include <mutex>

namespace daq::nfs::test
{

class MemoryFile : public TextFile
{
public:
    MemoryFile(std::string name, std::string text, bool writable)
        : TextFile(std::move(name))
        , text(std::move(text))
        , writable(writable)
    {
    }

    std::string content() override
    {
        std::scoped_lock lock(mutex);
        return text;
    }

    bool isWritable() const override
    {
        return writable;
    }

    void write(const std::string& value) override
    {
        if (value == "bad\n")
            throw FsError(EINVAL, "Rejected value");
        std::scoped_lock lock(mutex);
        text = value;
    }

private:
    std::mutex mutex;
    std::string text;
    const bool writable;
};

class MemoryDirectory : public Directory
{
public:
    using Directory::Directory;

    void add(NodePtr node)
    {
        std::scoped_lock lock(mutex);
        const auto key = node->name;
        nodes[key] = std::move(node);
    }

    std::vector<NodePtr> children() override
    {
        std::scoped_lock lock(mutex);
        std::vector<NodePtr> result;
        for (const auto& [_, node] : nodes)
            result.push_back(node);
        return result;
    }

    bool isWritable() const override
    {
        return true;
    }

    void makeDirectory(const std::string& childName) override
    {
        add(std::make_shared<MemoryDirectory>(childName));
    }

    void makeLink(const std::string& childName, const std::string& target) override
    {
        add(std::make_shared<Link>(childName, target));
    }

    void removeDirectory(const std::string& childName) override
    {
        erase(childName);
    }

    void removeLink(const std::string& childName) override
    {
        erase(childName);
    }

private:
    void erase(const std::string& childName)
    {
        std::scoped_lock lock(mutex);
        nodes.erase(childName);
    }

    std::mutex mutex;
    std::map<std::string, NodePtr> nodes;
};

inline std::shared_ptr<MemoryDirectory> makeTree()
{
    auto root = std::make_shared<MemoryDirectory>("");
    root->add(std::make_shared<MemoryFile>("value", "Sine\n", true));
    root->add(std::make_shared<MemoryFile>("fixed", "42\n", false));
    root->add(std::make_shared<MemoryFile>("big", std::string(200'000, 'x'), false));
    root->add(std::make_shared<Link>("link", "many/file7"));
    auto many = std::make_shared<MemoryDirectory>("many");
    for (int i = 0; i < 1000; ++i)
        many->add(std::make_shared<MemoryFile>("file" + std::to_string(i), std::to_string(i) + "\n", false));
    root->add(many);
    return root;
}

}
