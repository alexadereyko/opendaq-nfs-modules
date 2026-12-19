#include <gtest/gtest.h>
#include <nfs/mount_program.h>
#include <nfs/nfs_program.h>
#include "memory_tree.h"

#include <random>
#include <set>

using namespace daq::nfs;
using namespace daq::nfs::test;

class NfsProgramTest : public testing::Test
{
protected:
    enum { GetAttr = 1, Lookup = 3, Read = 6, Write = 7, Mkdir = 9, Symlink = 10, Remove = 12, Rmdir = 13, Rename = 14, ReadDir = 16, ReadDirPlus = 17 };

    std::string call(uint32_t procedure, const std::string& arguments)
    {
        XdrReader reader(arguments);
        RpcCall request{procedure, 501, 20, reader};
        return program.call(request);
    }

    uint32_t status(uint32_t procedure, const std::string& arguments)
    {
        const auto reply = call(procedure, arguments);
        return XdrReader(reply).u32();
    }

    std::string handle(const std::string& path)
    {
        return inodes->handleOf(*inodes->byPath(path));
    }

    std::string entry(const std::string& directory, const std::string& name)
    {
        return XdrWriter().opaque(handle(directory)).opaque(name).take();
    }

    uint32_t write(const std::string& path, uint64_t offset, const std::string& data)
    {
        return status(Write, XdrWriter().opaque(handle(path)).u64(offset).u32(uint32_t(data.size())).u32(2).opaque(data).take());
    }

    std::string read(const std::string& path, uint64_t offset, uint32_t count, bool& end)
    {
        const auto reply = call(Read, XdrWriter().opaque(handle(path)).u64(offset).u32(count).take());
        XdrReader reader(reply);
        EXPECT_EQ(reader.u32(), 0u);
        EXPECT_TRUE(reader.boolean());
        reader.fixed(84);
        reader.u32();
        end = reader.boolean();
        return std::string(reader.opaque(1 << 20));
    }

    std::shared_ptr<MemoryDirectory> tree = makeTree();
    std::shared_ptr<InodeTable> inodes = std::make_shared<InodeTable>();
    NfsProgram program{tree, inodes, std::make_shared<TreeLock>(), [](const std::string&) {}};
};

TEST_F(NfsProgramTest, MountGivesTheRoot)
{
    MountProgram mount(inodes);
    const auto arguments = XdrWriter().opaque("/").take();
    XdrReader reader(arguments);
    RpcCall request{1, 0, 0, reader};
    const auto reply = mount.call(request);
    XdrReader result(reply);
    EXPECT_EQ(result.u32(), 0u);
    EXPECT_EQ(result.opaque(64), handle("/"));
}

TEST_F(NfsProgramTest, ReadsInBlocks)
{
    bool end = false;
    std::string content;
    while (!end)
        content += read("/big", content.size(), 1 << 20, end);
    EXPECT_EQ(content, std::string(200'000, 'x'));
    EXPECT_EQ(read("/value", 100, 10, end), "");
    EXPECT_TRUE(end);
}

TEST_F(NfsProgramTest, WritesAndRejects)
{
    bool end = false;
    EXPECT_EQ(write("/value", 0, "Rect\n"), 0u);
    EXPECT_EQ(read("/value", 0, 100, end), "Rect\n");
    EXPECT_EQ(write("/value", 5, "more"), 0u);
    EXPECT_EQ(read("/value", 0, 100, end), "Rect\nmore");
    EXPECT_EQ(write("/value", 100, "gap"), 22u);
    EXPECT_EQ(write("/value", 0, "bad\n"), 22u);
    EXPECT_EQ(write("/fixed", 0, "1"), 13u);
}

TEST_F(NfsProgramTest, ListsLargeDirectoriesInParts)
{
    for (const uint32_t procedure : {ReadDir, ReadDirPlus})
    {
        std::set<std::string> names;
        uint64_t cookie = 0;
        bool end = false;
        int calls = 0;
        while (!end)
        {
            XdrWriter arguments;
            arguments.opaque(handle("/many")).u64(cookie).u64(0);
            if (procedure == ReadDirPlus)
                arguments.u32(1024);
            const auto reply = call(procedure, arguments.u32(4096).take());
            EXPECT_LE(reply.size(), 4096u);
            XdrReader reader(reply);
            ASSERT_EQ(reader.u32(), 0u);
            reader.fixed(4 + 84 + 8);
            while (reader.boolean())
            {
                reader.u64();
                EXPECT_TRUE(names.emplace(reader.opaque(255)).second);
                cookie = reader.u64();
                if (procedure == ReadDirPlus)
                {
                    reader.fixed(4 + 84 + 4);
                    reader.opaque(64);
                }
            }
            end = reader.boolean();
            ++calls;
        }
        EXPECT_EQ(names.size(), 1000u);
        EXPECT_GT(calls, 1);
    }
}

TEST_F(NfsProgramTest, ChangesTheTree)
{
    const auto noAttributes = std::string(24, '\0');
    EXPECT_EQ(status(Mkdir, entry("/", "new") + noAttributes), 0u);
    EXPECT_EQ(status(Mkdir, entry("/", "new") + noAttributes), 17u);
    EXPECT_EQ(status(Symlink, entry("/new", "to") + noAttributes + XdrWriter().opaque("../value").take()), 0u);
    const auto old = XdrWriter().opaque(handle("/new")).take();
    EXPECT_EQ(status(GetAttr, old), 0u);
    EXPECT_EQ(status(Remove, entry("/", "new")), 21u);
    EXPECT_EQ(status(Rmdir, entry("/", "new")), 0u);
    EXPECT_EQ(status(GetAttr, old), 70u);
    EXPECT_EQ(status(Lookup, entry("/", "new")), 2u);
}

TEST_F(NfsProgramTest, FailedRepliesKeepTheirShape)
{
    EXPECT_EQ(call(Rename, "").size(), 4u + 16);
    EXPECT_EQ(call(GetAttr, XdrWriter().opaque("nonsense").take()).size(), 4u);
    EXPECT_EQ(call(Lookup, entry("/", "missing")).size(), 4u + 4);
}

TEST_F(NfsProgramTest, SurvivesGarbageArguments)
{
    std::mt19937 random(1);
    for (int i = 0; i < 20'000; ++i)
    {
        XdrWriter arguments;
        if (i % 2)
            arguments.opaque(handle(i % 4 == 1 ? "/" : "/value"));
        std::string garbage(random() % 64, '\0');
        for (auto& byte : garbage)
            byte = static_cast<char>(random() % 4 ? 0 : random());
        try
        {
            call(1 + random() % 21, arguments.raw(garbage).take());
        }
        catch (const XdrError&)
        {
        }
    }
    EXPECT_EQ(status(GetAttr, XdrWriter().opaque(handle("/")).take()), 0u);
}
