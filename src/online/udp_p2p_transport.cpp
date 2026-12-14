#include "udp_p2p_transport.hpp"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <winsock2.h>
#include <ws2tcpip.h>
// clang-format on
#elif defined(__EMSCRIPTEN__)
// Browser Web builds rely exclusively on WebRTC DataChannels + Firebase signaling.
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace online {

namespace {

#ifndef __EMSCRIPTEN__
#ifdef _WIN32
inline SOCKET AsSocket(intptr_t fd) {
  return static_cast<SOCKET>(fd);
}
#else
inline int AsSocket(intptr_t fd) {
  return static_cast<int>(fd);
}
#endif

std::string DiscoverLocalIpv4() {
  intptr_t probe = static_cast<intptr_t>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
  if (probe < 0)
    return "127.0.0.1";

  sockaddr_in remote{};
  remote.sin_family = AF_INET;
  remote.sin_port = htons(53);
  inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);

  std::string result = "127.0.0.1";
  if (connect(AsSocket(probe), reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == 0) {
    sockaddr_in local{};
    socklen_t len = sizeof(local);
    if (getsockname(AsSocket(probe), reinterpret_cast<sockaddr*>(&local), &len) == 0) {
      char buf[INET_ADDRSTRLEN] = {};
      if (inet_ntop(AF_INET, &local.sin_addr, buf, sizeof(buf))) {
        result = buf;
      }
    }
  }
#ifdef _WIN32
  closesocket(AsSocket(probe));
#else
  close(AsSocket(probe));
#endif
  return result;
}
#endif

}  // namespace

UdpP2PTransport::~UdpP2PTransport() {
  Shutdown();
}

bool UdpP2PTransport::Initialize(int preferredPort) {
#ifdef __EMSCRIPTEN__
  (void)preferredPort;
  std::lock_guard<std::mutex> lock(mutex_);
  localIp_ = "webrtc-browser";
  boundPort_ = 0;
  initialized_ = false;
  return false;
#else
  std::lock_guard<std::mutex> lock(mutex_);
  if (initialized_)
    return true;

#ifdef _WIN32
  WSADATA wsaData{};
  if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
    return false;
  }
  wsaStarted_ = true;
#endif

  intptr_t fd = static_cast<intptr_t>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
  if (fd < 0) {
    return false;
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(static_cast<uint16_t>(preferredPort));

  if (bind(AsSocket(fd), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    addr.sin_port = 0;  // Ephemeral fallback if preferred port is occupied (e.g. local 2nd client)
    if (bind(AsSocket(fd), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
      closesocket(AsSocket(fd));
#else
      close(AsSocket(fd));
#endif
      return false;
    }
  }

  sockaddr_in actual{};
  socklen_t len = sizeof(actual);
  if (getsockname(AsSocket(fd), reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
    boundPort_ = ntohs(actual.sin_port);
  }

#ifdef _WIN32
  u_long nonBlocking = 1;
  ioctlsocket(AsSocket(fd), FIONBIO, &nonBlocking);
#else
  int flags = fcntl(AsSocket(fd), F_GETFL, 0);
  fcntl(AsSocket(fd), F_SETFL, flags | O_NONBLOCK);
#endif

  sockFd_ = fd;
  localIp_ = DiscoverLocalIpv4();
  initialized_ = true;
  return true;
#endif
}

void UdpP2PTransport::Shutdown() {
  std::lock_guard<std::mutex> lock(mutex_);
#ifndef __EMSCRIPTEN__
  if (sockFd_ >= 0) {
#ifdef _WIN32
    closesocket(AsSocket(sockFd_));
#else
    close(AsSocket(sockFd_));
#endif
    sockFd_ = -1;
  }
  if (wsaStarted_) {
#ifdef _WIN32
    WSACleanup();
#endif
    wsaStarted_ = false;
  }
#endif
  initialized_ = false;
  boundPort_ = 0;
  remoteIp_.clear();
  remotePort_ = 0;
}

std::string UdpP2PTransport::GetLocalEndpoint() const {
  std::lock_guard<std::mutex> lock(mutex_);
#ifdef __EMSCRIPTEN__
  return "webrtc-browser";
#else
  if (!initialized_ || boundPort_ <= 0)
    return "";
  return localIp_ + ":" + std::to_string(boundPort_);
#endif
}

void UdpP2PTransport::SetRemoteEndpoint(const std::string& ipPort) {
  std::lock_guard<std::mutex> lock(mutex_);
  const size_t colon = ipPort.find_last_of(':');
  if (colon == std::string::npos) {
    remoteIp_.clear();
    remotePort_ = 0;
    return;
  }
  remoteIp_ = ipPort.substr(0, colon);
  remotePort_ = std::atoi(ipPort.substr(colon + 1).c_str());
}

void UdpP2PTransport::ClearRemoteEndpoint() {
  std::lock_guard<std::mutex> lock(mutex_);
  remoteIp_.clear();
  remotePort_ = 0;
}

bool UdpP2PTransport::HasRemoteEndpoint() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return !remoteIp_.empty() && remotePort_ > 0;
}

bool UdpP2PTransport::Send(const void* data, size_t len) {
#ifdef __EMSCRIPTEN__
  (void)data;
  (void)len;
  return false;
#else
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_ || sockFd_ < 0 || remoteIp_.empty() || remotePort_ <= 0 || !data || len == 0) {
    return false;
  }
  sockaddr_in dst{};
  dst.sin_family = AF_INET;
  dst.sin_port = htons(static_cast<uint16_t>(remotePort_));
  if (inet_pton(AF_INET, remoteIp_.c_str(), &dst.sin_addr) != 1) {
    return false;
  }
  const int sent = sendto(AsSocket(sockFd_), reinterpret_cast<const char*>(data),
                          static_cast<int>(len), 0, reinterpret_cast<const sockaddr*>(&dst),
                          sizeof(dst));
  return sent == static_cast<int>(len);
#endif
}

int UdpP2PTransport::Receive(void* buf, size_t maxLen, std::string& outFrom) {
#ifdef __EMSCRIPTEN__
  (void)buf;
  (void)maxLen;
  outFrom.clear();
  return 0;
#else
  std::lock_guard<std::mutex> lock(mutex_);
  outFrom.clear();
  if (!initialized_ || sockFd_ < 0 || !buf || maxLen == 0) {
    return 0;
  }
  sockaddr_in src{};
  socklen_t srcLen = sizeof(src);
  const int n = recvfrom(AsSocket(sockFd_), reinterpret_cast<char*>(buf), static_cast<int>(maxLen),
                         0, reinterpret_cast<sockaddr*>(&src), &srcLen);
  if (n <= 0) {
    return 0;
  }
  char ipBuf[INET_ADDRSTRLEN] = {};
  if (inet_ntop(AF_INET, &src.sin_addr, ipBuf, sizeof(ipBuf))) {
    outFrom = std::string(ipBuf) + ":" + std::to_string(ntohs(src.sin_port));
  }
  return n;
#endif
}

}  // namespace online
