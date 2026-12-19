/*
 * Signal data as growing files. A log starts when a client opens the file and keeps growing while somebody looks at it,
 * like the log of a service: `tail -f` shows the data live, `cat` prints what has been collected and ends. An unused log
 * is dropped; a log that reaches its limit starts over from an empty file, which `tail` handles as a truncation.
 */
#pragma once
#include <nfs/tree_lock.h>
#include <nfs/vfs.h>
#include <nfs_server_module/common.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

class SampleSource
{
public:
    virtual ~SampleSource() = default;

    virtual void readInto(std::string& text) = 0;  // appends what has arrived since the last call, does not wait
};

class SampleLogs
{
public:
    using SourceFactory = std::function<std::unique_ptr<SampleSource>()>;
    using Log = std::function<void(const std::string&)>;

    SampleLogs(std::shared_ptr<nfs::TreeLock> treeLock, Log log);
    ~SampleLogs();

    void stop();

    void open(const std::string& key, const SourceFactory& createSource);
    void waitForData(const std::string& key);
    nfs::GrowingFile::State state(const std::string& key);
    std::string read(const std::string& key, uint64_t offset, uint32_t count);

private:
    struct Entry
    {
        SourceFactory createSource;            // keeps the signals alive, so their addresses in the key stay unique
        std::unique_ptr<SampleSource> source;  // used by the collecting thread only
        std::string text;
        int64_t changedNs;
        std::chrono::steady_clock::time_point usedAt;
    };
    using EntryPtr = std::shared_ptr<Entry>;

    EntryPtr findUsed(const std::string& key);  // `mutex` is held
    void collect();

    const std::shared_ptr<nfs::TreeLock> treeLock;  // taken before `mutex`
    const Log log;
    const int64_t createdNs;
    std::mutex mutex;
    std::condition_variable changed;
    std::map<std::string, EntryPtr> entries;
    bool stopping = false;
    std::thread thread;
};

class SampleFile final : public nfs::GrowingFile
{
public:
    SampleFile(std::string name, std::shared_ptr<SampleLogs> logs, std::string key, SampleLogs::SourceFactory createSource);

    void open() override;
    void waitForData() override;
    State state() override;
    std::string read(uint64_t offset, uint32_t count) override;

private:
    const std::shared_ptr<SampleLogs> logs;
    const std::string key;
    const SampleLogs::SourceFactory createSource;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
