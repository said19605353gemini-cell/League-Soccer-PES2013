#include "eos_manager.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifdef GF_USE_EOS_SDK
#include "eos_connect.h"
#include "eos_init.h"
#include "eos_lobby.h"
#include "eos_p2p.h"
#include "eos_sdk.h"
#include "eos_version.h"
#endif

namespace online {

struct EosManager::Impl {
#ifdef GF_USE_EOS_SDK
  EOS_HPlatform platform = nullptr;
  EOS_HConnect connect = nullptr;
  EOS_HLobby lobby = nullptr;
  EOS_HP2P p2p = nullptr;
  EOS_ProductUserId localUserId = nullptr;
  EOS_NotificationId connReqNotifyId = EOS_INVALID_NOTIFICATIONID;
  std::string localPuidStr;
  std::string currentLobbyId;
  std::string pendingRoomKey;
  EosManager* owner = nullptr;
#endif
};

#ifdef GF_USE_EOS_SDK
namespace {

constexpr const char* kEosSocketName = "LeagueSoccerP2P";
constexpr size_t kMaxRxQueueSize = 128;
constexpr size_t kMaxTxQueueSize = 256;

std::string PuidToString(EOS_ProductUserId user) {
  if (!user || !EOS_ProductUserId_IsValid(user)) {
    return "";
  }
  char buf[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
  int32_t len = sizeof(buf);
  if (EOS_ProductUserId_ToString(user, buf, &len) == EOS_EResult::EOS_Success) {
    return std::string(buf);
  }
  return "";
}

EOS_P2P_SocketId MakeSocketId() {
  EOS_P2P_SocketId sock{};
  sock.ApiVersion = EOS_P2P_SOCKETID_API_LATEST;
  std::snprintf(sock.SocketName, sizeof(sock.SocketName), "%s", kEosSocketName);
  return sock;
}

void EOS_CALL OnIncomingP2PRequest(const EOS_P2P_OnIncomingConnectionRequestInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (!impl->p2p)
    return;
  EOS_P2P_AcceptConnectionOptions opts{};
  opts.ApiVersion = EOS_P2P_ACCEPTCONNECTION_API_LATEST;
  opts.LocalUserId = data->LocalUserId;
  opts.RemoteUserId = data->RemoteUserId;
  opts.SocketId = data->SocketId;
  EOS_P2P_AcceptConnection(impl->p2p, &opts);
}

void StartDeviceIdLogin(EosManager::Impl* impl);

void EOS_CALL OnConnectCreateUser(const EOS_Connect_CreateUserCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success) {
    impl->localUserId = data->LocalUserId;
    impl->localPuidStr = PuidToString(data->LocalUserId);
  }
}

void EOS_CALL OnConnectLogin(const EOS_Connect_LoginCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success) {
    impl->localUserId = data->LocalUserId;
    impl->localPuidStr = PuidToString(data->LocalUserId);
  } else if (data->ResultCode == EOS_EResult::EOS_InvalidUser &&
             data->ContinuanceToken != nullptr) {
    EOS_Connect_CreateUserOptions cuOpts{};
    cuOpts.ApiVersion = EOS_CONNECT_CREATEUSER_API_LATEST;
    cuOpts.ContinuanceToken = data->ContinuanceToken;
    EOS_Connect_CreateUser(impl->connect, &cuOpts, impl, &OnConnectCreateUser);
  }
}

void EOS_CALL OnCreateDeviceId(const EOS_Connect_CreateDeviceIdCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success ||
      data->ResultCode == EOS_EResult::EOS_DuplicateNotAllowed) {
    StartDeviceIdLogin(impl);
  }
}

void StartDeviceIdLogin(EosManager::Impl* impl) {
  if (!impl || !impl->connect)
    return;
  EOS_Connect_Credentials creds{};
  creds.ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST;
  creds.Token = nullptr;
  creds.Type = EOS_EExternalCredentialType::EOS_ECT_DEVICEID_ACCESS_TOKEN;

  EOS_Connect_UserLoginInfo loginInfo{};
  loginInfo.ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST;
  loginInfo.DisplayName = "LeagueSoccerPlayer";
  loginInfo.NsaIdToken = nullptr;

  EOS_Connect_LoginOptions loginOpts{};
  loginOpts.ApiVersion = EOS_CONNECT_LOGIN_API_LATEST;
  loginOpts.Credentials = &creds;
  loginOpts.UserLoginInfo = &loginInfo;
  EOS_Connect_Login(impl->connect, &loginOpts, impl, &OnConnectLogin);
}

