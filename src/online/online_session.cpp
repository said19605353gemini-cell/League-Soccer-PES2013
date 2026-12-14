#include "online_session.hpp"

#include <cstring>

#include "../hid/ihidevice.hpp"
#include "http_json.hpp"

namespace online {

namespace {

IceServerConfig BuildBaseIceConfig(const OnlineConfig& cfg) {
  IceServerConfig ice;
  ice.stunUrls = {"stun:stun.cloudflare.com:3478", "stun:stun.l.google.com:19302",
                  "stun:stun1.l.google.com:19302"};
  ice.turnUrl = cfg.turnUrl;
  ice.turnUsername = cfg.turnUsername;
  ice.turnCredential = cfg.turnCredential;
  return ice;
}

void RefreshWebRtcIceConfig(WebRtcTransport& webrtc, const OnlineConfig& cfg) {
  IceServerConfig ice = BuildBaseIceConfig(cfg);
  if (cfg.HasSignalingWorker() && cfg.turnUrl.empty()) {
    std::string base = cfg.signalingWorkerUrl;
    while (!base.empty() && base.back() == '/') {
      base.pop_back();
    }
    std::string resp;
    int status = 0;
    std::string err;
    if (HttpRequest("POST", base + "/api/ice-servers", "{}", "", resp, status, err) &&
        status >= 200 && status < 300) {
      JsonValue root;
      if (ParseJson(resp, root) && root.IsObject()) {
        const JsonValue* arr = root.Get("iceServers");
        if (arr && arr->type == JsonValue::Type::Array) {
          for (const auto& entry : arr->arrayVal) {
            if (!entry.IsObject())
              continue;
            std::string url = entry.GetString("urls");
            if (url.empty()) {
              const JsonValue* urlsVal = entry.Get("urls");
              if (urlsVal && urlsVal->type == JsonValue::Type::Array &&
                  !urlsVal->arrayVal.empty()) {
                url = urlsVal->arrayVal[0].strVal;
              }
            }
            if (url.rfind("turn:", 0) == 0 || url.rfind("turns:", 0) == 0) {
              ice.turnUrl = url;
              ice.turnUsername = entry.GetString("username");
              ice.turnCredential = entry.GetString("credential");
            } else if (url.rfind("stun:", 0) == 0) {
              ice.stunUrls.push_back(url);
            }
          }
        }
      }
    }
  }
  webrtc.SetIceConfig(ice);
}

}  // namespace

OnlineSession& OnlineSession::GetInstance() {
  static OnlineSession instance;
  return instance;
}

OnlineSession::OnlineSession() {
  remoteHid_ = new NetworkHIDevice();
}

OnlineSession::~OnlineSession() {
  Shutdown();
  delete remoteHid_;
  remoteHid_ = nullptr;
}

void OnlineSession::EnsureInitialized() {
  shuttingDown_ = false;
  std::lock_guard<std::mutex> lock(mutex_);
  if (initialized_) {
    return;
  }
  config_.LoadFromFile();
  webrtc_.SetIceConfig(BuildBaseIceConfig(config_));
  udp_.Initialize(config_.udpPort);
  eos_.Initialize(config_);
  initialized_ = true;
  ++stateVersion_;
}

void OnlineSession::Shutdown() {
  shuttingDown_ = true;
  {
    std::lock_guard<std::mutex> ql(queueMutex_);
    taskQueue_.clear();
  }
  {
    std::lock_guard<std::mutex> joinLock(workerJoinMutex_);
    if (worker_.joinable()) {
      worker_.join();
    }
  }

  OnlineUser userCopy;
  OnlineRoom roomCopy;
  OnlineConfig cfgCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    userCopy = user_;
    roomCopy = currentRoom_;
    cfgCopy = config_;
  }
  if (userCopy.signedIn && !roomCopy.roomId.empty()) {
    FirebaseClient fb(cfgCopy);
    std::string err;
    if (roomCopy.hostUid == userCopy.uid) {
      roomCopy.status = "closed";
      roomCopy.updatedAtMs = CurrentEpochMs();
      fb.UpdateRoom(userCopy, roomCopy, err);
    } else if (roomCopy.guestUid == userCopy.uid) {
      roomCopy.guestUid.clear();
      roomCopy.guestName.clear();
      roomCopy.guestControllers = "0:1";
      roomCopy.guestLoungeReady = false;
      roomCopy.guestSideReady = false;
      roomCopy.guestTeamReady = false;
      roomCopy.guestMatchReady = false;
      roomCopy.guestEndpoint.clear();
      roomCopy.guestEosPuid.clear();
      roomCopy.updatedAtMs = CurrentEpochMs();
      fb.UpdateRoom(userCopy, roomCopy, err);
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  inOnlineMatch_ = false;
  pendingMatchLaunch_ = false;
  currentRoom_ = OnlineRoom{};
  appliedRemoteAnswer_.clear();
  appliedRemoteOffer_.clear();
  wsSignaling_.Close();
  webrtc_.Close();
  eos_.Shutdown();
  udp_.Shutdown();
  initialized_ = false;
}

void OnlineSession::WorkerLoop() {
  for (;;) {
    PendingTask next;
    {
      std::lock_guard<std::mutex> ql(queueMutex_);
      if (taskQueue_.empty() || shuttingDown_.load()) {
        taskQueue_.clear();
        busy_ = false;
        break;
      }
      next = std::move(taskQueue_.front());
      taskQueue_.pop_front();
    }
    if (!next.pendingStatus.empty()) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_.clear();
      statusMessage_ = next.pendingStatus;
      ++stateVersion_;
    }
    if (next.fn) {
      try {
        next.fn();
      } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lock(mutex_);
        errorMessage_ = std::string("Online islem hatasi: ") + e.what();
        statusMessage_.clear();
      } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        errorMessage_ = "Bilinmeyen online islem hatasi.";
        statusMessage_.clear();
      }
    }
    ++stateVersion_;
  }
}

void OnlineSession::RunAsync(const std::string& pendingStatus, std::function<void()> task,
                             bool dropIfBusy) {
  EnsureInitialized();
  if (shuttingDown_.load()) {
    return;
  }
  if (dropIfBusy && busy_.load()) {
    return;
  }

  bool needSpawn = false;
  {
    std::lock_guard<std::mutex> ql(queueMutex_);
    if (shuttingDown_.load()) {
      return;
    }
    if (dropIfBusy && (busy_.load() || !taskQueue_.empty())) {
      return;
    }
    taskQueue_.push_back({pendingStatus, std::move(task)});
    if (!busy_.exchange(true)) {
      needSpawn = true;
    }
  }

  if (needSpawn) {
    std::lock_guard<std::mutex> joinLock(workerJoinMutex_);
    if (worker_.joinable()) {
      worker_.join();
    }
    worker_ = std::thread([this]() { WorkerLoop(); });
  }
}

