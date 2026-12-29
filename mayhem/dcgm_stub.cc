#include "dynolog/src/gpumon/DcgmGroupInfo.h"

// The daemon runs without DCGM (no GPU) when the handler is built with a null group; these
// members are never reached in that configuration. They stand in for gpumon/DcgmGroupInfo.cpp,
// which needs the DCGM library and the k8s client.
namespace dynolog::gpumon {
DcgmGroupInfo::~DcgmGroupInfo() {}
bool DcgmGroupInfo::pauseProfiling(int) { return false; }
bool DcgmGroupInfo::resumeProfiling() { return false; }
} // namespace dynolog::gpumon

