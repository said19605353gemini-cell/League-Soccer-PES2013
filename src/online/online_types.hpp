#ifndef _HPP_ONLINE_TYPES
#define _HPP_ONLINE_TYPES

#include <cstdint>
#include <string>
#include <vector>

namespace online {

inline constexpr const char* kOnlineGameVersion = "0.7.0";

struct OnlineConfig {
  std::string gameVersion = kOnlineGameVersion;
  std::string firebaseProjectId;
  std::string firebaseApiKey;
  std::string eosProductId;
  std::string eosSandboxId;
  std::string eosDeploymentId;
  std::string eosClientId;
  std::string eosClientSecret;
  std::string signalingWorkerUrl;
  std::string turnUrl;
  std::string turnUsername;
  std::string turnCredential;
  int udpPort = 27450;

  bool HasFirebaseConfig() const {
    return !firebaseProjectId.empty() && !firebaseApiKey.empty();
  }

  bool HasSignalingWorker() const { return !signalingWorkerUrl.empty(); }
  bool HasTurnConfig() const { return !turnUrl.empty(); }

  bool HasEosCredentials() const {
    return !eosProductId.empty() && !eosSandboxId.empty() && !eosDeploymentId.empty() &&
           !eosClientId.empty() && !eosClientSecret.empty();
  }

  static std::string ResolveConfigPath();
  bool LoadFromFile(const std::string& explicitPath = "");
  bool SaveToFile(const std::string& explicitPath = "") const;
};

struct OnlineUser {
  std::string uid;
  std::string idToken;
  std::string refreshToken;
  std::string username;
  std::string accountType;  // "guest" or "member"
  std::string eosPuid;
  int wins = 0;
  int losses = 0;
  int draws = 0;
  int elo = 1000;
  bool signedIn = false;
};

struct LeaderboardEntry {
  std::string username;
  int elo = 1000;
  int wins = 0;
  int losses = 0;
  int draws = 0;
};

inline std::string GetRankBadge(int elo) {
  if (elo >= 1500)
    return "Legend";
  if (elo >= 1300)
    return "World Class";
  if (elo >= 1150)
    return "Pro";
  if (elo >= 1025)
    return "Semi-Pro";
  return "Amateur";
}

struct SyncedController {
  int deviceType = 0;  // 0 = Keyboard, 1 = Gamepad
  int side = 0;        // -1 = Home, 0 = Unassigned/Spectator, 1 = Away

  bool operator==(const SyncedController& other) const {
    return deviceType == other.deviceType && side == other.side;
  }
  bool operator!=(const SyncedController& other) const { return !(*this == other); }
};

struct OnlineRoom {
  std::string roomId;
  std::string roomKey;
  std::string roomName;
  std::string version = kOnlineGameVersion;
  bool hasPassword = false;
  std::string passwordHash;
  std::string hostUid;
  std::string hostName;
  int hostTeamId = 201;  // Fenerbahçe default if available
  int hostSide = -1;
  int hostDeviceType = 0;  // 0 = Keyboard, 1 = Gamepad
  std::string hostControllers = "0:-1";
  bool hostLoungeReady = false;
  bool hostSideReady = false;
  bool hostTeamReady = false;
  bool hostMatchReady = false;
  std::string hostEndpoint;
  std::string hostEosPuid;
  std::string eosLobbyId;
  std::string hostSdpOffer;
  std::string guestUid;
  std::string guestName;
  int guestTeamId = 202;  // Galatasaray / Away default
  int guestSide = 1;
  int guestDeviceType = 0;  // 0 = Keyboard, 1 = Gamepad
  std::string guestControllers = "0:1";
  bool guestLoungeReady = false;
  bool guestSideReady = false;
  bool guestTeamReady = false;
  bool guestMatchReady = false;
  std::string guestEndpoint;
  std::string guestEosPuid;
  std::string guestSdpAnswer;
  std::string status = "waiting";  // "waiting", "side_select", "team_select", "match_options", "in_match", "closed"
  bool allowLateJoin = true;
  int64_t createdAtMs = 0;
  int64_t updatedAtMs = 0;
  int64_t hostHeartbeatMs = 0;
  int64_t guestHeartbeatMs = 0;

  // Persisted room match settings & live score/clock snapshot for host migration & full rejoin
  int matchDurationTenths = 100;
  int matchDifficultyTenths = 50;
  int matchStadium = 0;
  int matchBall = 0;
  int matchTimeOfDay = 0;
  int matchWeather = 0;
  int homeKit = 1;
  int awayKit = 0;
  int savedScoreHome = 0;
  int savedScoreAway = 0;
  int64_t savedMatchTimeMs = 0;
  int savedMatchPhase = 0;

