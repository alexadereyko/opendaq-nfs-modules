/*
 * Values as text: numbers in the shortest form that reads back the same, times in ISO 8601.
 */
#pragma once
#include <coretypes/coretypes.h>
#include <nfs_server_module/common.h>
#include <string>

BEGIN_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE

void appendNumber(std::string& text, double value);
void appendNumber(std::string& text, int64_t value);
void appendTime(std::string& text, int64_t unixNs);  // 2026-12-19T09:02:14.291555840

std::string toText(const BaseObjectPtr& value);
std::string toJsonString(const std::string& text);  // with the quotes

END_NAMESPACE_OPENDAQ_NFS_SERVER_MODULE
