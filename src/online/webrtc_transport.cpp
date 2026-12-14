#include "webrtc_transport.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
#include <emscripten.h>
#include <unordered_map>
#endif

namespace online {

WebRtcTransport::WebRtcTransport() {
#ifdef GF_USE_WEBRTC
  static std::once_flag logOnce;
  std::call_once(logOnce, []() { rtc::InitLogger(rtc::LogLevel::Warning); });
#endif
}

WebRtcTransport::~WebRtcTransport() {
  Close();
}

bool WebRtcTransport::IsAvailable() const {
#if defined(GF_USE_WEBRTC) || defined(__EMSCRIPTEN__)
  return true;
#else
  return false;
#endif
}

bool WebRtcTransport::IsConnected() const {
  return channelOpen_.load();
}

bool WebRtcTransport::IsConnecting() const {
  return connecting_.load() && !channelOpen_.load();
}

std::string WebRtcTransport::GetStatusText() const {
#if defined(GF_USE_WEBRTC) || defined(__EMSCRIPTEN__)
  if (channelOpen_.load()) {
    return "WebRTC P2P Bagli";
  }
  if (connecting_.load()) {
    return "WebRTC P2P Baglaniyor...";
  }
  return "WebRTC P2P Hazir";
#else
  return "WebRTC Devre Disi (UDP)";
#endif
}

void WebRtcTransport::SetIceConfig(const IceServerConfig& cfg) {
  std::lock_guard<std::mutex> lock(mutex_);
  iceConfig_ = cfg;
}

IceServerConfig WebRtcTransport::GetIceConfig() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return iceConfig_;
}

#ifdef GF_USE_WEBRTC
namespace {

rtc::Configuration MakeIceConfig(const IceServerConfig& customCfg) {
  rtc::Configuration cfg;
  if (customCfg.stunUrls.empty()) {
    cfg.iceServers.emplace_back("stun:stun.cloudflare.com:3478");
    cfg.iceServers.emplace_back("stun:stun.l.google.com:19302");
    cfg.iceServers.emplace_back("stun:stun1.l.google.com:19302");
  } else {
    for (const auto& s : customCfg.stunUrls) {
      if (!s.empty()) {
        cfg.iceServers.emplace_back(s);
      }
    }
  }
  if (!customCfg.turnUrl.empty()) {
    std::string raw = customCfg.turnUrl;
    bool isTls = false;
    if (raw.rfind("turns:", 0) == 0) {
      isTls = true;
      raw = raw.substr(6);
    } else if (raw.rfind("turn:", 0) == 0) {
      raw = raw.substr(5);
    }
    while (!raw.empty() && raw[0] == '/') {
      raw.erase(raw.begin());
    }
    rtc::IceServer::RelayType relayType =
        isTls ? rtc::IceServer::RelayType::TurnTls : rtc::IceServer::RelayType::TurnUdp;
    const size_t qPos = raw.find('?');
    if (qPos != std::string::npos) {
      const std::string query = raw.substr(qPos + 1);
      raw = raw.substr(0, qPos);
      if (!isTls && query.find("transport=tcp") != std::string::npos) {
        relayType = rtc::IceServer::RelayType::TurnTcp;
      }
    }
    uint16_t port = isTls ? 5349 : 3478;
    const size_t colonPos = raw.rfind(':');
    std::string host = raw;
    if (colonPos != std::string::npos && colonPos + 1 < raw.size()) {
      const int parsed = std::atoi(raw.substr(colonPos + 1).c_str());
      if (parsed > 0 && parsed <= 65535) {
        port = static_cast<uint16_t>(parsed);
        host = raw.substr(0, colonPos);
      }
    }
    if (!host.empty()) {
      cfg.iceServers.emplace_back(host, port, customCfg.turnUsername, customCfg.turnCredential,
                                  relayType);
    }
  }
  return cfg;
}

}  // namespace