void EOS_CALL OnLobbyCreated(const EOS_Lobby_CreateLobbyCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success && data->LobbyId) {
    impl->currentLobbyId = data->LobbyId;
  }
}

void EOS_CALL OnLobbyJoined(const EOS_Lobby_JoinLobbyByIdCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success && data->LobbyId) {
    impl->currentLobbyId = data->LobbyId;
  }
}

void EOS_CALL OnLobbyLeft(const EOS_Lobby_LeaveLobbyCallbackInfo* data) {
  if (!data || !data->ClientData)
    return;
  auto* impl = static_cast<EosManager::Impl*>(data->ClientData);
  if (data->ResultCode == EOS_EResult::EOS_Success) {
    impl->currentLobbyId.clear();
  }
}

}  // namespace
#endif

EosManager::~EosManager() {
  Shutdown();
}

void EosManager::RunLoop(OnlineConfig config) {
#ifdef GF_USE_EOS_SDK
#ifdef _WIN32
  HMODULE eosModule = LoadLibraryA("EOSSDK-Win64-Shipping.dll");
  if (!eosModule) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      sdkInitialized_.store(false);
      initResult_ = false;
      statusText_ = "EOS DLL yuklenemedi - UDP P2P aktif";
      initDone_.store(true);
    }
    cv_.notify_all();
    running_.store(false);
    return;
  }
