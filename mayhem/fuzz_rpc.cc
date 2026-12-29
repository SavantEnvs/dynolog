// Fuzzes dynolog's JSON-over-TCP RPC request handler: SimpleJsonServer::processOneImpl, which
// parses a request and dispatches getStatus / getVersion / setKinetOnDemandRequest / dcgmProf*.
// The bytes are one request exactly as the server's socket loop hands it over.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <gflags/gflags.h>
#include <glog/logging.h>

#include "dynolog/src/ServiceHandler.h"
#include "dynolog/src/rpc/SimpleJsonServerInl.h"

namespace {
// The base-class constructor binds a listening socket on an ephemeral port; it is never accepted on,
// processOneImpl is called directly, as SimpleJsonServerBase::processOne does after reading a request.
std::unique_ptr<dynolog::SimpleJsonServer<dynolog::ServiceHandler>> server;
} // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  google::InitGoogleLogging("fuzz_rpc");
  FLAGS_logtostderr = false;
  FLAGS_minloglevel = 3; // the handler logs every malformed request at ERROR
  auto handler = std::make_shared<dynolog::ServiceHandler>(nullptr);
  server = std::make_unique<dynolog::SimpleJsonServer<dynolog::ServiceHandler>>(
      handler, 0, "::1");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  server->processOneImpl(std::string(reinterpret_cast<const char*>(data), size));
  return 0;
}
