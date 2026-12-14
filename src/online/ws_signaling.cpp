#include "ws_signaling.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>

#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
#include <emscripten.h>
#endif

namespace online {

#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
namespace {

std::mutex g_jsWsMutex;
std::unordered_map<int, WsSignalingClient*> g_jsWsClients;
int g_nextJsWsId = 1;

int RegisterJsWs(WsSignalingClient* client) {
  std::lock_guard<std::mutex> lock(g_jsWsMutex);
  const int id = g_nextJsWsId++;
  g_jsWsClients[id] = client;
  return id;
}

void UnregisterJsWs(int id) {
  if (id <= 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_jsWsMutex);
  g_jsWsClients.erase(id);
}

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void gf_ws_on_open(int id) {
  std::lock_guard<std::mutex> lock(g_jsWsMutex);
  auto it = g_jsWsClients.find(id);
  if (it != g_jsWsClients.end() && it->second) {
    it->second->OnJsOpen();
  }
}

EMSCRIPTEN_KEEPALIVE void gf_ws_on_close(int id) {
  std::lock_guard<std::mutex> lock(g_jsWsMutex);
  auto it = g_jsWsClients.find(id);
  if (it != g_jsWsClients.end() && it->second) {
    it->second->OnJsClose();
  }
}

EMSCRIPTEN_KEEPALIVE void gf_ws_on_message(int id, const char* text) {
  std::lock_guard<std::mutex> lock(g_jsWsMutex);
  auto it = g_jsWsClients.find(id);
  if (it != g_jsWsClients.end() && it->second) {
    it->second->OnJsMessage(text);
  }
}

}  // extern "C"

void WsSignalingClient::OnJsOpen() {
  connected_ = true;
}

void WsSignalingClient::OnJsClose() {
  DisconnectCallback cb;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    connected_ = false;
    cb = onDisconnect_;
  }
  if (cb) {
    cb();
  }
}

void WsSignalingClient::OnJsMessage(const char* text) {
  if (!text) {
    return;
  }
  MessageCallback cb;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    cb = onMessage_;
  }
  if (cb) {
    cb(std::string(text));
  }
}
#endif

WsSignalingClient::~WsSignalingClient() {
  Close();
}

std::string WsSignalingClient::BuildRoomWebSocketUrl(const std::string& workerBaseUrl,
                                                     const std::string& roomKey, bool isHost) {
  if (workerBaseUrl.empty() || roomKey.empty()) {
    return "";
  }
  std::string base = workerBaseUrl;
  while (!base.empty() && base.back() == '/') {
    base.pop_back();
  }
  if (base.rfind("https://", 0) == 0) {
    base.replace(0, 8, "wss://");
  } else if (base.rfind("http://", 0) == 0) {
    base.replace(0, 7, "ws://");
  } else if (base.rfind("wss://", 0) != 0 && base.rfind("ws://", 0) != 0) {
    base = "wss://" + base;
  }
  std::string upperKey = roomKey;
  std::transform(upperKey.begin(), upperKey.end(), upperKey.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return base + "/ws/room/" + upperKey + "?role=" + (isHost ? "host" : "guest");
}

bool WsSignalingClient::IsAvailable() const {
#if defined(GF_HAS_RTC_WEBSOCKET) || (defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC))
  return true;
#else
  return false;
#endif
}

bool WsSignalingClient::IsConnected() const {
  return connected_.load();
}

bool WsSignalingClient::Connect(const std::string& wsUrl, MessageCallback onMessage,
                                DisconnectCallback onDisconnect) {
  Close();
  if (wsUrl.empty()) {
    return false;
  }

#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  const int id = RegisterJsWs(this);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    jsWsId_ = id;
    onMessage_ = std::move(onMessage);
    onDisconnect_ = std::move(onDisconnect);
    connected_ = false;
  }
  MAIN_THREAD_EM_ASM({
    const id = $0;
    const url = UTF8ToString($1);
    window._gfSignalingSockets = window._gfSignalingSockets || {};
    try {
      const sock = new WebSocket(url);
      window._gfSignalingSockets[id] = sock;
      sock.onopen = () => _gf_ws_on_open(id);
      sock.onclose = () => _gf_ws_on_close(id);
      sock.onerror = () => _gf_ws_on_close(id);
      sock.onmessage = (ev) => {
        if (typeof ev.data !== "string") return;
        const len = lengthBytesUTF8(ev.data) + 1;
        const ptr = _malloc(len);
        stringToUTF8(ev.data, ptr, len);
        _gf_ws_on_message(id, ptr);
        _free(ptr);
      };
    } catch (_) {
      _gf_ws_on_close(id);
    }
  }, id, wsUrl.c_str());
  return true;
#elif defined(GF_HAS_RTC_WEBSOCKET)
  try {
    auto ws = std::make_shared<rtc::WebSocket>();
    std::weak_ptr<rtc::WebSocket> weakWs = ws;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ws_ = ws;
      onMessage_ = std::move(onMessage);
      onDisconnect_ = std::move(onDisconnect);
      connected_ = false;
    }

    ws->onOpen([this, weakWs]() {
      try {
        std::lock_guard<std::mutex> lock(mutex_);
        if (weakWs.lock() == ws_) {
          connected_ = true;
        }
      } catch (...) {
      }
    });

    ws->onClosed([this, weakWs]() {
      try {
        DisconnectCallback cb;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          if (weakWs.lock() != ws_) {
            return;
          }
          connected_ = false;
          cb = onDisconnect_;
        }
        if (cb) {
          cb();
        }
      } catch (...) {
      }
    });

    ws->onError([this, weakWs](std::string) {
      try {
        std::lock_guard<std::mutex> lock(mutex_);
        if (weakWs.lock() == ws_) {
          connected_ = false;
        }
      } catch (...) {
      }
    });

    ws->onMessage([this, weakWs](rtc::message_variant data) {
      try {
        if (!std::holds_alternative<std::string>(data)) {
          return;
        }
        MessageCallback cb;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          if (weakWs.lock() != ws_) {
            return;
          }
          cb = onMessage_;
        }
        if (cb) {
          cb(std::get<std::string>(data));
        }
      } catch (...) {
      }
    });

    ws->open(wsUrl);
    return true;
  } catch (...) {
    Close();
    return false;
  }