#endif
  Impl impl;
  impl.owner = this;

  EOS_InitializeOptions initOpts{};
  initOpts.ApiVersion = EOS_INITIALIZE_API_LATEST;
  initOpts.ProductName = "LeagueSoccer";
  initOpts.ProductVersion = kOnlineGameVersion;

  EOS_EResult initRes = EOS_Initialize(&initOpts);
  const bool sdkOk =
      (initRes == EOS_EResult::EOS_Success || initRes == EOS_EResult::EOS_AlreadyConfigured);

  if (!sdkOk) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      sdkInitialized_.store(false);
      initResult_ = false;
      statusText_ = "EOS SDK baslatilamadi (UDP P2P aktif)";
      initDone_.store(true);
    }
    cv_.notify_all();
    running_.store(false);
    return;
  }

  sdkInitialized_.store(true);

  if (!config.HasEosCredentials()) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      initResult_ = true;
      statusText_ = "EOS SDK v1.20.1.2 Hazir (UDP P2P Aktif)";
      initDone_.store(true);
    }
    cv_.notify_all();

    while (!stopRequested_.load()) {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait_for(lock, std::chrono::milliseconds(25),
                   [this]() { return stopRequested_.load(); });
    }

    EOS_Shutdown();
    sdkInitialized_.store(false);
    running_.store(false);
    return;
  }

  EOS_Platform_Options platOpts{};
  platOpts.ApiVersion = EOS_PLATFORM_OPTIONS_API_LATEST;
  platOpts.ProductId = config.eosProductId.c_str();
  platOpts.SandboxId = config.eosSandboxId.c_str();
  platOpts.DeploymentId = config.eosDeploymentId.c_str();
  platOpts.ClientCredentials.ClientId = config.eosClientId.c_str();
  platOpts.ClientCredentials.ClientSecret = config.eosClientSecret.c_str();
  platOpts.bIsServer = EOS_FALSE;
  platOpts.Flags = EOS_PF_DISABLE_OVERLAY | EOS_PF_DISABLE_SOCIAL_OVERLAY;

  impl.platform = EOS_Platform_Create(&platOpts);
  if (!impl.platform) {
    EOS_Shutdown();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      sdkInitialized_.store(false);
      platformReady_.store(false);
      initResult_ = false;
      statusText_ = "EOS Platform olusturulamadi (UDP P2P aktif)";
      initDone_.store(true);
    }
    cv_.notify_all();
    running_.store(false);
    return;
  }

  impl.connect = EOS_Platform_GetConnectInterface(impl.platform);
  impl.lobby = EOS_Platform_GetLobbyInterface(impl.platform);
  impl.p2p = EOS_Platform_GetP2PInterface(impl.platform);

  {
    std::lock_guard<std::mutex> lock(mutex_);
    platformReady_.store(true);
    initResult_ = true;
    statusText_ = "EOS SDK v1.20.1.2 Baglaniyor...";
    initDone_.store(true);
  }
  cv_.notify_all();

  if (impl.connect) {
    EOS_Connect_CreateDeviceIdOptions devOpts{};
    devOpts.ApiVersion = EOS_CONNECT_CREATEDEVICEID_API_LATEST;
    devOpts.DeviceModel = "Windows PC";
    EOS_Connect_CreateDeviceId(impl.connect, &devOpts, &impl, &OnCreateDeviceId);
  }

  while (!stopRequested_.load()) {
    std::deque<OutgoingCommand> localCommands;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait_for(lock, std::chrono::milliseconds(12), [this]() {
        return stopRequested_.load() || !txQueue_.empty();
      });
      if (stopRequested_.load()) {
        break;
      }
      localCommands.swap(txQueue_);
    }

    // Dispatch queued lobby & P2P commands strictly on this EOS owner thread.
    for (const auto& cmd : localCommands) {
      if (stopRequested_.load()) {
        break;
      }
      switch (cmd.type) {
        case OutgoingCommand::Type::CreateLobby: {
          if (impl.lobby && impl.localUserId) {
            impl.pendingRoomKey = cmd.strArg;
            EOS_Lobby_CreateLobbyOptions opts{};
            opts.ApiVersion = EOS_LOBBY_CREATELOBBY_API_LATEST;
            opts.LocalUserId = impl.localUserId;
            opts.MaxLobbyMembers = cmd.u32Arg;
            opts.PermissionLevel = EOS_ELobbyPermissionLevel::EOS_LPL_PUBLICADVERTISED;
            opts.bPresenceEnabled = EOS_FALSE;
            opts.bAllowInvites = EOS_TRUE;
            opts.BucketId = "LeagueSoccer040";
            opts.bDisableHostMigration = EOS_TRUE;
            opts.bEnableRTCRoom = EOS_FALSE;
            opts.bEnableJoinById = EOS_TRUE;
            EOS_Lobby_CreateLobby(impl.lobby, &opts, &impl, &OnLobbyCreated);
          }
          break;
        }
        case OutgoingCommand::Type::JoinLobbyById: {
          if (impl.lobby && impl.localUserId && !cmd.strArg.empty()) {
            EOS_Lobby_JoinLobbyByIdOptions opts{};
            opts.ApiVersion = EOS_LOBBY_JOINLOBBYBYID_API_LATEST;
            opts.LobbyId = cmd.strArg.c_str();
            opts.LocalUserId = impl.localUserId;
            opts.bPresenceEnabled = EOS_FALSE;
            EOS_Lobby_JoinLobbyById(impl.lobby, &opts, &impl, &OnLobbyJoined);
          }
          break;
        }
        case OutgoingCommand::Type::LeaveLobby: {
          if (impl.lobby && impl.localUserId && !impl.currentLobbyId.empty()) {
            EOS_Lobby_LeaveLobbyOptions opts{};
            opts.ApiVersion = EOS_LOBBY_LEAVELOBBY_API_LATEST;
            opts.LocalUserId = impl.localUserId;
            opts.LobbyId = impl.currentLobbyId.c_str();
            EOS_Lobby_LeaveLobby(impl.lobby, &opts, &impl, &OnLobbyLeft);
          }
          break;
        }
        case OutgoingCommand::Type::SendPacket: {
          if (impl.p2p && impl.localUserId && !cmd.strArg.empty() && !cmd.payload.empty()) {
            EOS_ProductUserId remoteUser = EOS_ProductUserId_FromString(cmd.strArg.c_str());
            if (EOS_ProductUserId_IsValid(remoteUser)) {
              EOS_P2P_SocketId sock = MakeSocketId();
              EOS_P2P_SendPacketOptions opts{};
              opts.ApiVersion = EOS_P2P_SENDPACKET_API_LATEST;
              opts.LocalUserId = impl.localUserId;
              opts.RemoteUserId = remoteUser;
              opts.SocketId = &sock;
              opts.Channel = 0;
              opts.DataLengthBytes = static_cast<uint32_t>(cmd.payload.size());
              opts.Data = cmd.payload.data();
              opts.bAllowDelayedDelivery = EOS_TRUE;
              opts.Reliability = cmd.boolArg
                                     ? EOS_EPacketReliability::EOS_PR_ReliableOrdered
                                     : EOS_EPacketReliability::EOS_PR_UnreliableUnordered;
              opts.bDisableAutoAcceptConnection = EOS_FALSE;
              EOS_P2P_SendPacket(impl.p2p, &opts);
            }
          }
          break;
        }
      }
    }

    if (stopRequested_.load()) {
      break;
    }

    EOS_Platform_Tick(impl.platform);

    bool becameLoggedIn = false;
    if (!loggedIn_.load() && impl.localUserId && EOS_ProductUserId_IsValid(impl.localUserId)) {
      loggedIn_.store(true);
      becameLoggedIn = true;
      if (impl.p2p && impl.connReqNotifyId == EOS_INVALID_NOTIFICATIONID) {
        EOS_P2P_SocketId sock = MakeSocketId();
        EOS_P2P_AddNotifyPeerConnectionRequestOptions reqOpts{};
        reqOpts.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONREQUEST_API_LATEST;
        reqOpts.LocalUserId = impl.localUserId;
        reqOpts.SocketId = &sock;
        impl.connReqNotifyId = EOS_P2P_AddNotifyPeerConnectionRequest(
            impl.p2p, &reqOpts, &impl, &OnIncomingP2PRequest);
      }
    }

    std::vector<IncomingPacket> receivedBatch;
    if (impl.p2p && impl.localUserId) {
      for (int i = 0; i < 32; ++i) {
        EOS_P2P_GetNextReceivedPacketSizeOptions sizeOpts{};
        sizeOpts.ApiVersion = EOS_P2P_GETNEXTRECEIVEDPACKETSIZE_API_LATEST;
        sizeOpts.LocalUserId = impl.localUserId;
        sizeOpts.RequestedChannel = nullptr;
        uint32_t nextSize = 0;
        if (EOS_P2P_GetNextReceivedPacketSize(impl.p2p, &sizeOpts, &nextSize) !=
                EOS_EResult::EOS_Success ||
            nextSize == 0) {
          break;
        }

        std::vector<uint8_t> buf(std::min<uint32_t>(nextSize, 65536u));
        EOS_P2P_ReceivePacketOptions rxOpts{};
        rxOpts.ApiVersion = EOS_P2P_RECEIVEPACKET_API_LATEST;
        rxOpts.LocalUserId = impl.localUserId;
        rxOpts.MaxDataSizeBytes = static_cast<uint32_t>(buf.size());
        rxOpts.RequestedChannel = nullptr;

        EOS_ProductUserId peer = nullptr;
        EOS_P2P_SocketId sock{};
        uint8_t channel = 0;
        uint32_t written = 0;
        if (EOS_P2P_ReceivePacket(impl.p2p, &rxOpts, &peer, &sock, &channel, buf.data(),
                                  &written) != EOS_EResult::EOS_Success) {
          break;
        }
        buf.resize(written);
        IncomingPacket pkt;
        pkt.senderPuid = PuidToString(peer);
        pkt.data = std::move(buf);
        receivedBatch.push_back(std::move(pkt));
      }
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (becameLoggedIn) {
        statusText_ = "EOS SDK v1.20.1.2 Bagli";
      }
      if (localPuidStr_ != impl.localPuidStr) {
        localPuidStr_ = impl.localPuidStr;
      }
      if (currentLobbyId_ != impl.currentLobbyId) {
        currentLobbyId_ = impl.currentLobbyId;
      }
      for (auto& pkt : receivedBatch) {
        if (rxQueue_.size() >= kMaxRxQueueSize) {
          rxQueue_.pop_front();
        }
        rxQueue_.push_back(std::move(pkt));
      }
    }
  }

  if (impl.p2p && impl.connReqNotifyId != EOS_INVALID_NOTIFICATIONID) {
    EOS_P2P_RemoveNotifyPeerConnectionRequest(impl.p2p, impl.connReqNotifyId);
    impl.connReqNotifyId = EOS_INVALID_NOTIFICATIONID;
  }
  if (impl.platform) {
    EOS_Platform_Release(impl.platform);
    impl.platform = nullptr;
  }
  impl.connect = nullptr;
  impl.lobby = nullptr;
  impl.p2p = nullptr;
  impl.localUserId = nullptr;

  if (sdkInitialized_.load()) {
    EOS_Shutdown();
    sdkInitialized_.store(false);
  }
  platformReady_.store(false);
  loggedIn_.store(false);
  running_.store(false);
