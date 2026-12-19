#include <nfs/vfs.h>

#include <cerrno>

namespace daq::nfs
{

FsError::FsError(int code, const std::string& message)
    : std::runtime_error(message)
    , code(code)
{
}

Node::Node(std::string name)
    : name(std::move(name))
{
}

NodePtr Directory::find(const std::string& childName)
{
    for (auto& child : children())
        if (child->name == childName)
            return child;
    return nullptr;
}

bool Directory::isWritable() const
{
    return false;
}

void Directory::makeDirectory(const std::string&)
{
    throw FsError(EACCES, "Directories cannot be created here");
}

void Directory::removeDirectory(const std::string&)
{
    throw FsError(EACCES, "Directories cannot be removed here");
}

void Directory::makeLink(const std::string&, const std::string&)
{
    throw FsError(EACCES, "Links cannot be created here");
}

void Directory::removeLink(const std::string&)
{
    throw FsError(EACCES, "Files cannot be removed here");
}

bool TextFile::isWritable() const
{
    return false;
}

void TextFile::write(const std::string&)
{
    throw FsError(EACCES, "The file is read-only");
}

Link::Link(std::string name, std::string target)
    : Node(std::move(name))
    , target(std::move(target))
{
}

std::vector<std::string> splitPath(std::string_view path)
{
    std::vector<std::string> parts;
    while (!path.empty())
    {
        const auto end = path.find('/');
        if (const auto part = path.substr(0, end); !part.empty())
            parts.emplace_back(part);
        if (end == std::string_view::npos)
            break;
        path.remove_prefix(end + 1);
    }
    return parts;
}

NodePtr resolve(const NodePtr& root, std::string_view path)
{
    NodePtr node = root;
    for (const auto& part : splitPath(path))
    {
        const auto directory = std::dynamic_pointer_cast<Directory>(node);
        node = directory ? directory->find(part) : nullptr;
        if (!node)
            throw FsError(ENOENT, "No such file: " + std::string(path));
    }
    return node;
}

}
