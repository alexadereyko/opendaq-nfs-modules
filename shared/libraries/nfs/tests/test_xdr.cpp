#include <gtest/gtest.h>
#include <nfs/xdr.h>

using namespace daq::nfs;

TEST(XdrTest, RoundTrip)
{
    const auto bytes = XdrWriter().u32(0xFFFFFFFE).u64(0x0102030405060708).boolean(true).opaque("abcde").fixed("xy").take();
    ASSERT_EQ(bytes.size(), 4u + 8 + 4 + 4 + 8 + 4);

    XdrReader reader(bytes);
    EXPECT_EQ(reader.u32(), 0xFFFFFFFEu);
    EXPECT_EQ(reader.u64(), 0x0102030405060708u);
    EXPECT_TRUE(reader.boolean());
    EXPECT_EQ(reader.opaque(5), "abcde");
    EXPECT_EQ(reader.fixed(2), "xy");
    EXPECT_THROW(reader.u32(), XdrError);
}

TEST(XdrTest, RefusesLengthsBeyondTheData)
{
    const auto bytes = XdrWriter().u32(0xFFFFFFFF).take();
    EXPECT_THROW(XdrReader(bytes).opaque(1024), XdrError);
    EXPECT_THROW(XdrReader(bytes).opaque(SIZE_MAX), XdrError);
}