#else
  (void)config;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    initResult_ = false;
    statusText_ = "UDP P2P Aktif";
    initDone_.store(true);
  }
  cv_.notify_all();
  running_.store(false);
#endif
}

bool EosManager::Initialize(const OnlineConfig& config) {
  std::lock_guard<std::mutex> lifeLock(lifecycleMutex_);
  if (running_.load()) {
    return sdkInitialized_.load();
  }
  if (eosThread_.joinable()) {
    eosThread_.join();
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopRequested_.store(false);
    initDone_.store(false);
    initResult_ = false;
    txQueue_.clear();
    rxQueue_.clear();
    localPuidStr_.clear();
    currentLobbyId_.clear();
    platformReady_.store(false);
    loggedIn_.store(false);
    sdkInitialized_.store(false);
  }

  running_.store(true);
  eosThread_ = std::thread(&EosManager::RunLoop, this, config);

  std::unique_lock<std::mutex> lock(mutex_);
  cv_.wait(lock, [this]() { return initDone_.load() || !running_.load(); });
  return initResult_;
}

void EosManager::Tick() {
  // All EOS_Platform_Tick calls execute on eosThread_ for strict SDK thread affinity.
}

void EosManager::Shutdown() {
  std::lock_guard<std::mutex> lifeLock(lifecycleMutex_);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopRequested_.store(true);
  }
  cv_.notify_all();

  if (eosThread_.joinable()) {
    eosThread_.join();
  }

  std::lock_guard<std::mutex> lock(mutex_);
  txQueue_.clear();
  rxQueue_.clear();
  localPuidStr_.clear();
  currentLobbyId_.clear();
  platformReady_.store(false);
  loggedIn_.store(false);
  sdkInitialized_.store(false);
  running_.store(false);
}