void WebRtcTransport::AttachDataChannelLocked(const std::shared_ptr<rtc::DataChannel>& dc) {
  dc_ = dc;
  if (!dc_) {
    return;
  }

  std::weak_ptr<rtc::DataChannel> weakDc = dc_;
  dc_->onOpen([this, weakDc]() {
    try {
      if (auto alive = weakDc.lock()) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (dc_ == alive) {
          channelOpen_ = true;
          connecting_ = false;
        }
      }
    } catch (...) {
    }
  });

  dc_->onClosed([this, weakDc]() {
    try {
      if (auto alive = weakDc.lock()) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (dc_ == alive) {
          channelOpen_ = false;
          connecting_ = false;
        }
      }
    } catch (...) {
    }
  });

  dc_->onMessage([this, weakDc](rtc::message_variant data) {
    try {
      if (!std::holds_alternative<rtc::binary>(data)) {
        return;
      }
      const auto& bin = std::get<rtc::binary>(data);
      if (bin.empty()) {
        return;
      }
      std::lock_guard<std::mutex> lock(mutex_);
      if (weakDc.lock() != dc_) {
        return;
      }
      if (rxQueue_.size() >= 512) {
        rxQueue_.pop_front();
      }
      std::vector<uint8_t> pkt(bin.size());
      std::memcpy(pkt.data(), bin.data(), bin.size());
      rxQueue_.push_back(std::move(pkt));
    } catch (...) {
    }
  });
}

bool WebRtcTransport::WaitForGatheringLocked(std::unique_lock<std::mutex>& lock, int timeoutMs) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (gatherState_ != rtc::PeerConnection::GatheringState::Complete) {
    if (gatherCv_.wait_until(lock, deadline) == std::cv_status::timeout) {
      break;
    }
  }
  return pc_ && pc_->localDescription().has_value();
}
#endif

