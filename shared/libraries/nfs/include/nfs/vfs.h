/*
 * The file tree the NFS server publishes. Nodes are views: a directory computes its children on every listing and a file
 * its content on every read, so a live tree needs no synchronization. Nothing here knows about NFS or openDAQ.
 */
#pragma once
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace daq::nfs
{

// An operation refused by the tree; `code` is an errno value.
class FsError : public std::runtime_error
{
public:
    FsError(int code, const std::string& message);

    const int code;
};

class Node
{
public:
    explicit Node(std::string name);
    virtual ~Node() = default;

    const std::string name;
};

using NodePtr = std::shared_ptr<Node>;

class Directory : public Node
{
public:
    using Node::Node;

    virtual std::vector<NodePtr> children() = 0;
    virtual NodePtr find(const std::string& childName);  // nullptr if there is no such child

    // mkdir, rmdir, ln -s and rm; refused unless the directory overrides them
    virtual bool isWritable() const;
    virtual void makeDirectory(const std::string& childName);
    virtual void removeDirectory(const std::string& childName);
    virtual void makeLink(const std::string& childName, const std::string& target);
    virtual void removeLink(const std::string& childName);
};

// A small file whose whole content is computed at once.
class TextFile : public Node
{
public:
    using Node::Node;

    virtual std::string content() = 0;
    virtual bool isWritable() const;
    virtual void write(const std::string& text);
};

// A file that only grows, like a log: `tail -f` follows it, `cat` prints what there is and ends.
class GrowingFile : public Node
{
public:
    using Node::Node;

    struct State
    {
        uint64_t size = 0;
        int64_t changedNs = 0;  // since the Unix epoch
    };

    virtual void open() = 0;         // a client is about to read: start filling the file
    virtual void waitForData() = 0;  // a moment at most, so that the first read is not empty; runs in parallel to tree changes
    virtual State state() = 0;
    virtual std::string read(uint64_t offset, uint32_t count) = 0;
};

class Link : public Node
{
public:
    Link(std::string name, std::string target);

    const std::string target;
};

std::vector<std::string> splitPath(std::string_view path);

// Walks from `root` without following links; throws FsError(ENOENT) if a part is missing.
NodePtr resolve(const NodePtr& root, std::string_view path);

}