#else
  (void)onMessage;
  (void)onDisconnect;
  return false;
#endif
}

bool WsSignalingClient::SendJson(const std::string& jsonText) {
  if (jsonText.empty() || !connected_.load()) {
    return false;
  }
#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  int id = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    id = jsWsId_;
  }
  if (id <= 0) {
    return false;
  }
  const int ok = MAIN_THREAD_EM_ASM_INT({
    const id = $0;
    const text = UTF8ToString($1);
    const sock = window._gfSignalingSockets && window._gfSignalingSockets[id];
    if (!sock || sock.readyState !== 1) return 0;
    sock.send(text);
    return 1;
  }, id, jsonText.c_str());
  return ok == 1;
#elif defined(GF_HAS_RTC_WEBSOCKET)
  std::shared_ptr<rtc::WebSocket> wsCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    wsCopy = ws_;
  }
  if (!wsCopy || !wsCopy->isOpen()) {
    return false;
  }
  try {
    return wsCopy->send(jsonText);
  } catch (...) {
    return false;
  }
#else
  return false;
#endif
}

void WsSignalingClient::Close() {
#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  int oldId = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    oldId = jsWsId_;
    jsWsId_ = 0;
    connected_ = false;
    onMessage_ = nullptr;
    onDisconnect_ = nullptr;
  }
  if (oldId > 0) {
    UnregisterJsWs(oldId);
    MAIN_THREAD_EM_ASM({
      const id = $0;
      const sock = window._gfSignalingSockets && window._gfSignalingSockets[id];
      if (sock) {
        try { sock.close(); } catch (_) {}
        delete window._gfSignalingSockets[id];
      }
    }, oldId);
  }
#elif defined(GF_HAS_RTC_WEBSOCKET)
  std::shared_ptr<rtc::WebSocket> oldWs;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    oldWs = std::move(ws_);
    connected_ = false;
    onMessage_ = nullptr;
    onDisconnect_ = nullptr;
  }
  if (oldWs) {
    try {
      oldWs->close();
    } catch (...) {
    }
  }
#else
  std::lock_guard<std::mutex> lock(mutex_);
  connected_ = false;
  onMessage_ = nullptr;
  onDisconnect_ = nullptr;
#endif
}

}  // namespace online
