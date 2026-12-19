#include <gtest/gtest.h>
#include <opendaq/opendaq.h>

using namespace daq;

class NfsServerModuleTest : public testing::Test
{
protected:
    static InstancePtr createInstance()
    {
        return InstanceBuilder().addModulePath(CORE_MODULES_DIR).addModulePath(NFS_MODULE_DIR).build();
    }

    static PropertyObjectPtr anyPort(const InstancePtr& instance)
    {
        auto config = instance.getAvailableServerTypes().get("OpenDAQNFS").createDefaultConfig();
        config.setPropertyValue("Port", 0);
        return config;
    }
};

TEST_F(NfsServerModuleTest, ServerTypeIsAvailable)
{
    const auto instance = createInstance();
    ASSERT_TRUE(instance.getAvailableServerTypes().hasKey("OpenDAQNFS"));
    const auto config = instance.getAvailableServerTypes().get("OpenDAQNFS").createDefaultConfig();
    EXPECT_EQ(config.getPropertyValue("Port"), 20490);
    EXPECT_EQ(config.getPropertyValue("BindAddress"), "127.0.0.1");
}

TEST_F(NfsServerModuleTest, ServerIsAddedAndRemoved)
{
    const auto instance = createInstance();
    const auto server = instance.addServer("OpenDAQNFS", anyPort(instance));
    EXPECT_EQ(instance.getServers().getCount(), 1u);
    instance.removeServer(server);
    EXPECT_EQ(instance.getServers().getCount(), 0u);
    instance.addServer("OpenDAQNFS", anyPort(instance));  // destroyed with the instance
}
