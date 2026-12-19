#pragma once
#include <coreobjects/property_object_ptr.h>
#include <nfs/vfs.h>
#include <nfs_server_module/common.h>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

// The visible properties of an object: a file for each value, a directory for each nested object.
class PropertiesDirectory final : public nfs::Directory
{
public:
    PropertiesDirectory(std::string name, PropertyObjectPtr object);

    std::vector<nfs::NodePtr> children() override;

private:
    const PropertyObjectPtr object;
};

// One value. Selection properties are read and written by the name of the choice, its number is accepted too.
class PropertyFile final : public nfs::TextFile
{
public:
    PropertyFile(PropertyObjectPtr object, PropertyPtr property);

    std::string content() override;
    bool isWritable() const override;
    void write(const std::string& text) override;

private:
    BaseObjectPtr parse(const std::string& text) const;

    const PropertyObjectPtr object;
    const PropertyPtr property;
};

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