#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
namespace {

std::mutex g_jsPeersMutex;
std::unordered_map<int, WebRtcTransport*> g_jsPeers;
int g_nextJsPeerId = 1;

int RegisterJsPeer(WebRtcTransport* self) {
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  const int id = g_nextJsPeerId++;
  g_jsPeers[id] = self;
  return id;
}

void UnregisterJsPeer(int id) {
  if (id <= 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  g_jsPeers.erase(id);
}

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void gf_webrtc_on_gather_done(int id, const char* sdp, const char* err) {
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  auto it = g_jsPeers.find(id);
  if (it != g_jsPeers.end() && it->second) {
    it->second->OnJsGatherDone(sdp, err);
  }
}

EMSCRIPTEN_KEEPALIVE void gf_webrtc_on_open(int id) {
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  auto it = g_jsPeers.find(id);
  if (it != g_jsPeers.end() && it->second) {
    it->second->OnJsOpen();
  }
}

EMSCRIPTEN_KEEPALIVE void gf_webrtc_on_close(int id) {
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  auto it = g_jsPeers.find(id);
  if (it != g_jsPeers.end() && it->second) {
    it->second->OnJsClose();
  }
}

EMSCRIPTEN_KEEPALIVE void gf_webrtc_on_message(int id, const uint8_t* ptr, int len) {
  std::lock_guard<std::mutex> lock(g_jsPeersMutex);
  auto it = g_jsPeers.find(id);
  if (it != g_jsPeers.end() && it->second) {
    it->second->OnJsMessage(ptr, len);
  }
}

}  // extern "C"

void WebRtcTransport::OnJsGatherDone(const char* sdp, const char* err) {
  std::lock_guard<std::mutex> lock(mutex_);
  gatheredSdp_ = sdp ? sdp : "";
  gatherError_ = err ? err : "";
  gatherDone_ = true;
  gatherCv_.notify_all();
}

void WebRtcTransport::OnJsOpen() {
  std::lock_guard<std::mutex> lock(mutex_);
  channelOpen_ = true;
  connecting_ = false;
}

void WebRtcTransport::OnJsClose() {
  std::lock_guard<std::mutex> lock(mutex_);
  channelOpen_ = false;
  connecting_ = false;
}

void WebRtcTransport::OnJsMessage(const uint8_t* ptr, int len) {
  if (!ptr || len <= 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (rxQueue_.size() >= 512) {
    rxQueue_.pop_front();
  }
  rxQueue_.emplace_back(ptr, ptr + len);
}
#endif

bool WebRtcTransport::CreateOffer(std::string& outSdpOffer, std::string& outError) {
  outSdpOffer.clear();
  outError.clear();
#if !defined(GF_USE_WEBRTC) && defined(__EMSCRIPTEN__)
  Close();
  const int peerId = RegisterJsPeer(this);
  IceServerConfig iceCfgCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    jsPeerId_ = peerId;
    gatherDone_ = false;
    gatheredSdp_.clear();
    gatherError_.clear();
    connecting_ = true;
    channelOpen_ = false;
    iceCfgCopy = iceConfig_;
  }

  MAIN_THREAD_EM_ASM({
    const id = $0;
    const turnUrl = UTF8ToString($1);
    const turnUser = UTF8ToString($2);
    const turnCred = UTF8ToString($3);
    window._gfWebRtcPeers = window._gfWebRtcPeers || {};
    const RTCPC = window.RTCPeerConnection || window.webkitRTCPeerConnection;
    if (!RTCPC) {
      const msg = "WebRTC not supported in this browser";
      const len = lengthBytesUTF8(msg) + 1;
      const ptr = _malloc(len);
      stringToUTF8(msg, ptr, len);
      _gf_webrtc_on_gather_done(id, 0, ptr);
      _free(ptr);
      return;
    }
    const iceServers = [];
    const s0 = {};
    s0.urls = "stun:stun.cloudflare.com:3478";
    iceServers.push(s0);
    const s1 = {};
    s1.urls = "stun:stun.l.google.com:19302";
    iceServers.push(s1);
    const s2 = {};
    s2.urls = "stun:stun1.l.google.com:19302";
    iceServers.push(s2);
    if (turnUrl) {
      const ts = {};
      ts.urls = turnUrl;
      if (turnUser) ts.username = turnUser;
      if (turnCred) ts.credential = turnCred;
      iceServers.push(ts);
    }
    const iceConfig = {};
    iceConfig.iceServers = iceServers;
    const pc = new RTCPC(iceConfig);
    const dc = pc.createDataChannel("league-soccer-p2p", { ordered: false, maxRetransmits: 0 });
    dc.binaryType = "arraybuffer";
    const entry = {};
    entry.pc = pc;
    entry.dc = dc;
    entry.finished = false;
    window._gfWebRtcPeers[id] = entry;

    const finishGather = () => {
      if (entry.finished) return;
      entry.finished = true;
      const sdp = (pc.localDescription && pc.localDescription.sdp) ? pc.localDescription.sdp : "";
      if (!sdp) {
        const msg = "Empty localDescription SDP";
        const len = lengthBytesUTF8(msg) + 1;
        const ptr = _malloc(len);
        stringToUTF8(msg, ptr, len);
        _gf_webrtc_on_gather_done(id, 0, ptr);
        _free(ptr);
        return;
      }
      const len = lengthBytesUTF8(sdp) + 1;
      const ptr = _malloc(len);
      stringToUTF8(sdp, ptr, len);
      _gf_webrtc_on_gather_done(id, ptr, 0);
      _free(ptr);
    };

    dc.onopen = () => _gf_webrtc_on_open(id);
    dc.onclose = () => _gf_webrtc_on_close(id);
    dc.onerror = () => _gf_webrtc_on_close(id);
    dc.onmessage = (ev) => {
      const bytes = new Uint8Array(ev.data);
      if (bytes.length > 0) {
        const ptr = _malloc(bytes.length);
        HEAPU8.set(bytes, ptr);
        _gf_webrtc_on_message(id, ptr, bytes.length);
        _free(ptr);
      }
    };

    pc.onicegatheringstatechange = () => {
      if (pc.iceGatheringState === "complete") finishGather();
    };
    pc.onicecandidate = (ev) => {
      if (!ev.candidate) finishGather();
    };
    pc.onconnectionstatechange = () => {
      if (pc.connectionState === "failed" || pc.connectionState === "closed") {
        _gf_webrtc_on_close(id);
      }
    };

    pc.createOffer().then((offer) => pc.setLocalDescription(offer)).then(() => {
      if (pc.iceGatheringState === "complete") {
        finishGather();
      } else {
        setTimeout(finishGather, 2200);
      }
    }).catch((err) => {
      if (entry.finished) return;
      entry.finished = true;
      const msg = String(err || "createOffer failed");
      const len = lengthBytesUTF8(msg) + 1;
      const ptr = _malloc(len);
      stringToUTF8(msg, ptr, len);
      _gf_webrtc_on_gather_done(id, 0, ptr);
      _free(ptr);
    });
  }, peerId, iceCfgCopy.turnUrl.c_str(), iceCfgCopy.turnUsername.c_str(),
     iceCfgCopy.turnCredential.c_str());

  {
    std::unique_lock<std::mutex> lock(mutex_);
    gatherCv_.wait_for(lock, std::chrono::milliseconds(3000), [this]() { return gatherDone_; });
    outSdpOffer = gatheredSdp_;
    outError = gatherError_;
  }
  if (!outError.empty() || outSdpOffer.empty()) {
    if (outError.empty()) {
      outError = "WebRTC ICE teklifi olusturulamadi.";
    }
    Close();
    return false;
  }
  return true;
#elif !defined(GF_USE_WEBRTC)
  outError = "WebRTC destegi bu derlemede aktif degil.";
  return false;
#else
  Close();

  try {
    std::unique_lock<std::mutex> lock(mutex_);
    pcState_ = rtc::PeerConnection::State::New;
    gatherState_ = rtc::PeerConnection::GatheringState::New;
    connecting_ = true;
    channelOpen_ = false;

    pc_ = std::make_shared<rtc::PeerConnection>(MakeIceConfig(iceConfig_));
    std::weak_ptr<rtc::PeerConnection> weakPc = pc_;

    pc_->onStateChange([this, weakPc](rtc::PeerConnection::State state) {
      try {
        std::lock_guard<std::mutex> lk(mutex_);
        if (weakPc.lock() != pc_) {
          return;
        }
        pcState_ = state;
        if (state == rtc::PeerConnection::State::Failed ||
            state == rtc::PeerConnection::State::Closed ||
            state == rtc::PeerConnection::State::Disconnected) {
          channelOpen_ = false;
          if (state != rtc::PeerConnection::State::Disconnected) {
            connecting_ = false;
          }
        }
      } catch (...) {
      }
    });

    pc_->onGatheringStateChange([this, weakPc](rtc::PeerConnection::GatheringState state) {
      try {
        std::lock_guard<std::mutex> lk(mutex_);
        if (weakPc.lock() != pc_) {
          return;
        }
        gatherState_ = state;
        if (state == rtc::PeerConnection::GatheringState::Complete) {
          gatherCv_.notify_all();
        }
      } catch (...) {
      }
    });

    rtc::DataChannelInit dcInit;
    dcInit.reliability.unordered = true;
    dcInit.reliability.maxRetransmits = 0;
    AttachDataChannelLocked(pc_->createDataChannel("league-soccer-p2p", dcInit));

    auto pcLocal = pc_;
    lock.unlock();
    pcLocal->setLocalDescription(rtc::Description::Type::Offer);
    lock.lock();
    if (pc_ != pcLocal) {
      outError = "WebRTC baglantisi kapatildi.";
      return false;
    }
    if (!WaitForGatheringLocked(lock, 2500)) {
      outError = "WebRTC ICE teklifi olusturulamadi.";
      lock.unlock();
      Close();
      return false;
    }

    auto desc = pc_->localDescription();
    if (!desc.has_value()) {
      outError = "WebRTC localDescription bos.";
      lock.unlock();
      Close();
      return false;
    }
    outSdpOffer = desc->generateSdp();
    return !outSdpOffer.empty();
  } catch (const std::exception& ex) {
    outError = std::string("WebRTC CreateOffer hatasi: ") + ex.what();
    Close();
    return false;
  }
#endif
}

bool WebRtcTransport::AcceptOfferAndCreateAnswer(const std::string& remoteSdpOffer,
                                                 std::string& outSdpAnswer,
                                                 std::string& outError) {
  outSdpAnswer.clear();
  outError.clear();
#if !defined(GF_USE_WEBRTC) && defined(__EMSCRIPTEN__)
  if (remoteSdpOffer.empty()) {
    outError = "Host SDP teklifi bos.";
    return false;
  }
  Close();
  const int peerId = RegisterJsPeer(this);
  IceServerConfig iceCfgCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    jsPeerId_ = peerId;
    gatherDone_ = false;
    gatheredSdp_.clear();
    gatherError_.clear();
    connecting_ = true;
    channelOpen_ = false;
    iceCfgCopy = iceConfig_;
  }