void OnlineSession::SignInGuestAsync(const std::string& desiredName) {
  RunAsync("Misafir girisi yapiliyor...", [this, desiredName]() {
    OnlineConfig cfg;
    std::string puid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      puid = eos_.GetLocalPuidString();
    }
    FirebaseClient fb(cfg);
    OnlineUser u;
    std::string err;
    if (fb.SignInGuest(desiredName, u, err)) {
      u.eosPuid = puid;
      std::vector<OnlineRoom> list;
      std::string listErr;
      fb.ListRooms(u, list, listErr);
      std::lock_guard<std::mutex> lock(mutex_);
      user_ = std::move(u);
      rooms_ = std::move(list);
      statusMessage_ = "Misafir girisi basarili: " + user_.username;
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::RegisterMemberAsync(const std::string& username, const std::string& password) {
  RunAsync("Uyelik olusturuluyor...", [this, username, password]() {
    OnlineConfig cfg;
    std::string puid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      puid = eos_.GetLocalPuidString();
    }
    FirebaseClient fb(cfg);
    OnlineUser u;
    std::string err;
    if (fb.RegisterMember(username, password, u, err)) {
      u.eosPuid = puid;
      std::vector<OnlineRoom> list;
      std::string listErr;
      fb.ListRooms(u, list, listErr);
      std::lock_guard<std::mutex> lock(mutex_);
      user_ = std::move(u);
      rooms_ = std::move(list);
      statusMessage_ = "Uyelik olusturuldu! Hos geldin " + user_.username;
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::LoginMemberAsync(const std::string& username, const std::string& password) {
  RunAsync("Giris yapiliyor...", [this, username, password]() {
    OnlineConfig cfg;
    std::string puid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      puid = eos_.GetLocalPuidString();
    }
    FirebaseClient fb(cfg);
    OnlineUser u;
    std::string err;
    if (fb.LoginMember(username, password, u, err)) {
      u.eosPuid = puid;
      std::vector<OnlineRoom> list;
      std::string listErr;
      fb.ListRooms(u, list, listErr);
      std::lock_guard<std::mutex> lock(mutex_);
      user_ = std::move(u);
      rooms_ = std::move(list);
      statusMessage_ = "Giris basarili: " + user_.username;
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::SignOut() {
  {
    std::lock_guard<std::mutex> ql(queueMutex_);
    taskQueue_.clear();
  }
  {
    std::lock_guard<std::mutex> joinLock(workerJoinMutex_);
    if (worker_.joinable()) {
      worker_.join();
    }
  }
  LeaveRoomAsync();
  {
    std::lock_guard<std::mutex> joinLock(workerJoinMutex_);
    if (worker_.joinable()) {
      worker_.join();
    }
  }
  std::lock_guard<std::mutex> lock(mutex_);
  user_ = OnlineUser{};
  rooms_.clear();
  currentRoom_ = OnlineRoom{};
  appliedRemoteAnswer_.clear();
  appliedRemoteOffer_.clear();
  remoteControllers_ = {{0, 1}};
  statusMessage_.clear();
  errorMessage_.clear();
  webrtc_.Close();
  udp_.ClearRemoteEndpoint();
  inOnlineMatch_ = false;
  pendingMatchLaunch_ = false;
  ++stateVersion_;
}

void OnlineSession::RefreshRoomsAsync() {
  RunAsync("Oda listesi yenileniyor...", [this]() {
    OnlineConfig cfg;
    OnlineUser u;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
    }
    FirebaseClient fb(cfg);
    std::vector<OnlineRoom> list;
    std::string err;
    if (fb.ListRooms(u, list, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      rooms_ = std::move(list);
      statusMessage_ = std::to_string(rooms_.size()) + " acik oda listelendi.";
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::CreateRoomAsync(const std::string& roomName, const std::string& password,
                                    int hostTeamId) {
  RunAsync("Oda kuruluyor...", [this, roomName, password, hostTeamId]() {
    OnlineConfig cfg;
    OnlineUser u;
    std::string endpoint;
    std::string puid;
    std::string lobbyId;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      endpoint = udp_.GetLocalEndpoint();
      puid = eos_.GetLocalPuidString();
      lobbyId = eos_.GetCurrentLobbyId();
    }
    eos_.CreateLobby(roomName, 2);

    std::string offerSdp;
    std::string rtcErr;
    RefreshWebRtcIceConfig(webrtc_, cfg);
    webrtc_.CreateOffer(offerSdp, rtcErr);

    FirebaseClient fb(cfg);
    OnlineRoom created;
    std::string err;
    if (fb.CreateRoom(u, roomName, password, hostTeamId, endpoint, puid, lobbyId, created, err,
                      offerSdp)) {
      if (cfg.HasSignalingWorker()) {
        const std::string wsUrl =
            WsSignalingClient::BuildRoomWebSocketUrl(cfg.signalingWorkerUrl, created.roomKey, true);
        wsSignaling_.Connect(
            wsUrl,
            [this](const std::string& msg) {
              (void)msg;
              ++stateVersion_;
              if (!inOnlineMatch_.load()) {
                PollCurrentRoomAsync();
              }
            },
            nullptr);
      }
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = std::move(created);
      appliedRemoteAnswer_.clear();
      appliedRemoteOffer_.clear();
      lastPeerRxMs_ = 0;
      udp_.ClearRemoteEndpoint();
      localSideSelection_ = -1;
      remoteSideSelection_ = 1;
      remoteDeviceType_ = 0;
      remoteControllers_ = {{0, 1}};
      hasRemoteSideSync_ = false;
      sideSyncDirty_ = false;
      statusMessage_ = "Oda kuruldu! Paylasim Key: " + currentRoom_.roomKey;
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::JoinRoomAsync(const OnlineRoom& room, const std::string& password,
                                  int guestTeamId) {
  RunAsync("Odaya baglaniliyor...", [this, room, password, guestTeamId]() {
    OnlineConfig cfg;
    OnlineUser u;
    std::string endpoint;
    std::string puid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      endpoint = udp_.GetLocalEndpoint();
      puid = eos_.GetLocalPuidString();
    }
    FirebaseClient fb(cfg);
    std::string answerSdp;
    RefreshWebRtcIceConfig(webrtc_, cfg);
    if (!room.hostSdpOffer.empty() && room.hostUid != u.uid) {
      std::string rtcErr;
      webrtc_.AcceptOfferAndCreateAnswer(room.hostSdpOffer, answerSdp, rtcErr);
    }
    OnlineRoom joined;
    std::string err;
    if (fb.JoinRoom(u, room, password, guestTeamId, endpoint, puid, joined, err, answerSdp)) {
      if (!joined.eosLobbyId.empty()) {
        eos_.JoinLobbyById(joined.eosLobbyId);
      }
      if (!joined.hostSdpOffer.empty() && joined.hostUid != u.uid && answerSdp.empty()) {
        std::string rtcErr;
        if (webrtc_.AcceptOfferAndCreateAnswer(joined.hostSdpOffer, answerSdp, rtcErr) &&
            !answerSdp.empty()) {
          joined.guestSdpAnswer = answerSdp;
          joined.updatedAtMs = CurrentEpochMs();
          std::string updErr;
          fb.UpdateRoom(u, joined, updErr);
        }
      }
      {
        std::lock_guard<std::mutex> lock(mutex_);
        currentRoom_ = joined;
        lastPeerRxMs_ = 0;
        reconnecting_ = false;
        pingMs_ = -1;
        SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
        if (currentRoom_.status == "in_match") {
          launchTeam1Id_ = currentRoom_.hostTeamId;
          launchTeam2Id_ = currentRoom_.guestTeamId;
          launchIsHost_ = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = launchIsHost_ ? -1 : ((currentRoom_.guestUid == user_.uid) ? 1 : 0);
          remoteSideSelection_ = launchIsHost_ ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = launchIsHost_ ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          hasRemoteSideSync_ = false;
          remoteControllers_ = DecodeControllerList(launchIsHost_ ? currentRoom_.guestControllers
                                                            : currentRoom_.hostControllers);
          sideSyncDirty_ = false;
          inOnlineMatch_ = true;
          pendingMatchLaunch_ = true;
          statusMessage_ = "Devam eden maca sonradan katiliniyor...";
        } else {
          const bool iAmHost = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = iAmHost ? -1 : 1;
          remoteSideSelection_ = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          remoteControllers_ = DecodeControllerList(iAmHost ? currentRoom_.guestControllers
                                                            : currentRoom_.hostControllers);
          hasRemoteSideSync_ = false;
          sideSyncDirty_ = false;
          statusMessage_ = "Odaya katildiniz: " + currentRoom_.roomName;
        }
        errorMessage_.clear();
      }
      SendP2PControlPacket(currentRoom_.status == "in_match" ? OnlineInputPacket::kTypeLateJoinSync
                                                            : OnlineInputPacket::kTypeHandshake,
                           guestTeamId);
      if (cfg.HasSignalingWorker() && !joined.roomKey.empty()) {
        const bool isHostRole = (joined.hostUid == u.uid);
        const std::string wsUrl = WsSignalingClient::BuildRoomWebSocketUrl(
            cfg.signalingWorkerUrl, joined.roomKey, isHostRole);
        wsSignaling_.Connect(
            wsUrl,
            [this](const std::string& msg) {
              (void)msg;
              ++stateVersion_;
              if (!inOnlineMatch_.load()) {
                PollCurrentRoomAsync();
              }
            },
            nullptr);
      }
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::JoinRoomByKeyAsync(const std::string& roomKey, const std::string& password,
                                       int guestTeamId) {
  RunAsync("Key ile oda araniyor...", [this, roomKey, password, guestTeamId]() {
    OnlineConfig cfg;
    OnlineUser u;
    std::string endpoint;
    std::string puid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      endpoint = udp_.GetLocalEndpoint();
      puid = eos_.GetLocalPuidString();
    }
    FirebaseClient fb(cfg);
    std::string answerSdp;
    OnlineRoom joined;
    std::string err;
    if (fb.JoinRoomByKey(u, roomKey, password, guestTeamId, endpoint, puid, joined, err,
                         answerSdp)) {
      if (!joined.eosLobbyId.empty()) {
        eos_.JoinLobbyById(joined.eosLobbyId);
      }
      if (!joined.hostSdpOffer.empty() && joined.hostUid != u.uid) {
        std::string rtcErr;
        RefreshWebRtcIceConfig(webrtc_, cfg);
        if (webrtc_.AcceptOfferAndCreateAnswer(joined.hostSdpOffer, answerSdp, rtcErr) &&
            !answerSdp.empty()) {
          joined.guestSdpAnswer = answerSdp;
          joined.updatedAtMs = CurrentEpochMs();
          std::string updErr;
          fb.UpdateRoom(u, joined, updErr);
        }
      }
      {
        std::lock_guard<std::mutex> lock(mutex_);
        currentRoom_ = joined;
        lastPeerRxMs_ = 0;
        reconnecting_ = false;
        pingMs_ = -1;
        SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
        if (currentRoom_.status == "in_match") {
          launchTeam1Id_ = currentRoom_.hostTeamId;
          launchTeam2Id_ = currentRoom_.guestTeamId;
          launchIsHost_ = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = launchIsHost_ ? -1 : ((currentRoom_.guestUid == user_.uid) ? 1 : 0);
          remoteSideSelection_ = launchIsHost_ ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = launchIsHost_ ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          hasRemoteSideSync_ = false;
          remoteControllers_ = DecodeControllerList(launchIsHost_ ? currentRoom_.guestControllers
                                                            : currentRoom_.hostControllers);
          sideSyncDirty_ = false;
          inOnlineMatch_ = true;
          pendingMatchLaunch_ = true;
          statusMessage_ = "Key ile devam eden maca katiliniyor...";
        } else {
          const bool iAmHost = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = iAmHost ? -1 : 1;
          remoteSideSelection_ = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          remoteControllers_ = DecodeControllerList(iAmHost ? currentRoom_.guestControllers
                                                            : currentRoom_.hostControllers);
          hasRemoteSideSync_ = false;
          sideSyncDirty_ = false;
          statusMessage_ = "Key ile odaya katildiniz: " + currentRoom_.roomKey;
        }
        errorMessage_.clear();
      }
      SendP2PControlPacket(currentRoom_.status == "in_match" ? OnlineInputPacket::kTypeLateJoinSync
                                                            : OnlineInputPacket::kTypeHandshake,
                           guestTeamId);
      if (cfg.HasSignalingWorker() && !joined.roomKey.empty()) {
        const bool isHostRole = (joined.hostUid == u.uid);
        const std::string wsUrl = WsSignalingClient::BuildRoomWebSocketUrl(
            cfg.signalingWorkerUrl, joined.roomKey, isHostRole);
        wsSignaling_.Connect(
            wsUrl,
            [this](const std::string& msg) {
              (void)msg;
              ++stateVersion_;
              if (!inOnlineMatch_.load()) {
                PollCurrentRoomAsync();
              }
            },
            nullptr);
      }
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      statusMessage_.clear();
    }
  });
}

void OnlineSession::PollCurrentRoomAsync() {
  if (busy_.load())
    return;
  OnlineRoom roomCopy;
  OnlineUser userCopy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    roomCopy = currentRoom_;
    userCopy = user_;
  }
  if (!userCopy.signedIn || roomCopy.roomId.empty())
    return;

  RunAsync(
      "",
      [this, roomCopy, userCopy]() {
        OnlineConfig cfg;
        std::vector<SyncedController> localCtrls;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          cfg = config_;
          localCtrls = localControllers_;
        }
        FirebaseClient fb(cfg);
        OnlineRoom latest;
        std::string err;
        if (!fb.GetRoom(userCopy, roomCopy.roomId, latest, err)) {
          std::lock_guard<std::mutex> lock(mutex_);
          currentRoom_ = OnlineRoom{};
          udp_.ClearRemoteEndpoint();
          errorMessage_ = err;
          return;
        }

        const bool iAmHost = (latest.hostUid == userCopy.uid);
        const bool pushPendingSide = sideSyncDirty_.load();
        if (pushPendingSide) {
          const std::string encoded = EncodeControllerList(localCtrls);
          if (iAmHost) {
            latest.hostSide = localSideSelection_.load();
            latest.hostDeviceType = localDeviceType_.load();
            latest.hostControllers = encoded;
          } else {
            latest.guestSide = localSideSelection_.load();
            latest.guestDeviceType = localDeviceType_.load();
            latest.guestControllers = encoded;
          }
          latest.updatedAtMs = CurrentEpochMs();
          std::string updErr;
          if (fb.UpdateRoom(userCopy, latest, updErr)) {
            sideSyncDirty_ = false;
          }
        } else if (iAmHost) {
          // Refresh host heartbeat if needed + EOS lobbyId once ready
          const std::string lobbyId = eos_.GetCurrentLobbyId();
          const int64_t now = CurrentEpochMs();
          if ((now - lastHeartbeatMs_ > 10000) ||
              (!lobbyId.empty() && latest.eosLobbyId != lobbyId)) {
            lastHeartbeatMs_ = now;
            latest.updatedAtMs = now;
            if (!lobbyId.empty())
              latest.eosLobbyId = lobbyId;
            std::string updErr;
            fb.UpdateRoom(userCopy, latest, updErr);
          }
        }

        if (latest.status == "closed") {
          webrtc_.Close();
          std::lock_guard<std::mutex> lock(mutex_);
          currentRoom_ = OnlineRoom{};
          appliedRemoteAnswer_.clear();
          appliedRemoteOffer_.clear();
          udp_.ClearRemoteEndpoint();
          errorMessage_ = "Oda kurucu tarafindan kapatildi.";
          return;
        }

        // Complete WebRTC SDP handshake asynchronously via Firestore signaling
        if (iAmHost) {
          if (!latest.guestSdpAnswer.empty() && latest.guestSdpAnswer != appliedRemoteAnswer_) {
            std::string rtcErr;
            if (webrtc_.SetRemoteAnswer(latest.guestSdpAnswer, rtcErr)) {
              appliedRemoteAnswer_ = latest.guestSdpAnswer;
            }
          } else if (latest.guestUid.empty() && !appliedRemoteAnswer_.empty()) {
            appliedRemoteAnswer_.clear();
            std::string freshOffer;
            std::string rtcErr;
            if (webrtc_.CreateOffer(freshOffer, rtcErr) && !freshOffer.empty()) {
              latest.hostSdpOffer = freshOffer;
              latest.guestSdpAnswer.clear();
              latest.updatedAtMs = CurrentEpochMs();
              std::string updErr;
              fb.UpdateRoom(userCopy, latest, updErr);
            }
          }
        }

        {
          std::lock_guard<std::mutex> lock(mutex_);
          const int prevPeerSide = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
          const int prevPeerDev =
              iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          const std::string prevPeerCtrls =
              iAmHost ? currentRoom_.guestControllers : currentRoom_.hostControllers;
          const int nextPeerSide = iAmHost ? latest.guestSide : latest.hostSide;
          const int nextPeerDev = iAmHost ? latest.guestDeviceType : latest.hostDeviceType;
          const std::string& nextPeerCtrls =
              iAmHost ? latest.guestControllers : latest.hostControllers;
          currentRoom_ = latest;
          if (!hasRemoteSideSync_.load() || prevPeerSide != nextPeerSide ||
              prevPeerDev != nextPeerDev || prevPeerCtrls != nextPeerCtrls) {
            remoteSideSelection_ = nextPeerSide;
            remoteDeviceType_ = nextPeerDev;
            auto decoded = DecodeControllerList(nextPeerCtrls);
            if (decoded.empty() && !(iAmHost ? latest.guestUid.empty() : latest.hostUid.empty())) {
              decoded.push_back({nextPeerDev, nextPeerSide});
            }
            if (!decoded.empty()) {
              remoteControllers_ = std::move(decoded);
            }
          }
          SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
          if (latest.status == "in_match" && !inOnlineMatch_.load()) {
            launchTeam1Id_ = latest.hostTeamId;
            launchTeam2Id_ = latest.guestTeamId;
            launchIsHost_ = iAmHost;
            inOnlineMatch_ = true;
            pendingMatchLaunch_ = true;
          }
        }
      },
      true);
}

void OnlineSession::UpdateMySideAsync(int side, int deviceType) {
  std::vector<SyncedController> ctrls = {{std::clamp(deviceType, 0, 1), std::clamp(side, -1, 1)}};
  UpdateMyControllersAsync(ctrls);
}

void OnlineSession::UpdateMyControllersAsync(const std::vector<SyncedController>& controllers) {
  RunAsync(
      "",
      [this, controllers]() {
        OnlineConfig cfg;
        OnlineUser u;
        OnlineRoom r;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          cfg = config_;
          u = user_;
          r = currentRoom_;
        }
        if (!u.signedIn || r.roomId.empty())
          return;

        FirebaseClient fb(cfg);
        OnlineRoom latest;
        std::string err;
        if (!fb.GetRoom(u, r.roomId, latest, err))
          return;

        int primarySide = controllers.empty() ? 0 : std::clamp(controllers[0].side, -1, 1);
        int primaryDev = controllers.empty() ? 0 : std::clamp(controllers[0].deviceType, 0, 1);
        for (const auto& c : controllers) {
          if (c.side != 0) {
            primarySide = std::clamp(c.side, -1, 1);
            primaryDev = std::clamp(c.deviceType, 0, 1);
            break;
          }
        }
        const std::string encoded = EncodeControllerList(controllers);
        if (latest.hostUid == u.uid) {
          latest.hostSide = primarySide;
          latest.hostDeviceType = primaryDev;
          latest.hostControllers = encoded;
        } else if (latest.guestUid == u.uid) {
          latest.guestSide = primarySide;
          latest.guestDeviceType = primaryDev;
          latest.guestControllers = encoded;
        }
        latest.updatedAtMs = CurrentEpochMs();
        if (fb.UpdateRoom(u, latest, err)) {
          std::lock_guard<std::mutex> lock(mutex_);
          currentRoom_ = latest;
          sideSyncDirty_ = false;
        }
      },
      true);
}

void OnlineSession::UpdateMyTeamAsync(int teamId) {
  RunAsync("Takim guncelleniyor...", [this, teamId]() {
    OnlineConfig cfg;
    OnlineUser u;
    OnlineRoom r;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      r = currentRoom_;
    }
    if (!u.signedIn || r.roomId.empty())
      return;

    FirebaseClient fb(cfg);
    OnlineRoom latest;
    std::string err;
    if (!fb.GetRoom(u, r.roomId, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      return;
    }
    if (latest.hostUid == u.uid) {
      latest.hostTeamId = teamId;
    } else if (latest.guestUid == u.uid) {
      latest.guestTeamId = teamId;
    }
    latest.updatedAtMs = CurrentEpochMs();
    if (fb.UpdateRoom(u, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = latest;
      statusMessage_ = "Takim guncellendi.";
      errorMessage_.clear();
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
    }
  });
}

void OnlineSession::SetLoungeReadyAsync(bool ready) {
  RunAsync(ready ? "Mac baslatma onayi gonderiliyor..." : "Onay geri aliniyor...",
           [this, ready]() {
             OnlineConfig cfg;
             OnlineUser u;
             OnlineRoom r;
             {
               std::lock_guard<std::mutex> lock(mutex_);
               cfg = config_;
               u = user_;
               r = currentRoom_;
             }
             if (!u.signedIn || r.roomId.empty())
               return;

             FirebaseClient fb(cfg);
             OnlineRoom latest;
             std::string err;
             if (!fb.GetRoom(u, r.roomId, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             if (latest.guestUid.empty()) {
               std::lock_guard<std::mutex> lock(mutex_);
               currentRoom_ = latest;
               errorMessage_ = "Devam etmek icin rakip oyuncunun odaya katilmasi bekleniyor.";
               return;
             }
             if (latest.hostUid == u.uid) {
               latest.hostLoungeReady = ready;
             } else if (latest.guestUid == u.uid) {
               latest.guestLoungeReady = ready;
             } else {
               return;
             }

             if (latest.status == "waiting" && latest.hostLoungeReady && latest.guestLoungeReady) {
               latest.status = "side_select";
               latest.hostSideReady = false;
               latest.guestSideReady = false;
               latest.hostTeamReady = false;
               latest.guestTeamReady = false;
               latest.hostMatchReady = false;
               latest.guestMatchReady = false;
             }
             latest.updatedAtMs = CurrentEpochMs();
             if (!fb.UpdateRoom(u, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             {
               std::lock_guard<std::mutex> lock(mutex_);
               currentRoom_ = latest;
               SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
               errorMessage_.clear();
               statusMessage_ = (latest.status == "side_select")
                                    ? "Her iki taraf da onayladi! Taraf secimine geciliyor..."
                                    : (ready ? "Onayiniz alindi. Rakip onayi bekleniyor..."
                                             : "Hazirlik onayi geri alindi.");
             }
             SendP2PControlPacket(OnlineInputPacket::kTypePhaseSync);
           });
}

void OnlineSession::SetSideReadyAsync(bool ready, const std::vector<SyncedController>& controllers) {
  RunAsync(ready ? "Taraf secimi onaylaniyor..." : "Taraf secimi guncelleniyor...",
           [this, ready, controllers]() {
             OnlineConfig cfg;
             OnlineUser u;
             OnlineRoom r;
             {
               std::lock_guard<std::mutex> lock(mutex_);
               cfg = config_;
               u = user_;
               r = currentRoom_;
             }
             if (!u.signedIn || r.roomId.empty())
               return;

             int primarySide = controllers.empty() ? 0 : std::clamp(controllers[0].side, -1, 1);
             int primaryDev = controllers.empty() ? 0 : std::clamp(controllers[0].deviceType, 0, 1);
             for (const auto& c : controllers) {
               if (c.side != 0) {
                 primarySide = std::clamp(c.side, -1, 1);
                 primaryDev = std::clamp(c.deviceType, 0, 1);
                 break;
               }
             }
             const std::string encoded = EncodeControllerList(controllers);

             FirebaseClient fb(cfg);
             OnlineRoom latest;
             std::string err;
             if (!fb.GetRoom(u, r.roomId, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             if (latest.hostUid == u.uid) {
               latest.hostSide = primarySide;
               latest.hostDeviceType = primaryDev;
               latest.hostControllers = encoded;
               latest.hostSideReady = ready;
             } else if (latest.guestUid == u.uid) {
               latest.guestSide = primarySide;
               latest.guestDeviceType = primaryDev;
               latest.guestControllers = encoded;
               latest.guestSideReady = ready;
             } else {
               return;
             }

             if (latest.status == "side_select" && latest.hostSideReady && latest.guestSideReady) {
               latest.status = "team_select";
             }
             latest.updatedAtMs = CurrentEpochMs();
             if (!fb.UpdateRoom(u, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             {
               std::lock_guard<std::mutex> lock(mutex_);
               currentRoom_ = latest;
               localControllers_ = controllers;
               sideSyncDirty_ = false;
               errorMessage_.clear();
               statusMessage_ = (latest.status == "team_select")
                                    ? "Taraflar onaylandi! Takim secimine geciliyor..."
                                    : (ready ? "Taraf secimi onaylandi. Rakip bekleniyor..."
                                             : "Taraf secimi degistirildi.");
             }
             SendP2PControlPacket(OnlineInputPacket::kTypePhaseSync);
           });
}

void OnlineSession::SetTeamReadyAsync(int teamId, bool ready) {
  RunAsync(ready ? "Takim secimi onaylaniyor..." : "Takim secimi guncelleniyor...",
           [this, teamId, ready]() {
             OnlineConfig cfg;
             OnlineUser u;
             OnlineRoom r;
             {
               std::lock_guard<std::mutex> lock(mutex_);
               cfg = config_;
               u = user_;
               r = currentRoom_;
             }
             if (!u.signedIn || r.roomId.empty())
               return;

             FirebaseClient fb(cfg);
             OnlineRoom latest;
             std::string err;
             if (!fb.GetRoom(u, r.roomId, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             if (latest.hostUid == u.uid) {
               if (teamId > 0)
                 latest.hostTeamId = teamId;
               latest.hostTeamReady = ready;
             } else if (latest.guestUid == u.uid) {
               if (teamId > 0)
                 latest.guestTeamId = teamId;
               latest.guestTeamReady = ready;
             } else {
               return;
             }

             if (latest.status == "team_select" && latest.hostTeamReady && latest.guestTeamReady) {
               latest.status = "match_options";
             }
             latest.updatedAtMs = CurrentEpochMs();
             if (!fb.UpdateRoom(u, latest, err)) {
               std::lock_guard<std::mutex> lock(mutex_);
               errorMessage_ = err;
               return;
             }
             {
               std::lock_guard<std::mutex> lock(mutex_);
               currentRoom_ = latest;
               errorMessage_.clear();
               statusMessage_ = (latest.status == "match_options")
                                    ? "Iki takim da secildi! Mac ekranina geciliyor..."
                                    : (ready ? "Takiminiz onaylandi. Rakip bekleniyor..."
                                             : "Takim degistiriliyor...");
             }
             SendP2PControlPacket(OnlineInputPacket::kTypePhaseSync);
           });
}

void OnlineSession::MarkInOnlineMatch() {
  ClearMatchSnapshot();
  std::lock_guard<std::mutex> lock(mutex_);
  if (currentRoom_.roomId.empty() || !user_.signedIn)
    return;
  SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
  launchTeam1Id_ = currentRoom_.hostTeamId;
  launchTeam2Id_ = currentRoom_.guestTeamId;
  launchIsHost_ = (currentRoom_.hostUid == user_.uid);
  inOnlineMatch_ = true;
  pendingMatchLaunch_ = false;
  if (remoteHid_)
    remoteHid_->ResetInput();
  ++stateVersion_;
}

void OnlineSession::LaunchOnlineMatchNowAsync() {
  MarkInOnlineMatch();
  SendP2PControlPacket(OnlineInputPacket::kTypeStartMatch);
  RunAsync("Mac baslatiliyor...", [this]() {
    OnlineConfig cfg;
    OnlineUser u;
    OnlineRoom r;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      r = currentRoom_;
    }
    if (!u.signedIn || r.roomId.empty())
      return;

    FirebaseClient fb(cfg);
    OnlineRoom latest;
    std::string err;
    if (!fb.GetRoom(u, r.roomId, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      return;
    }
    if (latest.hostUid == u.uid) {
      latest.hostMatchReady = true;
    } else if (latest.guestUid == u.uid) {
      latest.guestMatchReady = true;
    }
    latest.status = "in_match";
    latest.updatedAtMs = CurrentEpochMs();
    if (!fb.UpdateRoom(u, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = latest;
      SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
      errorMessage_.clear();
      statusMessage_ = "Mac baslatildi!";
    }
    SendP2PControlPacket(OnlineInputPacket::kTypeStartMatch, latest.hostTeamId);
  });
}

void OnlineSession::StartMatchAsync() {
  RunAsync("Mac baslatiliyor...", [this]() {
    OnlineConfig cfg;
    OnlineUser u;
    OnlineRoom r;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      r = currentRoom_;
    }
    if (!u.signedIn || r.roomId.empty() || r.hostUid != u.uid) {
      return;
    }
    if (r.guestUid.empty()) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = "Maci baslatmak icin rakip oyuncunun katilmasi bekleniyor.";
      statusMessage_.clear();
      return;
    }

    FirebaseClient fb(cfg);
    OnlineRoom latest;
    std::string err;
    if (!fb.GetRoom(u, r.roomId, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      return;
    }
    latest.status = "in_match";
    latest.updatedAtMs = CurrentEpochMs();
    if (!fb.UpdateRoom(u, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      errorMessage_ = err;
      return;
    }

    ClearMatchSnapshot();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = latest;
      SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
      launchTeam1Id_ = latest.hostTeamId;
      launchTeam2Id_ = latest.guestTeamId;
      launchIsHost_ = true;
      inOnlineMatch_ = true;
      pendingMatchLaunch_ = true;
      if (remoteHid_)
        remoteHid_->ResetInput();
      statusMessage_ = "Mac baslatildi!";
      errorMessage_.clear();
    }
    SendP2PControlPacket(OnlineInputPacket::kTypeStartMatch, latest.hostTeamId);
  });
}

void OnlineSession::LeaveRoomAsync() {
  ClearMatchSnapshot();
  RunAsync("Odadan ayriliniyor...", [this]() {
    OnlineConfig cfg;
    OnlineUser u;
    OnlineRoom r;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
      u = user_;
      r = currentRoom_;
      currentRoom_ = OnlineRoom{};
      appliedRemoteAnswer_.clear();
      appliedRemoteOffer_.clear();
      udp_.ClearRemoteEndpoint();
      inOnlineMatch_ = false;
      pendingMatchLaunch_ = false;
    }
    wsSignaling_.Close();
    webrtc_.Close();
    eos_.LeaveLobby();

    if (u.signedIn && !r.roomId.empty()) {
      FirebaseClient fb(cfg);
      std::string err;
      if (r.hostUid == u.uid) {
        r.status = "closed";
        r.updatedAtMs = CurrentEpochMs();
        fb.UpdateRoom(u, r, err);
      } else if (r.guestUid == u.uid) {
        r.guestUid.clear();
        r.guestName.clear();
        r.guestControllers = "0:1";
        r.guestLoungeReady = false;
        r.guestSideReady = false;
        r.guestTeamReady = false;
        r.guestMatchReady = false;
        r.guestEndpoint.clear();
        r.guestEosPuid.clear();
        r.guestSdpAnswer.clear();
        r.updatedAtMs = CurrentEpochMs();
        fb.UpdateRoom(u, r, err);
      }
      std::vector<OnlineRoom> list;
      fb.ListRooms(u, list, err);
      std::lock_guard<std::mutex> lock(mutex_);
      rooms_ = std::move(list);
      statusMessage_ = "Odadan ayrildiniz.";
      errorMessage_.clear();
    }
  });
}

void OnlineSession::SyncPeerEndpointFromRoomLocked(const OnlineRoom& room, const OnlineUser& user) {
  if (room.roomId.empty() || !user.signedIn) {
    return;
  }
  const bool iAmHost = (room.hostUid == user.uid);
  const std::string& peerEp = iAmHost ? room.guestEndpoint : room.hostEndpoint;
  if (!peerEp.empty() && !udp_.HasRemoteEndpoint()) {
    udp_.SetRemoteEndpoint(peerEp);
  }
}

void OnlineSession::SendP2PControlPacket(uint8_t packetType, int32_t teamId) {
  OnlineInputPacket pkt;
  pkt.type = packetType;
  pkt.sequence = ++sendSeq_;
  pkt.teamId = teamId;
  std::vector<uint8_t> bytes;
  SerializePacket(pkt, bytes);

  std::string peerPuid;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!currentRoom_.roomId.empty() && user_.signedIn) {
      peerPuid = (currentRoom_.hostUid == user_.uid) ? currentRoom_.guestEosPuid
                                                     : currentRoom_.hostEosPuid;
    }
  }
  if (!peerPuid.empty() && eos_.IsLoggedIn()) {
    eos_.SendP2PPacket(peerPuid, bytes.data(), bytes.size(), true);
  }
  webrtc_.Send(bytes.data(), bytes.size());
  udp_.Send(bytes.data(), bytes.size());
}

void OnlineSession::SendMatchSnapshot(const OnlineMatchSnapshot& snap) {
  if (!initialized_) {
    return;
  }
  OnlineMatchSnapshot copy = snap;
  if (copy.sequence == 0) {
    std::lock_guard<std::mutex> slock(snapshotMutex_);
    copy.sequence = ++snapshotSendSeq_;
  }
  std::vector<uint8_t> bytes;
  SerializeMatchSnapshot(copy, bytes);

  std::string peerPuid;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!currentRoom_.roomId.empty() && user_.signedIn) {
      peerPuid = (currentRoom_.hostUid == user_.uid) ? currentRoom_.guestEosPuid
                                                     : currentRoom_.hostEosPuid;
    }
  }
  if (!peerPuid.empty() && eos_.IsLoggedIn()) {
    eos_.SendP2PPacket(peerPuid, bytes.data(), bytes.size(), false);
  }
  webrtc_.Send(bytes.data(), bytes.size());
  udp_.Send(bytes.data(), bytes.size());
}

bool OnlineSession::GetLatestMatchSnapshot(OnlineMatchSnapshot& outSnap) const {
  std::lock_guard<std::mutex> slock(snapshotMutex_);
  if (!hasLatestSnapshot_) {
    return false;
  }
  outSnap = latestSnapshot_;
  return true;
}

void OnlineSession::ClearMatchSnapshot() {
  std::lock_guard<std::mutex> slock(snapshotMutex_);
  latestSnapshot_ = OnlineMatchSnapshot{};
  hasLatestSnapshot_ = false;
  snapshotSendSeq_ = 0;
}

void OnlineSession::TickGameLoop(IHIDevice* localController) {
  if (!initialized_) {
    return;
  }
  eos_.Tick();

  const int64_t now = CurrentEpochMs();

  // Receive packets from WebRTC DataChannel, legacy EOS P2P, and UDP LAN fallback
  uint8_t rxBuf[2048];
  for (int iter = 0; iter < 32; ++iter) {
    std::string sender;
    int rxLen = webrtc_.Receive(rxBuf, sizeof(rxBuf));
    bool fromUdp = false;
    if (rxLen <= 0) {
      rxLen = eos_.ReceiveP2PPacket(rxBuf, sizeof(rxBuf), sender);
    }
    if (rxLen <= 0) {
      rxLen = udp_.Receive(rxBuf, sizeof(rxBuf), sender);
      fromUdp = (rxLen > 0);
    }
    if (rxLen <= 0) {
      break;
    }

    OnlineMatchSnapshot snap;
    if (DeserializeMatchSnapshot(rxBuf, static_cast<size_t>(rxLen), snap)) {
      lastPeerRxMs_ = now;
      reconnecting_ = false;
      if (fromUdp && !sender.empty() && !udp_.HasRemoteEndpoint()) {
        udp_.SetRemoteEndpoint(sender);
      }
      {
        std::lock_guard<std::mutex> slock(snapshotMutex_);
        if (!hasLatestSnapshot_ || snap.sequence > latestSnapshot_.sequence ||
            (latestSnapshot_.sequence - snap.sequence > 100000u)) {
          latestSnapshot_ = snap;
          hasLatestSnapshot_ = true;
        }
      }
      continue;
    }

    OnlineInputPacket pkt;
    if (!DeserializePacket(rxBuf, static_cast<size_t>(rxLen), pkt)) {
      continue;
    }

    lastPeerRxMs_ = now;
    reconnecting_ = false;
    if (fromUdp && !sender.empty() && !udp_.HasRemoteEndpoint()) {
      udp_.SetRemoteEndpoint(sender);
    }

    if (pkt.type == OnlineInputPacket::kTypePing) {
      OnlineInputPacket pong{};
      pong.type = OnlineInputPacket::kTypePong;
      pong.sequence = pkt.sequence;
      std::vector<uint8_t> bytes;
      SerializePacket(pong, bytes);
      std::string peerPuid;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!currentRoom_.roomId.empty() && user_.signedIn) {
          peerPuid = (currentRoom_.hostUid == user_.uid) ? currentRoom_.guestEosPuid
                                                         : currentRoom_.hostEosPuid;
        }
      }
      if (!peerPuid.empty() && eos_.IsLoggedIn()) {
        eos_.SendP2PPacket(peerPuid, bytes.data(), bytes.size(), false);
      }
      webrtc_.Send(bytes.data(), bytes.size());
      udp_.Send(bytes.data(), bytes.size());
    } else if (pkt.type == OnlineInputPacket::kTypePong) {
      const uint32_t nowLow = static_cast<uint32_t>(now & 0xFFFFFFFFu);
      const int rtt = static_cast<int>(nowLow - pkt.sequence);
      if (rtt >= 0 && rtt < 5000) {
        const int prev = pingMs_.load();
        pingMs_ = (prev < 0) ? rtt : ((prev * 3 + rtt) / 4);
      }
    } else if (pkt.type == OnlineInputPacket::kTypeLateJoinSync) {
      SendP2PControlPacket(OnlineInputPacket::kTypeHandshake);
    } else if (pkt.type == OnlineInputPacket::kTypePhaseSync) {
      lastPollMs_ = 0;
      PollCurrentRoomAsync();
      ++stateVersion_;
    } else if (pkt.type == OnlineInputPacket::kTypeSideSync) {
      auto unpacked = UnpackControllersPacket(pkt.teamId);
      if (unpacked.empty()) {
        const int rSide = std::clamp((pkt.teamId & 0xF) - 1, -1, 1);
        const int rDev = (pkt.teamId >> 4) & 0xFF;
        unpacked.push_back({std::clamp(rDev, 0, 1), rSide});
      }
      int rSide = 0;
      int rDev = unpacked.empty() ? 0 : unpacked[0].deviceType;
      for (const auto& c : unpacked) {
        if (c.side != 0) {
          rSide = c.side;
          rDev = c.deviceType;
          break;
        }
      }
      {
        std::lock_guard<std::mutex> lock(mutex_);
        remoteControllers_ = std::move(unpacked);
      }
      remoteSideSelection_ = rSide;
      remoteDeviceType_ = rDev;
      hasRemoteSideSync_ = true;
      ++stateVersion_;
    } else if (pkt.type == OnlineInputPacket::kTypeStartMatch) {
      bool shouldClear = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!currentRoom_.roomId.empty() && !inOnlineMatch_.load()) {
          launchTeam1Id_ = currentRoom_.hostTeamId;
          launchTeam2Id_ = currentRoom_.guestTeamId;
          launchIsHost_ = (currentRoom_.hostUid == user_.uid);
          inOnlineMatch_ = true;
          pendingMatchLaunch_ = true;
          shouldClear = true;
          if (remoteHid_)
            remoteHid_->ResetInput();
          ++stateVersion_;
        }
      }
      if (shouldClear) {
        ClearMatchSnapshot();
      }
    } else if (pkt.type == OnlineInputPacket::kTypeInput) {
      if (remoteHid_) {
        remoteHid_->ApplyRemoteInput(pkt);
      }
    }
  }

  // Lounge keepalive: handshake & periodic Firestore poll
  bool inLounge = false;
  bool hasPeer = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    inLounge = user_.signedIn && !currentRoom_.roomId.empty() && !inOnlineMatch_.load();
    hasPeer = !currentRoom_.guestUid.empty();
  }
  if (inLounge) {
    if (now - lastPollMs_ >= 1000) {
      lastPollMs_ = now;
      PollCurrentRoomAsync();
    }
    if (hasPeer && (now - lastInputSendMs_ >= 1000)) {
      lastInputSendMs_ = now;
      SendP2PControlPacket(OnlineInputPacket::kTypeHandshake);
    }
    return;
  }

  // Active match input streaming (~60 Hz), ping RTT probe (1 Hz), and reconnect recovery
  if (inOnlineMatch_.load()) {
    if (remoteHid_) {
      remoteHid_->Process();
    }
    if (now - lastPingSentMs_ >= 1000) {
      lastPingSentMs_ = now;
      OnlineInputPacket ping{};
      ping.type = OnlineInputPacket::kTypePing;
      ping.sequence = static_cast<uint32_t>(now & 0xFFFFFFFFu);
      std::vector<uint8_t> bytes;
      SerializePacket(ping, bytes);
      std::string peerPuid;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!currentRoom_.roomId.empty() && user_.signedIn) {
          peerPuid = (currentRoom_.hostUid == user_.uid) ? currentRoom_.guestEosPuid
                                                         : currentRoom_.hostEosPuid;
        }
      }
      if (!peerPuid.empty() && eos_.IsLoggedIn()) {
        eos_.SendP2PPacket(peerPuid, bytes.data(), bytes.size(), false);
      }
      webrtc_.Send(bytes.data(), bytes.size());
      udp_.Send(bytes.data(), bytes.size());
    }
    if (lastPeerRxMs_ > 0 && (now - lastPeerRxMs_ > 3000)) {
      reconnecting_ = true;
      if (now - lastReconnectProbeMs_ >= 1500) {
        lastReconnectProbeMs_ = now;
        SendP2PControlPacket(OnlineInputPacket::kTypeHandshake);
        PollCurrentRoomAsync();
      }
    } else {
      reconnecting_ = false;
    }

    if (localController && !IsSpectator() && (now - lastInputSendMs_ >= 16)) {
    lastInputSendMs_ = now;
    OnlineInputPacket pkt;
    pkt.type = OnlineInputPacket::kTypeInput;
    pkt.sequence = ++sendSeq_;
    const Vector3 dir = localController->GetDirection();
    pkt.dirX = dir.coords[0];
    pkt.dirY = dir.coords[1];
    uint32_t mask = 0;
    for (int i = 0; i < e_ButtonFunction_Size; ++i) {
      if (localController->GetButton(static_cast<e_ButtonFunction>(i))) {
        mask |= (1u << i);
      }
    }
    pkt.buttonMask = mask;

    std::vector<uint8_t> bytes;
    SerializePacket(pkt, bytes);

    std::string peerPuid;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!currentRoom_.roomId.empty() && user_.signedIn) {
        peerPuid = (currentRoom_.hostUid == user_.uid) ? currentRoom_.guestEosPuid
                                                       : currentRoom_.hostEosPuid;
      }
    }
    if (!peerPuid.empty() && eos_.IsLoggedIn()) {
      eos_.SendP2PPacket(peerPuid, bytes.data(), bytes.size(), false);
    }
    webrtc_.Send(bytes.data(), bytes.size());
    udp_.Send(bytes.data(), bytes.size());
    }
  }
}

bool OnlineSession::ConsumePendingMatchLaunch(int& outTeam1Id, int& outTeam2Id, bool& outIsHost) {
  if (!pendingMatchLaunch_.exchange(false)) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  outTeam1Id = launchTeam1Id_;
  outTeam2Id = launchTeam2Id_;
  outIsHost = launchIsHost_;
  return true;
}

void OnlineSession::OnMatchEnded() {
  inOnlineMatch_ = false;
  pendingMatchLaunch_ = false;
  ClearMatchSnapshot();
  if (remoteHid_) {
    remoteHid_->ResetInput();
  }
  OnlineRoom r;
  OnlineUser u;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    r = currentRoom_;
    u = user_;
  }
  if (u.signedIn && !r.roomId.empty() && r.hostUid == u.uid) {
    RunAsync("Oda bekleme moduna aliniyor...", [this, r, u]() {
      OnlineConfig cfg;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        cfg = config_;
      }
      FirebaseClient fb(cfg);
      OnlineRoom latest;
      std::string err;
      if (fb.GetRoom(u, r.roomId, latest, err)) {
        latest.status = "waiting";
        latest.hostLoungeReady = false;
        latest.guestLoungeReady = false;
        latest.hostSideReady = false;
        latest.guestSideReady = false;
        latest.hostTeamReady = false;
        latest.guestTeamReady = false;
        latest.hostMatchReady = false;
        latest.guestMatchReady = false;
        latest.updatedAtMs = CurrentEpochMs();
        if (fb.UpdateRoom(u, latest, err)) {
          std::lock_guard<std::mutex> lock(mutex_);
          currentRoom_ = latest;
        }
      }
    });
  }
}

void OnlineSession::EnterSmokeOnlineGuestMode() {
  ClearMatchSnapshot();
  std::lock_guard<std::mutex> lock(mutex_);
  initialized_ = true;
  user_ = OnlineUser{};
  user_.signedIn = true;
  user_.uid = "smoke_guest";
  user_.username = "SmokeGuest";
  currentRoom_ = OnlineRoom{};
  currentRoom_.roomId = "smoke_room";
  currentRoom_.hostUid = "smoke_host";
  currentRoom_.guestUid = "smoke_guest";
  currentRoom_.status = "in_match";
  launchTeam1Id_ = currentRoom_.hostTeamId;
  launchTeam2Id_ = currentRoom_.guestTeamId;
  launchIsHost_ = false;
  inOnlineMatch_ = true;
  pendingMatchLaunch_ = false;
  localSideSelection_ = 1;
  remoteSideSelection_ = -1;
  if (remoteHid_) {
    remoteHid_->ResetInput();
  }
  ++stateVersion_;
}

bool OnlineSession::IsSignedIn() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return user_.signedIn;
}

bool OnlineSession::IsInRoom() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return !currentRoom_.roomId.empty();
}

bool OnlineSession::IsHost() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return user_.signedIn && !currentRoom_.roomId.empty() && currentRoom_.hostUid == user_.uid;
}

bool OnlineSession::IsPeerConnected() const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (lastPeerRxMs_ <= 0)
    return false;
  return (CurrentEpochMs() - lastPeerRxMs_) < 5000;
}

OnlineConfig OnlineSession::GetConfig() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return config_;
}

OnlineUser OnlineSession::GetUser() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return user_;
}

std::vector<OnlineRoom> OnlineSession::GetRooms() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return rooms_;
}

OnlineRoom OnlineSession::GetCurrentRoom() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return currentRoom_;
}

std::string OnlineSession::GetStatusMessage() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return statusMessage_;
}

std::string OnlineSession::GetErrorMessage() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return errorMessage_;
}

