#ifndef _HPP_ONLINE_SESSION
#define _HPP_ONLINE_SESSION

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "eos_manager.hpp"
#include "firebase_client.hpp"
#include "online_hid.hpp"
#include "online_types.hpp"
#include "udp_p2p_transport.hpp"
#include "webrtc_transport.hpp"
#include "ws_signaling.hpp"

class IHIDevice;

namespace online {

class OnlineSession {
public:
  static OnlineSession& GetInstance();

  OnlineSession(const OnlineSession&) = delete;
  OnlineSession& operator=(const OnlineSession&) = delete;

  void EnsureInitialized();
  void Shutdown();

  // Async user / lobby actions (non-blocking for 60 FPS UI)
  void SignInGuestAsync(const std::string& desiredName);
  void RegisterMemberAsync(const std::string& username, const std::string& password);
  void LoginMemberAsync(const std::string& username, const std::string& password);
  void SignOut();

  void RefreshRoomsAsync();
  void CreateRoomAsync(const std::string& roomName, const std::string& password, int hostTeamId);
  void JoinRoomAsync(const OnlineRoom& room, const std::string& password, int guestTeamId);
  void JoinRoomByKeyAsync(const std::string& roomKey, const std::string& password, int guestTeamId);
  void PollCurrentRoomAsync();
  void UpdateMyTeamAsync(int teamId);
  void SetLoungeReadyAsync(bool ready);
  void SetSideReadyAsync(bool ready, const std::vector<SyncedController>& controllers);
  void SetTeamReadyAsync(int teamId, bool ready);
  void LaunchOnlineMatchNowAsync();
  void MarkInOnlineMatch();
  void StartMatchAsync();
  void LeaveRoomAsync();
  void PublishMatchOptions(int durationTenths, int difficultyTenths, int stadium, int ball,
                           int timeOfDay, int weather, int homeKit, int awayKit);
  bool GetPendingRestoreMatchState(int& outScore0, int& outScore1, int64_t& outMatchTimeMs,
                                   int& outMatchPhase) const;
  void NotifyMatchSceneLoaded();
  bool IsRemoteMatchSceneReady() const { return remoteMatchSceneLoaded_.load(); }
  bool ConsumeRemoteSceneJustJoined();
  void SendMatchPauseControl(bool paused);
  bool ConsumeRemotePauseCommand(bool& outPaused);
  bool ConsumeOnlineDisconnectPause(std::string& outReason);
  bool ConsumeForceReturnToOnlineLobby(std::string& outReason);
  void ReportLiveMatchProgress(int score0, int score1, int64_t matchTimeMs, int matchPhase,
                               bool forceUpload = false);
  void HandleIntentionalMatchExit();

  // Game loop hooks
  void TickGameLoop(IHIDevice* localController);
  bool ConsumePendingMatchLaunch(int& outTeam1Id, int& outTeam2Id, bool& outIsHost);
  void OnMatchEnded();
  void EnterSmokeOnlineGuestMode();

  // Host-authoritative match state synchronization
  void SendMatchSnapshot(const OnlineMatchSnapshot& snap);
  bool GetLatestMatchSnapshot(OnlineMatchSnapshot& outSnap) const;
  void ClearMatchSnapshot();

  // Thread-safe state inspection for UI
  bool IsBusy() const { return busy_.load(); }
  bool IsSignedIn() const;
  bool IsInRoom() const;
  bool IsHost() const;
  bool IsInOnlineMatch() const { return inOnlineMatch_.load(); }
  bool IsPeerConnected() const;
  uint64_t GetStateVersion() const { return stateVersion_.load(); }

  OnlineConfig GetConfig() const;
  OnlineUser GetUser() const;
  std::vector<OnlineRoom> GetRooms() const;
  OnlineRoom GetCurrentRoom() const;
  std::string GetStatusMessage() const;
  std::string GetErrorMessage() const;
  std::string GetEosStatusText() const;
  std::string GetLocalEndpoint() const;
  void ClearMessages();

  // Side selection & live telemetry
  void SetLocalSideSelection(int side);  // -1: Home, 0: Spectator, 1: Away
  int GetLocalSideSelection() const { return localSideSelection_.load(); }
  void PublishLocalSideSelection(int side, int deviceType);
  void PublishLocalControllers(const std::vector<SyncedController>& controllers);
  void UpdateMySideAsync(int side, int deviceType);
  void UpdateMyControllersAsync(const std::vector<SyncedController>& controllers);
  std::vector<SyncedController> GetRemoteControllers() const;
  int GetLocalDeviceType() const { return localDeviceType_.load(); }
  int GetRemoteSideSelection() const { return remoteSideSelection_.load(); }
  int GetRemoteDeviceType() const { return remoteDeviceType_.load(); }
  bool HasRemoteSideSync() const { return hasRemoteSideSync_.load(); }
  void SetLocalControllerIndex(int index);
  int GetLocalControllerIndex() const { return localControllerIndex_.load(); }
  bool IsSpectator() const { return localSideSelection_.load() == 0; }
  int GetPingMs() const { return pingMs_.load(); }
  bool IsReconnecting() const { return reconnecting_.load(); }

