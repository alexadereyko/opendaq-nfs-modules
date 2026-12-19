#include <nfs_server_module/sample_logs.h>

#include <cerrno>
#include <vector>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

using namespace std::chrono_literals;

static constexpr size_t MaxSize = 64 << 20;
static constexpr size_t MaxLogs = 32;
static constexpr auto PollInterval = 10ms;
static constexpr auto FirstSamplesTimeout = 200ms;  // macOS with `soft` gives a request up after about 400 ms
static constexpr auto IdleTimeout = 30s;

static int64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

SampleLogs::SampleLogs(std::shared_ptr<nfs::TreeLock> treeLock, Log log)
    : treeLock(std::move(treeLock))
    , log(std::move(log))
    , createdNs(nowNs())
    , thread(&SampleLogs::collect, this)
{
}

SampleLogs::~SampleLogs()
{
    stop();
}

void SampleLogs::stop()
{
    {
        std::scoped_lock lock(mutex);
        stopping = true;
    }
    changed.notify_all();
    if (thread.joinable())
        thread.join();
    std::scoped_lock lock(mutex);
    entries.clear();
}

SampleLogs::EntryPtr SampleLogs::findUsed(const std::string& key)
{
    const auto found = entries.find(key);
    if (found == entries.end())
        return nullptr;
    found->second->usedAt = std::chrono::steady_clock::now();
    return found->second;
}

void SampleLogs::open(const std::string& key, const SourceFactory& createSource)
{
    std::unique_lock lock(mutex);
    if (findUsed(key))
        return;
    if (stopping || entries.size() >= MaxLogs)
        throw nfs::FsError(EIO, "Too many signals are being read");
    lock.unlock();
    auto source = createSource();  // calls openDAQ, so without the mutex
    lock.lock();
    if (!findUsed(key))
        entries[key] = std::make_shared<Entry>(Entry{createSource, std::move(source), {}, nowNs(), std::chrono::steady_clock::now()});
}

void SampleLogs::waitForData(const std::string& key)
{
    std::unique_lock lock(mutex);
    if (const auto entry = findUsed(key))
        changed.wait_for(lock, FirstSamplesTimeout, [&] { return stopping || !entry->text.empty(); });
}

nfs::GrowingFile::State SampleLogs::state(const std::string& key)
{
    std::scoped_lock lock(mutex);
    if (const auto entry = findUsed(key))
        return {entry->text.size(), entry->changedNs};
    return {0, createdNs};
}

std::string SampleLogs::read(const std::string& key, uint64_t offset, uint32_t count)
{
    std::scoped_lock lock(mutex);
    const auto entry = findUsed(key);
    return entry && offset < entry->text.size() ? entry->text.substr(offset, count) : "";
}

void SampleLogs::collect()
{
    std::unique_lock lock(mutex);
    while (!stopping)
    {
        std::vector<EntryPtr> idle;  // destroyed without the lock
        std::vector<EntryPtr> active;
        for (auto it = entries.begin(); it != entries.end();)
        {
            const bool used = std::chrono::steady_clock::now() - it->second->usedAt < IdleTimeout;
            (used ? active : idle).push_back(it->second);
            it = used ? std::next(it) : entries.erase(it);
        }

        lock.unlock();
        if (!idle.empty())
        {
            const auto use = treeLock->use();  // disconnects from the signals
            idle.clear();
        }
        std::vector<std::string> texts(active.size());
        for (size_t i = 0; i < active.size(); ++i)
        {
            try
            {
                active[i]->source->readInto(texts[i]);
            }
            catch (const std::exception& e)
            {
                log(std::string("Reading samples failed: ") + e.what());
            }
        }
        lock.lock();

        for (size_t i = 0; i < active.size(); ++i)
        {
            if (texts[i].empty())
                continue;
            if (active[i]->text.size() + texts[i].size() > MaxSize)
                active[i]->text.clear();
            active[i]->text.append(texts[i]);
            active[i]->changedNs = nowNs();
        }
        changed.notify_all();
        active.clear();
        if (!stopping)
            changed.wait_for(lock, PollInterval, [this] { return stopping; });
    }
}

SampleFile::SampleFile(std::string name, std::shared_ptr<SampleLogs> logs, std::string key, SampleLogs::SourceFactory createSource)
    : GrowingFile(std::move(name))
    , logs(std::move(logs))
    , key(std::move(key))
    , createSource(std::move(createSource))
{
}

void SampleFile::open()
{
    logs->open(key, createSource);
}

void SampleFile::waitForData()
{
    logs->waitForData(key);
}

nfs::GrowingFile::State SampleFile::state()
{
    return logs->state(key);
}

std::string SampleFile::read(uint64_t offset, uint32_t count)
{
    return logs->read(key, offset, count);
}

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