  MAIN_THREAD_EM_ASM({
    const id = $0;
    const remoteSdp = UTF8ToString($1);
    const turnUrl = UTF8ToString($2);
    const turnUser = UTF8ToString($3);
    const turnCred = UTF8ToString($4);
    window._gfWebRtcPeers = window._gfWebRtcPeers || {};
    const RTCPC = window.RTCPeerConnection || window.webkitRTCPeerConnection;
    if (!RTCPC) {
      const msg = "WebRTC not supported in this browser";
      const len = lengthBytesUTF8(msg) + 1;
      const ptr = _malloc(len);
      stringToUTF8(msg, ptr, len);
      _gf_webrtc_on_gather_done(id, 0, ptr);
      _free(ptr);
      return;
    }
    const iceServers = [];
    const s0 = {};
    s0.urls = "stun:stun.cloudflare.com:3478";
    iceServers.push(s0);
    const s1 = {};
    s1.urls = "stun:stun.l.google.com:19302";
    iceServers.push(s1);
    const s2 = {};
    s2.urls = "stun:stun1.l.google.com:19302";
    iceServers.push(s2);
    if (turnUrl) {
      const ts = {};
      ts.urls = turnUrl;
      if (turnUser) ts.username = turnUser;
      if (turnCred) ts.credential = turnCred;
      iceServers.push(ts);
    }
    const iceConfig = {};
    iceConfig.iceServers = iceServers;
    const pc = new RTCPC(iceConfig);
    const entry = {};
    entry.pc = pc;
    entry.dc = null;
    entry.finished = false;
    window._gfWebRtcPeers[id] = entry;

    const wireDc = (dc) => {
      entry.dc = dc;
      dc.binaryType = "arraybuffer";
      dc.onopen = () => _gf_webrtc_on_open(id);
      dc.onclose = () => _gf_webrtc_on_close(id);
      dc.onerror = () => _gf_webrtc_on_close(id);
      dc.onmessage = (ev) => {
        const bytes = new Uint8Array(ev.data);
        if (bytes.length > 0) {
          const ptr = _malloc(bytes.length);
          HEAPU8.set(bytes, ptr);
          _gf_webrtc_on_message(id, ptr, bytes.length);
          _free(ptr);
        }
      };
      if (dc.readyState === "open") _gf_webrtc_on_open(id);
    };

    const finishGather = () => {
      if (entry.finished) return;
      entry.finished = true;
      const sdp = (pc.localDescription && pc.localDescription.sdp) ? pc.localDescription.sdp : "";
      if (!sdp) {
        const msg = "Empty answer localDescription SDP";
        const len = lengthBytesUTF8(msg) + 1;
        const ptr = _malloc(len);
        stringToUTF8(msg, ptr, len);
        _gf_webrtc_on_gather_done(id, 0, ptr);
        _free(ptr);
        return;
      }
      const len = lengthBytesUTF8(sdp) + 1;
      const ptr = _malloc(len);
      stringToUTF8(sdp, ptr, len);
      _gf_webrtc_on_gather_done(id, ptr, 0);
      _free(ptr);
    };

    pc.ondatachannel = (ev) => wireDc(ev.channel);
    pc.onicegatheringstatechange = () => {
      if (pc.iceGatheringState === "complete") finishGather();
    };
    pc.onicecandidate = (ev) => {
      if (!ev.candidate) finishGather();
    };
    pc.onconnectionstatechange = () => {
      if (pc.connectionState === "failed" || pc.connectionState === "closed") {
        _gf_webrtc_on_close(id);
      }
    };

    pc.setRemoteDescription({ type: "offer", sdp: remoteSdp })
      .then(() => pc.createAnswer())
      .then((ans) => pc.setLocalDescription(ans))
      .then(() => {
        if (pc.iceGatheringState === "complete") {
          finishGather();
        } else {
          setTimeout(finishGather, 2200);
        }
      }).catch((err) => {
        if (entry.finished) return;
        entry.finished = true;
        const msg = String(err || "AcceptOffer failed");
        const len = lengthBytesUTF8(msg) + 1;
        const ptr = _malloc(len);
        stringToUTF8(msg, ptr, len);
        _gf_webrtc_on_gather_done(id, 0, ptr);
        _free(ptr);
      });
  }, peerId, remoteSdpOffer.c_str(), iceCfgCopy.turnUrl.c_str(),
     iceCfgCopy.turnUsername.c_str(), iceCfgCopy.turnCredential.c_str());

