// Fuzzes dynolog's IPC-fabric handling of libkineto client messages: IPCMonitor::processMsg
// ("ctxt" registerLibkinetoContext and "req" getLibkinetoOnDemandRequest, feeding
// LibkinetoConfigManager). A client endpoint sends the fuzzed message over the real abstract unix
// datagram socket; the monitor receives it through FabricManager::recv()/retrieve_msg() as
// IPCMonitor::loop does, and processMsg runs on it. Replies go back to the client, which drains them.
//
// Messages are built the way libkineto's client builds them (Message::constructMessage over the
// LibkinetoContext / LibkinetoRequest structs, pids appended as a flexible array), so
// metadata.size always matches the struct the handler casts the buffer to. Handing processMsg a
// payload shorter than that struct would only exercise an unchecked-size read, not a protocol path.
//
// Input: byte 0 picks the message type (0 "ctxt", 1 "req", otherwise an unknown type); then
//   ctxt: gpu(int32) pid(int32) jobid(int64), missing bytes read as 0;
//   req:  type(int32) jobid(int64), the remaining bytes are the pid array (n = whole int32s).
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include <memory>
#include <string>
#include <utility>

#include <glog/logging.h>

#include "dynolog/src/ipcfabric/FabricManager.h"
#include "dynolog/src/tracing/IPCMonitor.h"

namespace {
std::unique_ptr<dynolog::tracing::IPCMonitor> monitor;
std::unique_ptr<dynolog::ipcfabric::FabricManager> client;
constexpr const char* kMonitorName = "dynolog_fuzz_monitor";
constexpr const char* kClientName = "dynolog_fuzz_client";
} // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  google::InitGoogleLogging("fuzz_ipc");
  FLAGS_logtostderr = false;
  FLAGS_minloglevel = 3;
  monitor = std::make_unique<dynolog::tracing::IPCMonitor>(kMonitorName);
  client = dynolog::ipcfabric::FabricManager::factory(kClientName);
  return 0;
}

namespace {
template <class T>
T take(const uint8_t*& p, const uint8_t* end) {
  T v{};
  size_t n = static_cast<size_t>(end - p) < sizeof(T) ? static_cast<size_t>(end - p) : sizeof(T);
  memcpy(&v, p, n);
  p += n;
  return v;
}
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  using dynolog::ipcfabric::LibkinetoContext;
  using dynolog::ipcfabric::LibkinetoRequest;
  using dynolog::ipcfabric::Message;
  if (size < 1) {
    return -1; // no type byte
  }
  const uint8_t* p = data + 1;
  const uint8_t* end = data + size;
  std::unique_ptr<Message> msg;
  switch (data[0] % 3) {
    case 0: {
      LibkinetoContext ctxt{};
      ctxt.gpu = take<int32_t>(p, end);
      ctxt.pid = take<int32_t>(p, end);
      ctxt.jobid = take<int64_t>(p, end);
      msg = Message::constructMessage<LibkinetoContext>(ctxt, "ctxt");
      break;
    }
    case 1: {
      const int32_t type = take<int32_t>(p, end);
      const int64_t jobid = take<int64_t>(p, end);
      const int n = static_cast<int>((end - p) / sizeof(int32_t));
      std::vector<unsigned char> buf(sizeof(LibkinetoRequest) + n * sizeof(int32_t));
      auto* req = reinterpret_cast<LibkinetoRequest*>(buf.data());
      req->type = type;
      req->n = n;
      req->jobid = jobid;
      memcpy(buf.data() + sizeof(LibkinetoRequest), p, n * sizeof(int32_t));
      msg = Message::constructMessage<LibkinetoRequest, int32_t>(*req, "req", n);
      break;
    }
    default:
      msg = Message::constructMessage<std::string>(
          std::string(reinterpret_cast<const char*>(p), end - p), "other");
  }
  if (!client || !monitor->ipc_manager_ ||
      !client->sync_send(*msg, kMonitorName, 1, 100)) {
    return 0;
  }
  if (monitor->ipc_manager_->recv()) {
    monitor->processMsg(monitor->ipc_manager_->retrieve_msg());
  }
  while (client->recv()) {
    client->retrieve_msg();
  }
  return 0;
}