std::string OnlineSession::GetEosStatusText() const {
  if (webrtc_.IsAvailable()) {
    return webrtc_.GetStatusText();
  }
  return eos_.GetStatusText();
}

std::string OnlineSession::GetLocalEndpoint() const {
  return udp_.GetLocalEndpoint();
}

void OnlineSession::ClearMessages() {
  std::lock_guard<std::mutex> lock(mutex_);
  statusMessage_.clear();
  errorMessage_.clear();
  ++stateVersion_;
}

void OnlineSession::SetLocalSideSelection(int side) {
  localSideSelection_ = std::clamp(side, -1, 1);
  ++stateVersion_;
}

void OnlineSession::PublishLocalSideSelection(int side, int deviceType) {
  PublishLocalControllers({{std::clamp(deviceType, 0, 1), std::clamp(side, -1, 1)}});
}

void OnlineSession::PublishLocalControllers(const std::vector<SyncedController>& controllers) {
  std::vector<SyncedController> sanitized = controllers;
  for (auto& c : sanitized) {
    c.deviceType = std::clamp(c.deviceType, 0, 1);
    c.side = std::clamp(c.side, -1, 1);
  }
  if (sanitized.size() > 4)
    sanitized.resize(4);

  int primarySide = sanitized.empty() ? 0 : sanitized[0].side;
  int primaryDev = sanitized.empty() ? 0 : sanitized[0].deviceType;
  for (const auto& c : sanitized) {
    if (c.side != 0) {
      primarySide = c.side;
      primaryDev = c.deviceType;
      break;
    }
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    localControllers_ = sanitized;
  }
  localSideSelection_ = primarySide;
  localDeviceType_ = primaryDev;
  sideSyncDirty_ = true;
  ++stateVersion_;

  const int32_t packed = PackControllersPacket(sanitized);
  SendP2PControlPacket(OnlineInputPacket::kTypeSideSync, packed);
  UpdateMyControllersAsync(sanitized);
}

std::vector<SyncedController> OnlineSession::GetRemoteControllers() const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (hasRemoteSideSync_.load() && !remoteControllers_.empty()) {
    return remoteControllers_;
  }
  if (!currentRoom_.roomId.empty() && user_.signedIn) {
    const bool iAmHost = (currentRoom_.hostUid == user_.uid);
    const std::string& enc = iAmHost ? currentRoom_.guestControllers : currentRoom_.hostControllers;
    auto list = DecodeControllerList(enc);
    if (!list.empty())
      return list;
    const bool peerPresent = iAmHost ? !currentRoom_.guestUid.empty() : !currentRoom_.hostUid.empty();
    if (peerPresent) {
      return {{iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType,
               iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide}};
    }
  }
  return remoteControllers_;
}

void OnlineSession::SetLocalControllerIndex(int index) {
  localControllerIndex_ = std::max(0, index);
  ++stateVersion_;
}

}  // namespace online