bool EosManager::IsSdkLinked() const {
#ifdef GF_USE_EOS_SDK
  return true;
#else
  return false;
#endif
}

std::string EosManager::GetLocalPuidString() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return localPuidStr_;
}

std::string EosManager::GetCurrentLobbyId() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return currentLobbyId_;
}

std::string EosManager::GetStatusText() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return statusText_;
}

void EosManager::CreateLobby(const std::string& roomKey, uint32_t maxMembers) {
#ifdef GF_USE_EOS_SDK
  if (!platformReady_.load() || !loggedIn_.load() || stopRequested_.load()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_.load() || txQueue_.size() >= kMaxTxQueueSize) {
      return;
    }
    OutgoingCommand cmd;
    cmd.type = OutgoingCommand::Type::CreateLobby;
    cmd.strArg = roomKey;
    cmd.u32Arg = maxMembers;
    txQueue_.push_back(std::move(cmd));
  }
  cv_.notify_one();
#else
  (void)roomKey;
  (void)maxMembers;
#endif
}

void EosManager::JoinLobbyById(const std::string& lobbyId) {
#ifdef GF_USE_EOS_SDK
  if (!platformReady_.load() || !loggedIn_.load() || stopRequested_.load() || lobbyId.empty()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_.load() || txQueue_.size() >= kMaxTxQueueSize) {
      return;
    }
    OutgoingCommand cmd;
    cmd.type = OutgoingCommand::Type::JoinLobbyById;
    cmd.strArg = lobbyId;
    txQueue_.push_back(std::move(cmd));
  }
  cv_.notify_one();
#else
  (void)lobbyId;
#endif
}

void EosManager::LeaveLobby() {
#ifdef GF_USE_EOS_SDK
  if (!platformReady_.load() || !loggedIn_.load() || stopRequested_.load()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_.load() || currentLobbyId_.empty() || txQueue_.size() >= kMaxTxQueueSize) {
      return;
    }
    OutgoingCommand cmd;
    cmd.type = OutgoingCommand::Type::LeaveLobby;
    txQueue_.push_back(std::move(cmd));
  }
  cv_.notify_one();
#endif
}

bool EosManager::SendP2PPacket(const std::string& remotePuid, const void* data, size_t size,
                               bool reliable) {
#ifdef GF_USE_EOS_SDK
  if (!platformReady_.load() || !loggedIn_.load() || stopRequested_.load() ||
      remotePuid.empty() || !data || size == 0) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_.load() || txQueue_.size() >= kMaxTxQueueSize) {
      return false;
    }
    OutgoingCommand cmd;
    cmd.type = OutgoingCommand::Type::SendPacket;
    cmd.strArg = remotePuid;
    cmd.boolArg = reliable;
    const auto* bytes = static_cast<const uint8_t*>(data);
    cmd.payload.assign(bytes, bytes + size);
    txQueue_.push_back(std::move(cmd));
  }
  cv_.notify_one();
  return true;
#else
  (void)remotePuid;
  (void)data;
  (void)size;
  (void)reliable;
  return false;
#endif
}

int EosManager::ReceiveP2PPacket(void* outData, uint32_t maxSize, std::string& outSenderPuid) {
  outSenderPuid.clear();
  if (!outData || maxSize == 0) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (rxQueue_.empty()) {
    return 0;
  }
  IncomingPacket pkt = std::move(rxQueue_.front());
  rxQueue_.pop_front();
  const size_t copyBytes = std::min<size_t>(maxSize, pkt.data.size());
  if (copyBytes > 0) {
    std::memcpy(outData, pkt.data.data(), copyBytes);
  }
  outSenderPuid = std::move(pkt.senderPuid);
  return static_cast<int>(copyBytes);
}

}  // namespace online
