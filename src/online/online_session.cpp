#include "online_session.hpp"

#include <cstring>

#include "../hid/ihidevice.hpp"

namespace online {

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
  std::lock_guard<std::mutex> lock(mutex_);
  if (initialized_) {
    return;
  }
  config_.LoadFromFile();
  udp_.Initialize(config_.udpPort);
  eos_.Initialize(config_);
  initialized_ = true;
  ++stateVersion_;
}

void OnlineSession::Shutdown() {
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
  eos_.Shutdown();
  udp_.Shutdown();
  initialized_ = false;
}

void OnlineSession::RunAsync(const std::string& pendingStatus, std::function<void()> task) {
  EnsureInitialized();
  if (busy_.exchange(true)) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    errorMessage_.clear();
    statusMessage_ = pendingStatus;
    ++stateVersion_;
  }

  std::lock_guard<std::mutex> joinLock(workerJoinMutex_);
  if (worker_.joinable()) {
    worker_.join();
  }
  worker_ = std::thread([this, task = std::move(task)]() {
    task();
    busy_ = false;
    ++stateVersion_;
  });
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
  statusMessage_.clear();
  errorMessage_.clear();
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

    FirebaseClient fb(cfg);
    OnlineRoom created;
    std::string err;
    if (fb.CreateRoom(u, roomName, password, hostTeamId, endpoint, puid, lobbyId, created, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = std::move(created);
      lastPeerRxMs_ = 0;
      udp_.ClearRemoteEndpoint();
      localSideSelection_ = -1;
      remoteSideSelection_ = 1;
      remoteDeviceType_ = 0;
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
    OnlineRoom joined;
    std::string err;
    if (fb.JoinRoom(u, room, password, guestTeamId, endpoint, puid, joined, err)) {
      if (!joined.eosLobbyId.empty()) {
        eos_.JoinLobbyById(joined.eosLobbyId);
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
          sideSyncDirty_ = false;
          inOnlineMatch_ = true;
          pendingMatchLaunch_ = true;
          statusMessage_ = "Devam eden maca sonradan katiliniyor...";
        } else {
          const bool iAmHost = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = iAmHost ? -1 : 1;
          remoteSideSelection_ = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          hasRemoteSideSync_ = false;
          sideSyncDirty_ = false;
          statusMessage_ = "Odaya katildiniz: " + currentRoom_.roomName;
        }
        errorMessage_.clear();
      }
      SendP2PControlPacket(currentRoom_.status == "in_match" ? OnlineInputPacket::kTypeLateJoinSync
                                                            : OnlineInputPacket::kTypeHandshake,
                           guestTeamId);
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
    OnlineRoom joined;
    std::string err;
    if (fb.JoinRoomByKey(u, roomKey, password, guestTeamId, endpoint, puid, joined, err)) {
      if (!joined.eosLobbyId.empty()) {
        eos_.JoinLobbyById(joined.eosLobbyId);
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
          sideSyncDirty_ = false;
          inOnlineMatch_ = true;
          pendingMatchLaunch_ = true;
          statusMessage_ = "Key ile devam eden maca katiliniyor...";
        } else {
          const bool iAmHost = (currentRoom_.hostUid == user_.uid);
          localSideSelection_ = iAmHost ? -1 : 1;
          remoteSideSelection_ = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
          remoteDeviceType_ = iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
          hasRemoteSideSync_ = false;
          sideSyncDirty_ = false;
          statusMessage_ = "Key ile odaya katildiniz: " + currentRoom_.roomKey;
        }
        errorMessage_.clear();
      }
      SendP2PControlPacket(currentRoom_.status == "in_match" ? OnlineInputPacket::kTypeLateJoinSync
                                                            : OnlineInputPacket::kTypeHandshake,
                           guestTeamId);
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

  RunAsync(GetStatusMessage(), [this, roomCopy, userCopy]() {
    OnlineConfig cfg;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      cfg = config_;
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
      if (iAmHost) {
        latest.hostSide = localSideSelection_.load();
        latest.hostDeviceType = localDeviceType_.load();
      } else {
        latest.guestSide = localSideSelection_.load();
        latest.guestDeviceType = localDeviceType_.load();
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
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = OnlineRoom{};
      udp_.ClearRemoteEndpoint();
      errorMessage_ = "Oda kurucu tarafindan kapatildi.";
      return;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      const int prevPeerSide = iAmHost ? currentRoom_.guestSide : currentRoom_.hostSide;
      const int prevPeerDev =
          iAmHost ? currentRoom_.guestDeviceType : currentRoom_.hostDeviceType;
      const int nextPeerSide = iAmHost ? latest.guestSide : latest.hostSide;
      const int nextPeerDev = iAmHost ? latest.guestDeviceType : latest.hostDeviceType;
      currentRoom_ = latest;
      if (!hasRemoteSideSync_.load() || prevPeerSide != nextPeerSide || prevPeerDev != nextPeerDev) {
        remoteSideSelection_ = nextPeerSide;
        remoteDeviceType_ = nextPeerDev;
      }
      SyncPeerEndpointFromRoomLocked(currentRoom_, user_);
      if (!iAmHost && latest.status == "in_match" && !inOnlineMatch_.load()) {
        launchTeam1Id_ = latest.hostTeamId;
        launchTeam2Id_ = latest.guestTeamId;
        launchIsHost_ = false;
        inOnlineMatch_ = true;
        pendingMatchLaunch_ = true;
      }
    }
  });
}

void OnlineSession::UpdateMySideAsync(int side, int deviceType) {
  RunAsync(GetStatusMessage(), [this, side, deviceType]() {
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

    if (latest.hostUid == u.uid) {
      latest.hostSide = std::clamp(side, -1, 1);
      latest.hostDeviceType = deviceType;
    } else if (latest.guestUid == u.uid) {
      latest.guestSide = std::clamp(side, -1, 1);
      latest.guestDeviceType = deviceType;
    }
    latest.updatedAtMs = CurrentEpochMs();
    if (fb.UpdateRoom(u, latest, err)) {
      std::lock_guard<std::mutex> lock(mutex_);
      currentRoom_ = latest;
      sideSyncDirty_ = false;
    }
  });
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
      udp_.ClearRemoteEndpoint();
      inOnlineMatch_ = false;
      pendingMatchLaunch_ = false;
    }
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
        r.guestEndpoint.clear();
        r.guestEosPuid.clear();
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
  udp_.Send(bytes.data(), bytes.size());
}