  {
    std::unique_lock<std::mutex> lock(mutex_);
    gatherCv_.wait_for(lock, std::chrono::milliseconds(3000), [this]() { return gatherDone_; });
    outSdpAnswer = gatheredSdp_;
    outError = gatherError_;
  }
  if (!outError.empty() || outSdpAnswer.empty()) {
    if (outError.empty()) {
      outError = "WebRTC SDP yaniti olusturulamadi.";
    }
    Close();
    return false;
  }
  return true;
#elif !defined(GF_USE_WEBRTC)
  (void)remoteSdpOffer;
  outError = "WebRTC destegi bu derlemede aktif degil.";
  return false;
#else
  if (remoteSdpOffer.empty()) {
    outError = "Host SDP teklifi bos.";
    return false;
  }
  Close();

  try {
    std::unique_lock<std::mutex> lock(mutex_);
    pcState_ = rtc::PeerConnection::State::New;
    gatherState_ = rtc::PeerConnection::GatheringState::New;
    connecting_ = true;
    channelOpen_ = false;

    pc_ = std::make_shared<rtc::PeerConnection>(MakeIceConfig(iceConfig_));
    std::weak_ptr<rtc::PeerConnection> weakPc = pc_;

    pc_->onStateChange([this, weakPc](rtc::PeerConnection::State state) {
      try {
        std::lock_guard<std::mutex> lk(mutex_);
        if (weakPc.lock() != pc_) {
          return;
        }
        pcState_ = state;
        if (state == rtc::PeerConnection::State::Failed ||
            state == rtc::PeerConnection::State::Closed) {
          channelOpen_ = false;
          connecting_ = false;
        }
      } catch (...) {
      }
    });

    pc_->onGatheringStateChange([this, weakPc](rtc::PeerConnection::GatheringState state) {
      try {
        std::lock_guard<std::mutex> lk(mutex_);
        if (weakPc.lock() != pc_) {
          return;
        }
        gatherState_ = state;
        if (state == rtc::PeerConnection::GatheringState::Complete) {
          gatherCv_.notify_all();
        }
      } catch (...) {
      }
    });

    pc_->onDataChannel([this, weakPc](std::shared_ptr<rtc::DataChannel> incoming) {
      try {
        std::lock_guard<std::mutex> lk(mutex_);
        if (weakPc.lock() != pc_) {
          return;
        }
        AttachDataChannelLocked(incoming);
      } catch (...) {
      }
    });

    auto pcLocal = pc_;
    lock.unlock();
    pcLocal->setRemoteDescription(rtc::Description(remoteSdpOffer, rtc::Description::Type::Offer));
    lock.lock();
    if (pc_ != pcLocal) {
      outError = "WebRTC baglantisi kapatildi.";
      return false;
    }
    if (!WaitForGatheringLocked(lock, 2500)) {
      outError = "WebRTC SDP yaniti olusturulamadi.";
      lock.unlock();
      Close();
      return false;
    }

    auto desc = pc_->localDescription();
    if (!desc.has_value()) {
      outError = "WebRTC answer localDescription bos.";
      lock.unlock();
      Close();
      return false;
    }
    outSdpAnswer = desc->generateSdp();
    return !outSdpAnswer.empty();
  } catch (const std::exception& ex) {
    outError = std::string("WebRTC AcceptOffer hatasi: ") + ex.what();
    Close();
    return false;
  }
#endif
}

