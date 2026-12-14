#ifndef _HPP_ONLINE_UDP_P2P_TRANSPORT
#define _HPP_ONLINE_UDP_P2P_TRANSPORT

#include <cstdint>
#include <mutex>
#include <string>

namespace online {

class UdpP2PTransport {
public:
  UdpP2PTransport() = default;
  ~UdpP2PTransport();

  bool Initialize(int preferredPort);
  void Shutdown();

  bool IsInitialized() const { return initialized_; }
  int GetBoundPort() const { return boundPort_; }
  std::string GetLocalEndpoint() const;

  void SetRemoteEndpoint(const std::string& ipPort);
  void ClearRemoteEndpoint();
  bool HasRemoteEndpoint() const;

  bool Send(const void* data, size_t len);
  int Receive(void* buf, size_t maxLen, std::string& outFrom);

private:
  bool initialized_ = false;
  bool wsaStarted_ = false;
  intptr_t sockFd_ = -1;
  int boundPort_ = 0;
  std::string localIp_ = "127.0.0.1";
  std::string remoteIp_;
  int remotePort_ = 0;
  mutable std::mutex mutex_;
};

}  // namespace online

#endif
