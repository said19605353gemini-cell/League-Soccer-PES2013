#include "webrtc_transport.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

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
#ifdef GF_USE_WEBRTC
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
#ifdef GF_USE_WEBRTC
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

#ifdef GF_USE_WEBRTC
namespace {

rtc::Configuration MakeIceConfig() {
  rtc::Configuration cfg;
  cfg.iceServers.emplace_back("stun:stun.l.google.com:19302");
  cfg.iceServers.emplace_back("stun:stun1.l.google.com:19302");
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
    if (auto alive = weakDc.lock()) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (dc_ == alive) {
        channelOpen_ = true;
        connecting_ = false;
      }
    }
  });

  dc_->onClosed([this, weakDc]() {
    if (auto alive = weakDc.lock()) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (dc_ == alive) {
        channelOpen_ = false;
        connecting_ = false;
      }
    }
  });

  dc_->onMessage([this, weakDc](rtc::message_variant data) {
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

bool WebRtcTransport::CreateOffer(std::string& outSdpOffer, std::string& outError) {
  outSdpOffer.clear();
  outError.clear();
#ifndef GF_USE_WEBRTC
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

    pc_ = std::make_shared<rtc::PeerConnection>(MakeIceConfig());
    std::weak_ptr<rtc::PeerConnection> weakPc = pc_;

    pc_->onStateChange([this, weakPc](rtc::PeerConnection::State state) {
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
    });

    pc_->onGatheringStateChange([this, weakPc](rtc::PeerConnection::GatheringState state) {
      std::lock_guard<std::mutex> lk(mutex_);
      if (weakPc.lock() != pc_) {
        return;
      }
      gatherState_ = state;
      if (state == rtc::PeerConnection::GatheringState::Complete) {
        gatherCv_.notify_all();
      }
    });

    rtc::DataChannelInit dcInit;
    dcInit.reliability.unordered = true;
    dcInit.reliability.maxRetransmits = 0;
    AttachDataChannelLocked(pc_->createDataChannel("league-soccer-p2p", dcInit));

    pc_->setLocalDescription(rtc::Description::Type::Offer);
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
#ifndef GF_USE_WEBRTC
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

    pc_ = std::make_shared<rtc::PeerConnection>(MakeIceConfig());
    std::weak_ptr<rtc::PeerConnection> weakPc = pc_;

    pc_->onStateChange([this, weakPc](rtc::PeerConnection::State state) {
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
    });

    pc_->onGatheringStateChange([this, weakPc](rtc::PeerConnection::GatheringState state) {
      std::lock_guard<std::mutex> lk(mutex_);
      if (weakPc.lock() != pc_) {
        return;
      }
      gatherState_ = state;
      if (state == rtc::PeerConnection::GatheringState::Complete) {
        gatherCv_.notify_all();
      }
    });

    pc_->onDataChannel([this, weakPc](std::shared_ptr<rtc::DataChannel> incoming) {
      std::lock_guard<std::mutex> lk(mutex_);
      if (weakPc.lock() != pc_) {
        return;
      }
      AttachDataChannelLocked(incoming);
    });

    pc_->setRemoteDescription(rtc::Description(remoteSdpOffer, rtc::Description::Type::Offer));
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
#ifndef GF_USE_WEBRTC
  (void)remoteSdpAnswer;
  return false;
#else
  if (remoteSdpAnswer.empty()) {
    outError = "Misafir SDP yaniti bos.";
    return false;
  }
  try {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!pc_) {
      outError = "WebRTC PeerConnection aktif degil.";
      return false;
    }
    pc_->setRemoteDescription(rtc::Description(remoteSdpAnswer, rtc::Description::Type::Answer));
    return true;
  } catch (const std::exception& ex) {
    outError = std::string("WebRTC SetRemoteAnswer hatasi: ") + ex.what();
    return false;
  }
#endif
}

bool WebRtcTransport::Send(const void* data, size_t len) {
#ifndef GF_USE_WEBRTC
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
#else
  std::lock_guard<std::mutex> lock(mutex_);
  rxQueue_.clear();
#endif
}

}  // namespace online