bool WebRtcTransport::SetRemoteAnswer(const std::string& remoteSdpAnswer, std::string& outError) {
  outError.clear();
#if !defined(GF_USE_WEBRTC) && defined(__EMSCRIPTEN__)
  if (remoteSdpAnswer.empty()) {
    outError = "Misafir SDP yaniti bos.";
    return false;
  }
  int peerId = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    peerId = jsPeerId_;
  }
  if (peerId <= 0) {
    outError = "WebRTC PeerConnection aktif degil.";
    return false;
  }
  const int ok = MAIN_THREAD_EM_ASM_INT({
    const id = $0;
    const answerSdp = UTF8ToString($1);
    const entry = window._gfWebRtcPeers && window._gfWebRtcPeers[id];
    if (!entry || !entry.pc) return 0;
    entry.pc.setRemoteDescription({ type: "answer", sdp: answerSdp }).catch((e) => {
      console.warn("setRemoteDescription(answer) failed:", e);
    });
    return 1;
  }, peerId, remoteSdpAnswer.c_str());
  if (!ok) {
    outError = "WebRTC PeerConnection bulunamadi.";
    return false;
  }
  return true;
#elif !defined(GF_USE_WEBRTC)
  (void)remoteSdpAnswer;
  return false;
#else
  if (remoteSdpAnswer.empty()) {
    outError = "Misafir SDP yaniti bos.";
    return false;
  }
  try {
    std::shared_ptr<rtc::PeerConnection> pcLocal;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pcLocal = pc_;
    }
    if (!pcLocal) {
      outError = "WebRTC PeerConnection aktif degil.";
      return false;
    }
    pcLocal->setRemoteDescription(rtc::Description(remoteSdpAnswer, rtc::Description::Type::Answer));
    return true;
  } catch (const std::exception& ex) {
    outError = std::string("WebRTC SetRemoteAnswer hatasi: ") + ex.what();
    return false;
  }