  int PlayerCount() const { return guestUid.empty() ? 1 : 2; }
};

struct OnlineInputPacket {
  static constexpr uint32_t kMagic = 0x4C534E31u;  // "LSN1"
  static constexpr uint8_t kTypeInput = 1;
  static constexpr uint8_t kTypeHandshake = 2;
  static constexpr uint8_t kTypeStartMatch = 3;
  static constexpr uint8_t kTypePing = 4;
  static constexpr uint8_t kTypePong = 5;
  static constexpr uint8_t kTypeLateJoinSync = 6;
  static constexpr uint8_t kTypeSideSync = 7;
  static constexpr uint8_t kTypePhaseSync = 8;
  static constexpr uint8_t kTypeMatchSceneReady = 10;
  static constexpr uint8_t kTypePauseMatch = 11;
  static constexpr uint8_t kTypeResumeMatch = 12;
  static constexpr uint8_t kTypePeerLeaving = 13;
  static constexpr uint8_t kTypeHostMigrated = 14;
  static constexpr size_t kSerializedSize = 28;

  uint32_t magic = kMagic;
  uint8_t type = kTypeInput;
  uint32_t sequence = 0;
  float dirX = 0.0f;
  float dirY = 0.0f;
  uint32_t buttonMask = 0;
  int32_t teamId = 0;
};

void SerializePacket(const OnlineInputPacket& pkt, std::vector<uint8_t>& outBytes);
bool DeserializePacket(const uint8_t* data, size_t len, OnlineInputPacket& outPkt);

struct OnlinePlayerSyncState {
  uint8_t teamIdx = 0;
  uint8_t slotIdx = 0;
  int16_t animId = -1;
  uint16_t frameNum = 0;
  float posX = 0.0f;
  float posY = 0.0f;
  float orientation = 0.0f;
  float velX = 0.0f;
  float velY = 0.0f;
};

struct OnlineMatchSnapshot {
  static constexpr uint32_t kMagic = 0x4C535331u;  // "LSS1"
  static constexpr uint8_t kTypeStateSnapshot = 9;
  static constexpr size_t kHeaderSize = 52;
  static constexpr size_t kPlayerRecordSize = 16;
  static constexpr uint8_t kMaxPlayers = 22;
  static constexpr size_t kMaxSerializedSize = kHeaderSize + kMaxPlayers * kPlayerRecordSize;

  static constexpr uint8_t kFlagInPlay = 1 << 0;
  static constexpr uint8_t kFlagInSetPiece = 1 << 1;
  static constexpr uint8_t kFlagGoalScored = 1 << 2;
  static constexpr uint8_t kFlagBallInGoal = 1 << 3;
  static constexpr uint8_t kFlagGameOver = 1 << 4;
  static constexpr uint8_t kFlagPaused = 1 << 5;

  uint8_t flags = 0;
  uint8_t matchPhase = 0;
  uint32_t sequence = 0;
  uint32_t matchTime_ms = 0;
  uint32_t actualTime_ms = 0;
  uint8_t scoreHome = 0;
  uint8_t scoreAway = 0;
  int8_t team0Side = -1;
  int8_t lastGoalTeamId = -1;
  int8_t homeControlledSlot = -1;
  int8_t awayControlledSlot = -1;
  int8_t ballRetainerTeam = -1;
  int8_t ballRetainerSlot = -1;
  float ballPos[3] = {0.0f, 0.0f, 0.11f};
  float ballVel[3] = {0.0f, 0.0f, 0.0f};
  uint8_t playerCount = 0;
  OnlinePlayerSyncState players[kMaxPlayers];
};

void SerializeMatchSnapshot(const OnlineMatchSnapshot& snap, std::vector<uint8_t>& outBytes);
bool DeserializeMatchSnapshot(const uint8_t* data, size_t len, OnlineMatchSnapshot& outSnap);

std::string EncodeControllerList(const std::vector<SyncedController>& list);
std::vector<SyncedController> DecodeControllerList(const std::string& encoded);
int32_t PackControllersPacket(const std::vector<SyncedController>& list);
std::vector<SyncedController> UnpackControllersPacket(int32_t packed);

std::string HashRoomPassword(const std::string& roomKey, const std::string& password);
bool VerifyRoomPassword(const std::string& roomKey, const std::string& password,
                        const std::string& expectedHash);
std::string GenerateRoomKey();
std::string NormalizeUsername(const std::string& username);
bool IsValidMemberUsername(const std::string& username);
std::string UsernameToFirebaseEmail(const std::string& username);
bool IsVersionCompatible(const std::string& roomVersion);
int64_t CurrentEpochMs();

}  // namespace online

#endif
