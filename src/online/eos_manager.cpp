#include "eos_manager.hpp"

namespace online {

struct EosManager::Impl {};

EosManager::~EosManager() {
  Shutdown();
}

void EosManager::RunLoop(OnlineConfig config) {
  (void)config;
}

bool EosManager::Initialize(const OnlineConfig& config) {
  (void)config;
  std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
  std::lock_guard<std::mutex> lock(mutex_);
  platformReady_.store(false);
  loggedIn_.store(false);
  sdkInitialized_.store(false);
  running_.store(false);
  initDone_.store(true);
  initResult_ = false;
  statusText_ = "WebRTC P2P + Firebase/WS";
  return false;
}

void EosManager::Tick() {}

void EosManager::Shutdown() {
  std::lock_guard<std::mutex> lifecycleLock(lifecycleMutex_);
  if (eosThread_.joinable()) {
    stopRequested_.store(true);
    cv_.notify_all();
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
  return false;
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
  (void)roomKey;
  (void)maxMembers;
}

void EosManager::JoinLobbyById(const std::string& lobbyId) {
  (void)lobbyId;
}

void EosManager::LeaveLobby() {}

bool EosManager::SendP2PPacket(const std::string& remotePuid, const void* data, size_t size,
                               bool reliable) {
  (void)remotePuid;
  (void)data;
  (void)size;
  (void)reliable;
  return false;
}

int EosManager::ReceiveP2PPacket(void* outData, uint32_t maxSize, std::string& outSenderPuid) {
  (void)outData;
  (void)maxSize;
  outSenderPuid.clear();
  return 0;
}

}  // namespace online