#endif
}

bool WebRtcTransport::Send(const void* data, size_t len) {
#if !defined(GF_USE_WEBRTC) && defined(__EMSCRIPTEN__)
  if (!data || len == 0 || !channelOpen_.load()) {
    return false;
  }
  int peerId = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    peerId = jsPeerId_;
  }
  if (peerId <= 0) {
    return false;
  }
  return MAIN_THREAD_EM_ASM_INT({
    const id = $0;
    const ptr = $1;
    const n = $2;
    const entry = window._gfWebRtcPeers && window._gfWebRtcPeers[id];
    if (!entry || !entry.dc || entry.dc.readyState !== "open") return 0;
    try {
      entry.dc.send(HEAPU8.slice(ptr, ptr + n));
      return 1;
    } catch (e) {
      return 0;
    }
  }, peerId, data, static_cast<int>(len)) != 0;
#elif !defined(GF_USE_WEBRTC)
  (void)data;
  (void)len;
  return false;
#else
  if (!data || len == 0 || !channelOpen_.load()) {
    return false;
  }
  std::shared_ptr<rtc::DataChannel> dcCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    dcCopy = dc_;
  }
  if (!dcCopy || !dcCopy->isOpen()) {
    return false;
  }
  try {
    const auto* bytes = reinterpret_cast<const std::byte*>(data);
    return dcCopy->send(rtc::binary(bytes, bytes + len));
  } catch (...) {
    return false;
  }
#endif
}

int WebRtcTransport::Receive(void* buf, size_t maxLen) {
  if (!buf || maxLen == 0) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (rxQueue_.empty()) {
    return 0;
  }
  const auto& pkt = rxQueue_.front();
  const size_t n = std::min(maxLen, pkt.size());
  std::memcpy(buf, pkt.data(), n);
  rxQueue_.pop_front();
  return static_cast<int>(n);
}

void WebRtcTransport::Close() {
  channelOpen_ = false;
  connecting_ = false;
#ifdef GF_USE_WEBRTC
  std::shared_ptr<rtc::DataChannel> dcCopy;
  std::shared_ptr<rtc::PeerConnection> pcCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    dcCopy = std::move(dc_);
    pcCopy = std::move(pc_);
    rxQueue_.clear();
    gatherState_ = rtc::PeerConnection::GatheringState::New;
    pcState_ = rtc::PeerConnection::State::Closed;
    gatherCv_.notify_all();
  }
  if (dcCopy) {
    try {
      dcCopy->close();
    } catch (...) {
    }
  }
  if (pcCopy) {
    try {
      pcCopy->close();
    } catch (...) {
    }
  }
#elif defined(__EMSCRIPTEN__)
  int oldId = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    oldId = jsPeerId_;
    jsPeerId_ = 0;
    rxQueue_.clear();
    gatherDone_ = true;
    gatherCv_.notify_all();
  }
  UnregisterJsPeer(oldId);
  if (oldId > 0) {
    MAIN_THREAD_EM_ASM({
      const id = $0;
      if (window._gfWebRtcPeers && window._gfWebRtcPeers[id]) {
        const e = window._gfWebRtcPeers[id];
        e.finished = true;
        try { if (e.dc) e.dc.close(); } catch (_) {}
        try { if (e.pc) e.pc.close(); } catch (_) {}
        delete window._gfWebRtcPeers[id];
      }
    }, oldId);
  }
#else
  std::lock_guard<std::mutex> lock(mutex_);
  rxQueue_.clear();
#endif
}

}  // namespace online
