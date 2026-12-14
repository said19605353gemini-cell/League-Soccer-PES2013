#ifndef _HPP_ONLINE_EOS_MANAGER
#define _HPP_ONLINE_EOS_MANAGER

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "online_types.hpp"

namespace online {

class EosManager {
public:
  EosManager() = default;
  ~EosManager();

  EosManager(const EosManager&) = delete;
  EosManager& operator=(const EosManager&) = delete;

  bool Initialize(const OnlineConfig& config);
  void Tick();
  void Shutdown();

  bool IsSdkLinked() const;
  bool IsPlatformReady() const { return platformReady_.load(); }
  bool IsLoggedIn() const { return loggedIn_.load(); }

  std::string GetLocalPuidString() const;
  std::string GetCurrentLobbyId() const;
  std::string GetStatusText() const;

  void CreateLobby(const std::string& roomKey, uint32_t maxMembers);
  void JoinLobbyById(const std::string& lobbyId);
  void LeaveLobby();

  bool SendP2PPacket(const std::string& remotePuid, const void* data, size_t size,
                     bool reliable = false);
  int ReceiveP2PPacket(void* outData, uint32_t maxSize, std::string& outSenderPuid);

  struct Impl;

private:
  struct OutgoingCommand {
    enum class Type { CreateLobby, JoinLobbyById, LeaveLobby, SendPacket };
    Type type = Type::SendPacket;
    std::string strArg;
    uint32_t u32Arg = 0;
    bool boolArg = false;
    std::vector<uint8_t> payload;
  };

  struct IncomingPacket {
    std::string senderPuid;
    std::vector<uint8_t> data;
  };

  void RunLoop(OnlineConfig config);

  mutable std::mutex lifecycleMutex_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread eosThread_;

  std::deque<OutgoingCommand> txQueue_;
  std::deque<IncomingPacket> rxQueue_;

  std::atomic<bool> running_{false};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> initDone_{false};
  bool initResult_ = false;

  std::atomic<bool> sdkInitialized_{false};
  std::atomic<bool> platformReady_{false};
  std::atomic<bool> loggedIn_{false};

  std::string localPuidStr_;
  std::string currentLobbyId_;
  std::string statusText_ = "EOS SDK v1.20.1.2";
};

}  // namespace online

#endif
