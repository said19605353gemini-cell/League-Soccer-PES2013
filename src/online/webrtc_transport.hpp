#ifndef _HPP_ONLINE_WEBRTC_TRANSPORT
#define _HPP_ONLINE_WEBRTC_TRANSPORT

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef GF_USE_WEBRTC
#include <rtc/rtc.hpp>
#endif

namespace online {

struct IceServerConfig {
  std::vector<std::string> stunUrls;
  std::string turnUrl;
  std::string turnUsername;
  std::string turnCredential;
};

class WebRtcTransport {
public:
  WebRtcTransport();
  ~WebRtcTransport();

  WebRtcTransport(const WebRtcTransport&) = delete;
  WebRtcTransport& operator=(const WebRtcTransport&) = delete;

  bool IsAvailable() const;
  bool IsConnected() const;
  bool IsConnecting() const;
  std::string GetStatusText() const;

  // Host creates a PeerConnection + DataChannel and waits briefly for ICE candidates
  // to be gathered into outSdpOffer (ready to write to Firestore room.hostSdpOffer).
  bool CreateOffer(std::string& outSdpOffer, std::string& outError);

  // Guest ingests host's SDP offer, creates the answer (with ICE candidates),
  // and returns outSdpAnswer (ready to write to Firestore room.guestSdpAnswer).
  bool AcceptOfferAndCreateAnswer(const std::string& remoteSdpOffer, std::string& outSdpAnswer,
                                  std::string& outError);

  // Host applies the guest's SDP answer received from Firestore.
  bool SetRemoteAnswer(const std::string& remoteSdpAnswer, std::string& outError);

  bool Send(const void* data, size_t len);
  int Receive(void* buf, size_t maxLen);

  void SetIceConfig(const IceServerConfig& cfg);
  IceServerConfig GetIceConfig() const;

  void Close();

private:
#ifdef GF_USE_WEBRTC
  void AttachDataChannelLocked(const std::shared_ptr<rtc::DataChannel>& dc);
  bool WaitForGatheringLocked(std::unique_lock<std::mutex>& lock, int timeoutMs);

  std::shared_ptr<rtc::PeerConnection> pc_;
  std::shared_ptr<rtc::DataChannel> dc_;
  rtc::PeerConnection::State pcState_ = rtc::PeerConnection::State::New;
  rtc::PeerConnection::GatheringState gatherState_ = rtc::PeerConnection::GatheringState::New;
  std::condition_variable gatherCv_;
#endif

  mutable std::mutex mutex_;
#if defined(__EMSCRIPTEN__) && !defined(GF_USE_WEBRTC)
  int jsPeerId_ = 0;
  bool gatherDone_ = false;
  std::string gatheredSdp_;
  std::string gatherError_;
  std::condition_variable gatherCv_;

 public:
  void OnJsGatherDone(const char* sdp, const char* err);
  void OnJsOpen();
  void OnJsClose();
  void OnJsMessage(const uint8_t* ptr, int len);

 private:
#endif
  IceServerConfig iceConfig_;
  std::deque<std::vector<uint8_t>> rxQueue_;
  std::atomic<bool> channelOpen_{false};
  std::atomic<bool> connecting_{false};
};

}  // namespace online

#endif