  NetworkHIDevice* GetRemoteController() { return remoteHid_; }

  // Quick Emotes relayed via Cloudflare Worker WebSocket signaling
  bool SendEmote(int emoteId);
  bool ConsumePendingEmote(std::string& outDisplay);

  // Firebase ELO & W/L/D match result persistence
  void RecordOnlineMatchResultAsync(bool isWin, bool isDraw);

private:
  struct PendingTask {
    std::string pendingStatus;
    std::function<void()> fn;
  };

  OnlineSession();
  ~OnlineSession();

  void RunAsync(const std::string& pendingStatus, std::function<void()> task,
                bool dropIfBusy = false);
  void WorkerLoop();
  void SyncPeerEndpointFromRoomLocked(const OnlineRoom& room, const OnlineUser& user);
  void SendP2PControlPacket(uint8_t packetType, int32_t teamId = 0);
  void HandlePeerDroppedInMatch(bool peerLeftGracefully);
  void EvictGuestOnDropAsync(bool preMatchResetToWaiting);
  void MigrateGuestToHostAsync(bool preMatchResetToWaiting);
  void UploadLiveProgressAsync();
  void HandleIncomingWsMessage(const std::string& msg);

  mutable std::mutex emoteMutex_;
  std::deque<std::string> pendingEmotes_;

  mutable std::mutex mutex_;
  OnlineConfig config_;
  EosManager eos_;
  UdpP2PTransport udp_;
  WebRtcTransport webrtc_;
  WsSignalingClient wsSignaling_;
  NetworkHIDevice* remoteHid_ = nullptr;

  OnlineUser user_;
  std::vector<OnlineRoom> rooms_;
  OnlineRoom currentRoom_;
  std::string appliedRemoteAnswer_;
  std::string appliedRemoteOffer_;
  std::vector<SyncedController> localControllers_{{0, -1}};
  std::vector<SyncedController> remoteControllers_{{0, 1}};
  std::string statusMessage_;
  std::string errorMessage_;

  std::atomic<bool> initialized_{false};
  std::atomic<bool> shuttingDown_{false};
  std::atomic<bool> busy_{false};
  std::atomic<bool> inOnlineMatch_{false};
  std::atomic<bool> pendingMatchLaunch_{false};
  std::atomic<uint64_t> stateVersion_{1};
  std::atomic<int> localSideSelection_{-1};
  std::atomic<int> localDeviceType_{0};
  std::atomic<int> localControllerIndex_{0};
  std::atomic<int> remoteSideSelection_{1};
  std::atomic<int> remoteDeviceType_{0};
  std::atomic<bool> hasRemoteSideSync_{false};
  std::atomic<bool> sideSyncDirty_{false};
  std::atomic<int> pingMs_{-1};
  std::atomic<bool> reconnecting_{false};
  std::atomic<bool> localMatchSceneLoaded_{false};
  std::atomic<bool> remoteMatchSceneLoaded_{false};
  std::atomic<bool> remoteSceneJustJoined_{false};
  std::atomic<bool> peerConnectedInMatch_{false};
  std::atomic<bool> pendingDisconnectPause_{false};
  std::atomic<bool> hasRemotePauseCmd_{false};
  std::atomic<bool> remotePauseCmdValue_{false};
  std::atomic<bool> forceReturnToLobby_{false};
  std::string disconnectPauseReason_;
  std::string forceReturnReason_;

  int cachedScore0_ = 0;
  int cachedScore1_ = 0;
  int64_t cachedMatchTimeMs_ = 0;
  int cachedMatchPhase_ = 0;

  int launchTeam1Id_ = 201;
  int launchTeam2Id_ = 202;
  bool launchIsHost_ = false;

  uint32_t sendSeq_ = 0;
  int64_t lastPollMs_ = 0;
  int64_t lastHeartbeatMs_ = 0;
  int64_t lastInputSendMs_ = 0;
  int64_t lastPeerRxMs_ = 0;
  int64_t lastPingSentMs_ = 0;
  int64_t lastReconnectProbeMs_ = 0;
  int64_t lastReadyBroadcastMs_ = 0;
  int64_t lastProgressUploadMs_ = 0;
  int64_t matchLoadStartMs_ = 0;

  mutable std::mutex snapshotMutex_;
  OnlineMatchSnapshot latestSnapshot_{};
  bool hasLatestSnapshot_ = false;
  uint32_t snapshotSendSeq_ = 0;

  std::mutex queueMutex_;
  std::deque<PendingTask> taskQueue_;
  std::mutex workerJoinMutex_;
  std::thread worker_;
};

}  // namespace online

#endif