void OnlineSession::TickGameLoop(IHIDevice* localController) {
  if (!initialized_) {
    return;
  }
  eos_.Tick();

  const int64_t now = CurrentEpochMs();

  // Receive packets from EOS P2P and UDP fallback
  uint8_t rxBuf[256];
  for (int iter = 0; iter < 16; ++iter) {
    std::string sender;
    int rxLen = eos_.ReceiveP2PPacket(rxBuf, sizeof(rxBuf), sender);
    bool fromUdp = false;
    if (rxLen <= 0) {
      rxLen = udp_.Receive(rxBuf, sizeof(rxBuf), sender);
      fromUdp = (rxLen > 0);
    }
    if (rxLen <= 0) {
      break;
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
    } else if (pkt.type == OnlineInputPacket::kTypeSideSync) {
      const int rSide = std::clamp((pkt.teamId & 0xF) - 1, -1, 1);
      const int rDev = (pkt.teamId >> 4) & 0xFF;
      remoteSideSelection_ = rSide;
      remoteDeviceType_ = rDev;
      hasRemoteSideSync_ = true;
      ++stateVersion_;
    } else if (pkt.type == OnlineInputPacket::kTypeStartMatch) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!currentRoom_.roomId.empty() && currentRoom_.hostUid != user_.uid &&
          !inOnlineMatch_.load()) {
        launchTeam1Id_ = currentRoom_.hostTeamId;
        launchTeam2Id_ = currentRoom_.guestTeamId;
        launchIsHost_ = false;
        inOnlineMatch_ = true;
        pendingMatchLaunch_ = true;
        if (remoteHid_)
          remoteHid_->ResetInput();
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
    if (now - lastPollMs_ >= 2000) {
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
        latest.updatedAtMs = CurrentEpochMs();
        if (fb.UpdateRoom(u, latest, err)) {
          std::lock_guard<std::mutex> lock(mutex_);
          currentRoom_ = latest;
        }
      }
    });
  }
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
  const int clampedSide = std::clamp(side, -1, 1);
  const int clampedDev = std::clamp(deviceType, 0, 1);
  localSideSelection_ = clampedSide;
  localDeviceType_ = clampedDev;
  sideSyncDirty_ = true;
  ++stateVersion_;

  const int32_t packed = (clampedSide + 1) | ((clampedDev & 0xFF) << 4);
  SendP2PControlPacket(OnlineInputPacket::kTypeSideSync, packed);
  UpdateMySideAsync(clampedSide, clampedDev);
}

void OnlineSession::SetLocalControllerIndex(int index) {
  localControllerIndex_ = std::max(0, index);
  ++stateVersion_;
}

}  // namespace online
