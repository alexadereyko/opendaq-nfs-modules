#include <nfs/nfs_program.h>

#include <algorithm>
#include <cerrno>
#include <optional>

namespace daq::nfs
{

namespace
{
constexpr uint32_t StatusNotSupported = 10004;
constexpr uint32_t StatusServerFault = 10006;

constexpr size_t MaxHandle = 64;
constexpr size_t MaxName = 255;
constexpr size_t MaxPath = 1024;
constexpr size_t MaxText = 1 << 20;
constexpr uint32_t BlockSize = 65536;

// A text file is computed once for a GETATTR and the READ after it, so that its size and its content agree
constexpr auto TextLifetime = std::chrono::milliseconds(200);

enum FileType : uint32_t { RegularType = 1, DirectoryType = 2, LinkType = 5 };
enum Access : uint32_t { AccessRead = 1, AccessLookup = 2, AccessModify = 4, AccessExtend = 8, AccessDelete = 16, AccessExecute = 32 };

uint32_t statusOf(int code)
{
    switch (code)
    {
        case EPERM:
            return 1;
        case ENOENT:
            return 2;
        case EIO:
            return 5;
        case EACCES:
            return 13;
        case EEXIST:
            return 17;
        case ENOTDIR:
            return 20;
        case EISDIR:
            return 21;
        case EINVAL:
            return 22;
        case EROFS:
            return 30;
        case ENAMETOOLONG:
            return 63;
        case ENOTEMPTY:
            return 66;
        case ESTALE:
            return 70;
        case EOPNOTSUPP:
            return StatusNotSupported;
        default:
            return 5;
    }
}

int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string childPath(const std::string& parent, const std::string& name)
{
    return parent == "/" ? "/" + name : parent + "/" + name;
}

template <typename T>
T& as(const NodePtr& node, int errorCode)
{
    if (auto* const typed = dynamic_cast<T*>(node.get()))
        return *typed;
    throw FsError(errorCode, "'" + node->name + "' is of another kind");
}

bool isWritable(Node& node)
{
    if (const auto* const directory = dynamic_cast<Directory*>(&node))
        return directory->isWritable();
    if (const auto* const text = dynamic_cast<TextFile*>(&node))
        return text->isWritable();
    return false;
}

// sattr3; of all the attributes only the size means something here
std::optional<uint64_t> readNewSize(XdrReader& arguments)
{
    for (int i = 0; i < 3; ++i)  // mode, uid, gid
        if (arguments.boolean())
            arguments.u32();
    std::optional<uint64_t> size;
    if (arguments.boolean())
        size = arguments.u64();
    for (int i = 0; i < 2; ++i)  // atime, mtime
        if (arguments.u32() == 2)
            arguments.u64();
    return size;
}

std::vector<NodePtr> sortedChildren(Directory& directory)
{
    auto children = directory.children();
    std::sort(children.begin(), children.end(), [](const auto& a, const auto& b) { return a->name < b->name; });
    return children;
}

// Remembers the content and moves the modification time if it differs; the inode's mutex is held
void remember(Inode& inode, std::string content)
{
    if (inode.changedNs == 0 || inode.content != content)
        inode.changedNs = nowNs();
    inode.content = std::move(content);
    inode.readAt = std::chrono::steady_clock::now();
}

}

NfsProgram::NfsProgram(NodePtr root, std::shared_ptr<InodeTable> inodes, std::shared_ptr<TreeLock> treeLock, RpcServer::Log log)
    : root(std::move(root))
    , inodes(std::move(inodes))
    , treeLock(std::move(treeLock))
    , log(std::move(log))
{
}

const NfsProgram::ProcedureInfo* NfsProgram::procedureInfo(uint32_t number)
{
    constexpr size_t None = 0, Attributes = 4, Change = 8;
    // WRITE changes the tree too: a property may be the number of channels
    static const ProcedureInfo procedures[] = {
        {"NULL", nullptr, None},
        {"GETATTR", &NfsProgram::getAttributes, None},
        {"SETATTR", &NfsProgram::setAttributes, Change},
        {"LOOKUP", &NfsProgram::lookup, Attributes},
        {"ACCESS", &NfsProgram::access, Attributes, Lock::Own},
        {"READLINK", &NfsProgram::readLink, Attributes},
        {"READ", &NfsProgram::read, Attributes},
        {"WRITE", &NfsProgram::write, Change, Lock::Change},
        {"CREATE", &NfsProgram::create, Change},
        {"MKDIR", &NfsProgram::makeDirectory, Change, Lock::Change},
        {"SYMLINK", &NfsProgram::makeSymlink, Change, Lock::Change},
        {"MKNOD", &NfsProgram::unsupported, Change},
        {"REMOVE", &NfsProgram::remove, Change, Lock::Change},
        {"RMDIR", &NfsProgram::removeDirectory, Change, Lock::Change},
        {"RENAME", &NfsProgram::unsupported, Change + Change},
        {"LINK", &NfsProgram::unsupported, Attributes + Change},
        {"READDIR", &NfsProgram::readDirectory, Attributes},
        {"READDIRPLUS", &NfsProgram::readDirectoryPlus, Attributes},
        {"FSSTAT", &NfsProgram::fsStat, Attributes},
        {"FSINFO", &NfsProgram::fsInfo, Attributes},
        {"PATHCONF", &NfsProgram::pathConf, Attributes},
        {"COMMIT", &NfsProgram::commit, Change},
    };
    return number < std::size(procedures) ? &procedures[number] : nullptr;
}

std::string NfsProgram::call(RpcCall& request)
{
    const auto* const procedure = procedureInfo(request.procedure);
    if (!procedure)
        throw UnknownProcedure();
    if (!procedure->handler)
        return {};

    uint32_t status = StatusServerFault;
    try
    {
        std::shared_lock<std::shared_mutex> use;
        std::unique_lock<std::shared_mutex> change;
        if (procedure->lock == Lock::Use)
            use = treeLock->use();
        else if (procedure->lock == Lock::Change)
            change = treeLock->change();

        XdrWriter reply;
        reply.u32(0);
        (this->*procedure->handler)(request, reply);
        return reply.take();
    }
    catch (const XdrError&)
    {
        throw;
    }
    catch (const FsError& e)
    {
        status = statusOf(e.code);
        if (e.code != ENOENT && e.code != ESTALE)  // both are everyday answers
            log(std::string(procedure->name) + ": " + e.what());
    }
    catch (const std::exception& e)
    {
        log(std::string(procedure->name) + " failed: " + e.what());
    }
    return XdrWriter().u32(status).raw(std::string(procedure->failureSize, '\0')).take();
}

// --- arguments ---

NfsProgram::File NfsProgram::fileArgument(RpcCall& call)
{
    const auto inode = inodes->byHandle(call.arguments.opaque(MaxHandle));
    try
    {
        return {inode, resolve(root, inode->path)};
    }
    catch (const FsError& e)
    {
        if (e.code == ENOENT)
            throw FsError(ESTALE, e.what());  // the component behind the handle is gone
        throw;
    }
}

std::pair<NfsProgram::File, std::string> NfsProgram::entryArgument(RpcCall& call)
{
    auto parent = fileArgument(call);
    std::string name(call.arguments.opaque(MaxPath));
    as<Directory>(parent.node, ENOTDIR);
    if (name.size() > MaxName)
        throw FsError(ENAMETOOLONG, "The name is too long");
    if (name.empty() || name.find('/') != std::string::npos || name.find('\0') != std::string::npos)
        throw FsError(EINVAL, "Not a file name");
    return {std::move(parent), std::move(name)};
}

NfsProgram::File NfsProgram::child(const File& parent, const std::string& name)
{
    auto node = as<Directory>(parent.node, ENOTDIR).find(name);
    if (!node)
        throw FsError(ENOENT, "No such file: " + name);
    return {inodes->byPath(childPath(parent.inode->path, name)), std::move(node)};
}

// --- attributes ---

std::string NfsProgram::textOf(Inode& inode, TextFile& file)
{
    std::scoped_lock lock(inode.mutex);
    const bool isFresh = std::chrono::steady_clock::now() - inode.readAt < TextLifetime && inode.revision == revision;
    if (inode.changedNs == 0 || !isFresh)
    {
        inode.revision = revision;
        remember(inode, file.content());
    }
    return inode.content;
}

void NfsProgram::writeAttributes(const RpcCall& call, XdrWriter& reply, const File& file)
{
    auto& inode = *file.inode;
    auto& node = *file.node;

    uint32_t type = RegularType;
    uint32_t mode = isWritable(node) ? 0644 : 0444;
    uint64_t size = 0;
    int64_t changedNs = 0;

    if (auto* const directory = dynamic_cast<Directory*>(&node))
    {
        type = DirectoryType;
        mode = isWritable(node) ? 0755 : 0555;
        std::string names;
        for (const auto& item : sortedChildren(*directory))
            names.append(item->name).push_back('/');
        std::scoped_lock lock(inode.mutex);
        remember(inode, std::move(names));
        size = BlockSize;
        changedNs = inode.changedNs;
    }
    else if (auto* const text = dynamic_cast<TextFile*>(&node))
    {
        size = textOf(inode, *text).size();
        std::scoped_lock lock(inode.mutex);
        changedNs = inode.changedNs;
    }
    else if (auto* const growing = dynamic_cast<GrowingFile*>(&node))
    {
        const auto state = growing->state();
        size = state.size;
        changedNs = state.changedNs;
    }
    else if (const auto* const link = dynamic_cast<Link*>(&node))
    {
        type = LinkType;
        mode = 0777;
        size = link->target.size();
        std::scoped_lock lock(inode.mutex);
        remember(inode, link->target);
        changedNs = inode.changedNs;
    }

    reply.u32(type).u32(mode).u32(type == DirectoryType ? 2 : 1);
    reply.u32(call.uid).u32(call.gid);  // everything belongs to whoever asks
    reply.u64(size).u64(size);
    reply.u32(0).u32(0);  // rdev
    reply.u64(1).u64(inode.id);
    for (int i = 0; i < 3; ++i)  // atime, mtime, ctime
        reply.u32(static_cast<uint32_t>(changedNs / 1'000'000'000)).u32(static_cast<uint32_t>(changedNs % 1'000'000'000));
}

void NfsProgram::writePostAttributes(const RpcCall& call, XdrWriter& reply, const File& file)
{
    reply.boolean(true);
    writeAttributes(call, reply, file);
}

void NfsProgram::writeChange(const RpcCall& call, XdrWriter& reply, const File& file)
{
    reply.boolean(false);  // the attributes before the change are not tracked
    writePostAttributes(call, reply, file);
}

void NfsProgram::getAttributes(RpcCall& call, XdrWriter& reply)
{
    writeAttributes(call, reply, fileArgument(call));
}

// `echo x > file` truncates first; the new value arrives with the WRITE
void NfsProgram::setAttributes(RpcCall& call, XdrWriter& reply)
{
    const auto file = fileArgument(call);
    const auto newSize = readNewSize(call.arguments);
    if (newSize)
    {
        if (!isWritable(*file.node) || dynamic_cast<Directory*>(file.node.get()))
            throw FsError(EACCES, "The file is read-only");
        std::scoped_lock lock(file.inode->mutex);
        file.inode->pendingWrite.clear();
    }
    writeChange(call, reply, file);
}

void NfsProgram::access(RpcCall& call, XdrWriter& reply)
{
    auto lock = treeLock->use();
    const auto file = fileArgument(call);
    const uint32_t wanted = call.arguments.u32();

    uint32_t granted = AccessRead;
    if (dynamic_cast<Directory*>(file.node.get()))
        granted |= AccessLookup | AccessExecute;
    if (isWritable(*file.node))
        granted |= AccessModify | AccessExtend | AccessDelete;

    // The closest thing to open() in NFS v3
    if (auto* const growing = dynamic_cast<GrowingFile*>(file.node.get()); growing && (wanted & AccessRead))
    {
        growing->open();
        lock.unlock();
        growing->waitForData();
        lock = treeLock->use();
    }

    writePostAttributes(call, reply, file);
    reply.u32(wanted & granted);
}

// --- reading ---

void NfsProgram::lookup(RpcCall& call, XdrWriter& reply)
{
    const auto parent = fileArgument(call);
    const std::string name(call.arguments.opaque(MaxPath));
    as<Directory>(parent.node, ENOTDIR);

    File found = parent;
    if (name == "..")
    {
        const auto& path = parent.inode->path;
        const auto slash = path.rfind('/');
        const auto upper = slash == 0 ? "/" : path.substr(0, slash);
        found = {inodes->byPath(upper), resolve(root, upper)};
    }
    else if (name != ".")
    {
        found = child(parent, name);
    }

    reply.opaque(inodes->handleOf(*found.inode));
    writePostAttributes(call, reply, found);
    writePostAttributes(call, reply, parent);
}

void NfsProgram::readLink(RpcCall& call, XdrWriter& reply)
{
    const auto file = fileArgument(call);
    const auto& link = as<Link>(file.node, EINVAL);
    writePostAttributes(call, reply, file);
    reply.opaque(link.target);
}

void NfsProgram::read(RpcCall& call, XdrWriter& reply)
{
    const auto file = fileArgument(call);
    const uint64_t offset = call.arguments.u64();
    const uint32_t count = std::min(call.arguments.u32(), BlockSize);

    std::string data;
    bool end = false;
    if (auto* const growing = dynamic_cast<GrowingFile*>(file.node.get()))
    {
        data = growing->read(offset, count);
        end = data.size() < count;
    }
    else if (dynamic_cast<Directory*>(file.node.get()))
    {
        throw FsError(EISDIR, "'" + file.node->name + "' is a directory");
    }
    else
    {
        const auto text = textOf(*file.inode, as<TextFile>(file.node, EINVAL));
        if (offset < text.size())
            data = text.substr(offset, count);
        end = offset + data.size() >= text.size();
    }

    writePostAttributes(call, reply, file);
    reply.u32(static_cast<uint32_t>(data.size())).boolean(end).opaque(data);
}

void NfsProgram::readDirectory(RpcCall& call, XdrWriter& reply)
{
    listDirectory(call, reply, false);
}

void NfsProgram::readDirectoryPlus(RpcCall& call, XdrWriter& reply)
{
    listDirectory(call, reply, true);
}

void NfsProgram::listDirectory(RpcCall& call, XdrWriter& reply, bool plus)
{
    const auto file = fileArgument(call);
    const uint64_t cookie = call.arguments.u64();  // the number of entries already sent
    call.arguments.fixed(8);                       // cookie verifier
    if (plus)
        call.arguments.u32();  // the limit for names only
    const size_t limit = std::min<size_t>(call.arguments.u32(), BlockSize);

    const auto children = sortedChildren(as<Directory>(file.node, ENOTDIR));
    writePostAttributes(call, reply, file);
    reply.fixed(std::string(8, '\0'));

    size_t index = cookie;
    for (; index < children.size(); ++index)
    {
        const auto& item = children[index];
        const File entry{inodes->byPath(childPath(file.inode->path, item->name)), item};
        XdrWriter encoded;
        encoded.boolean(true).u64(entry.inode->id).opaque(item->name).u64(index + 1);
        if (plus)
        {
            try
            {
                XdrWriter attributes;
                writePostAttributes(call, attributes, entry);
                encoded.raw(attributes.take()).boolean(true).opaque(inodes->handleOf(*entry.inode));
            }
            catch (const std::exception& e)
            {
                log("'" + entry.inode->path + "' has no attributes: " + e.what());
                encoded.boolean(false).boolean(false);
            }
        }
        if (reply.size() + encoded.size() + 8 > limit)
            break;
        reply.raw(encoded.take());
    }
    if (index == cookie && index < children.size())
        throw FsError(EINVAL, "The reply limit is too small for one entry");
    reply.boolean(false).boolean(index >= children.size());
}

// --- writing ---

void NfsProgram::write(RpcCall& call, XdrWriter& reply)
{
    const auto file = fileArgument(call);
    const uint64_t offset = call.arguments.u64();
    call.arguments.u32();  // count, the same as the length of the data
    call.arguments.u32();  // stability: every write is applied at once
    const auto data = call.arguments.opaque(BlockSize);
    auto& text = as<TextFile>(file.node, EACCES);
    if (!text.isWritable())
        throw FsError(EACCES, "'" + text.name + "' is read-only");

    {
        // A value longer than a block comes in parts and is applied as a whole each time
        std::scoped_lock lock(file.inode->mutex);
        auto& pending = file.inode->pendingWrite;
        if (offset > pending.size() || offset + data.size() > MaxText)
            throw FsError(EINVAL, "The file can only be written from the beginning, as a whole");
        pending.resize(offset);
        pending.append(data);
        text.write(pending);
        ++revision;
    }

    writeChange(call, reply, file);
    reply.u32(static_cast<uint32_t>(data.size())).u32(2).fixed(std::string(8, '\0'));  // FILE_SYNC, write verifier
}

void NfsProgram::commit(RpcCall& call, XdrWriter& reply)
{
    writeChange(call, reply, fileArgument(call));
    reply.fixed(std::string(8, '\0'));
}

// The tree decides which files exist: only opening an existing one succeeds
void NfsProgram::create(RpcCall& call, XdrWriter& reply)
{
    const auto [parent, name] = entryArgument(call);
    const bool mayExist = call.arguments.u32() == 0;
    const auto node = as<Directory>(parent.node, ENOTDIR).find(name);
    if (!node)
        throw FsError(EACCES, "Files cannot be created: " + name);
    if (!mayExist)
        throw FsError(EEXIST, "The file exists: " + name);
    replyCreated(call, reply, parent, name);
}

void NfsProgram::makeDirectory(RpcCall& call, XdrWriter& reply)
{
    const auto [parent, name] = entryArgument(call);
    auto& directory = as<Directory>(parent.node, ENOTDIR);
    if (directory.find(name))
        throw FsError(EEXIST, "The directory exists: " + name);
    directory.makeDirectory(name);
    ++revision;
    replyCreated(call, reply, parent, name);
}

void NfsProgram::makeSymlink(RpcCall& call, XdrWriter& reply)
{
    const auto [parent, name] = entryArgument(call);
    readNewSize(call.arguments);
    const std::string target(call.arguments.opaque(MaxPath));
    auto& directory = as<Directory>(parent.node, ENOTDIR);
    if (directory.find(name))
        throw FsError(EEXIST, "The file exists: " + name);
    directory.makeLink(name, target);
    ++revision;
    replyCreated(call, reply, parent, name);
}

void NfsProgram::replyCreated(const RpcCall& call, XdrWriter& reply, const File& parent, const std::string& name)
{
    const auto created = child(parent, name);
    reply.boolean(true).opaque(inodes->handleOf(*created.inode));
    writePostAttributes(call, reply, created);
    writeChange(call, reply, parent);
}

void NfsProgram::remove(RpcCall& call, XdrWriter& reply)
{
    const auto [parent, name] = entryArgument(call);
    if (dynamic_cast<Directory*>(child(parent, name).node.get()))
        throw FsError(EISDIR, "'" + name + "' is a directory");
    as<Directory>(parent.node, ENOTDIR).removeLink(name);
    ++revision;
    inodes->forget(childPath(parent.inode->path, name));
    writeChange(call, reply, parent);
}

void NfsProgram::removeDirectory(RpcCall& call, XdrWriter& reply)
{
    const auto [parent, name] = entryArgument(call);
    as<Directory>(child(parent, name).node, ENOTDIR);
    as<Directory>(parent.node, ENOTDIR).removeDirectory(name);
    ++revision;
    inodes->forget(childPath(parent.inode->path, name));
    writeChange(call, reply, parent);
}

void NfsProgram::unsupported(RpcCall&, XdrWriter&)
{
    throw FsError(EOPNOTSUPP, "Not supported");
}

// --- the file system as a whole ---

void NfsProgram::fsStat(RpcCall& call, XdrWriter& reply)
{
    writePostAttributes(call, reply, fileArgument(call));
    reply.u64(uint64_t{1} << 30).u64(0).u64(0);  // bytes: total, free, available
    reply.u64(uint64_t{1} << 20).u64(0).u64(0);  // files
    reply.u32(0);
}

void NfsProgram::fsInfo(RpcCall& call, XdrWriter& reply)
{
    constexpr uint32_t Symlinks = 2, Homogeneous = 8;
    writePostAttributes(call, reply, fileArgument(call));
    for (int i = 0; i < 2; ++i)  // reads, then writes: largest, preferred, multiple of
        reply.u32(BlockSize).u32(BlockSize).u32(4096);
    reply.u32(BlockSize);                 // directory listings
    reply.u64(uint64_t{1} << 62);         // largest file
    reply.u32(0).u32(1);                  // time resolution: 1 ns
    reply.u32(Symlinks | Homogeneous);
}

void NfsProgram::pathConf(RpcCall& call, XdrWriter& reply)
{
    writePostAttributes(call, reply, fileArgument(call));
    reply.u32(1).u32(MaxName);
    reply.boolean(true).boolean(true).boolean(false).boolean(true);  // long names fail, chown is restricted, case is kept
}

}
