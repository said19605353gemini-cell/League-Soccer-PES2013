#ifndef _HPP_ONLINE_WS_SIGNALING
#define _HPP_ONLINE_WS_SIGNALING

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#ifdef GF_USE_WEBRTC
#include <rtc/common.hpp>
#if defined(RTC_ENABLE_WEBSOCKET) && RTC_ENABLE_WEBSOCKET
#include <rtc/websocket.hpp>
#define GF_HAS_RTC_WEBSOCKET 1
#endif
#endif

namespace online {

class WsSignalingClient {
public:
  using MessageCallback = std::function<void(const std::string&)>;
  using DisconnectCallback = std::function<void()>;

  WsSignalingClient() = default;
  ~WsSignalingClient();

  WsSignalingClient(const WsSignalingClient&) = delete;
  WsSignalingClient& operator=(const WsSignalingClient&) = delete;

  static std::string BuildRoomWebSocketUrl(const std::string& workerBaseUrl,
                                           const std::string& roomKey, bool isHost);

  bool IsAvailable() const;
  bool IsConnected() const;
  bool Connect(const std::string& wsUrl, MessageCallback onMessage = nullptr,
               DisconnectCallback onDisconnect = nullptr);
  bool SendJson(const std::string& jsonText);
  void Close();

#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  void OnJsOpen();
  void OnJsClose();
  void OnJsMessage(const char* text);
#endif

private:
#ifdef GF_HAS_RTC_WEBSOCKET
  std::shared_ptr<rtc::WebSocket> ws_;
#endif
#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  int jsWsId_ = 0;
#endif
  mutable std::mutex mutex_;
  MessageCallback onMessage_;
  DisconnectCallback onDisconnect_;
  std::atomic<bool> connected_{false};
};

}  // namespace online

#endif
