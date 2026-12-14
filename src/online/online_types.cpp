#include "online_types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include "http_json.hpp"

namespace online {

namespace {

inline void WriteU16LE(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

inline uint16_t ReadU16LE(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline void WriteU32LE(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

inline uint32_t ReadU32LE(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline uint16_t PackI16Float(float value, float scale) {
  if (!std::isfinite(value))
    return 0;
  const float scaled = std::clamp(value * scale, -32767.0f, 32767.0f);
  const int16_t q = static_cast<int16_t>(std::lround(scaled));
  return static_cast<uint16_t>(q);
}

inline float UnpackI16Float(uint16_t raw, float invScale) {
  const int16_t q = static_cast<int16_t>(raw);
  return static_cast<float>(q) * invScale;
}

inline float WrapPi(float angle) {
  constexpr float kPi = 3.14159265358979323846f;
  constexpr float kTwoPi = 2.0f * kPi;
  if (!std::isfinite(angle))
    return 0.0f;
  angle = std::fmod(angle + kPi, kTwoPi);
  if (angle < 0.0f)
    angle += kTwoPi;
  return angle - kPi;
}

inline uint32_t FloatToU32(float f) {
  uint32_t u = 0;
  std::memcpy(&u, &f, sizeof(float));
  return u;
}

inline float U32ToFloat(uint32_t u) {
  float f = 0.0f;
  std::memcpy(&f, &u, sizeof(float));
  return f;
}

}  // namespace

std::string OnlineConfig::ResolveConfigPath() {
  namespace fs = std::filesystem;
  const char* candidates[] = {"online_config.json", "data/online_config.json",
                              "../data/online_config.json", "../../data/online_config.json"};
  for (const char* cand : candidates) {
    std::error_code ec;
    if (fs::exists(cand, ec)) {
      return cand;
    }
  }
  return "data/online_config.json";
}

bool OnlineConfig::LoadFromFile(const std::string& explicitPath) {
  const std::string path = explicitPath.empty() ? ResolveConfigPath() : explicitPath;
  std::ifstream ifs(path);
  if (!ifs.is_open()) {
    return false;
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  JsonValue root;
  if (!ParseJson(oss.str(), root) || !root.IsObject()) {
    return false;
  }
  const std::string ver = root.GetString("game_version");
  if (!ver.empty())
    gameVersion = ver;
  firebaseProjectId = root.GetString("firebase_project_id");
  firebaseApiKey = root.GetString("firebase_api_key");
  eosProductId = root.GetString("eos_product_id");
  eosSandboxId = root.GetString("eos_sandbox_id");
  eosDeploymentId = root.GetString("eos_deployment_id");
  eosClientId = root.GetString("eos_client_id");
  eosClientSecret = root.GetString("eos_client_secret");
  signalingWorkerUrl = root.GetString("signaling_worker_url");
  turnUrl = root.GetString("turn_url");
  turnUsername = root.GetString("turn_username");
  turnCredential = root.GetString("turn_credential");
  const int port = static_cast<int>(root.GetInt("udp_port", 27450));
  if (port > 1024 && port < 65535) {
    udpPort = port;
  }
  return true;
}

bool OnlineConfig::SaveToFile(const std::string& explicitPath) const {
  const std::string path = explicitPath.empty() ? ResolveConfigPath() : explicitPath;
  JsonValue root = JsonValue::MakeObject();
  root.objectVal["game_version"] = JsonValue::MakeString(gameVersion);
  root.objectVal["firebase_project_id"] = JsonValue::MakeString(firebaseProjectId);
  root.objectVal["firebase_api_key"] = JsonValue::MakeString(firebaseApiKey);
  root.objectVal["eos_product_id"] = JsonValue::MakeString(eosProductId);
  root.objectVal["eos_sandbox_id"] = JsonValue::MakeString(eosSandboxId);
  root.objectVal["eos_deployment_id"] = JsonValue::MakeString(eosDeploymentId);
  root.objectVal["eos_client_id"] = JsonValue::MakeString(eosClientId);
  root.objectVal["eos_client_secret"] = JsonValue::MakeString(eosClientSecret);
  if (!signalingWorkerUrl.empty()) {
    root.objectVal["signaling_worker_url"] = JsonValue::MakeString(signalingWorkerUrl);
  }
  if (!turnUrl.empty()) {
    root.objectVal["turn_url"] = JsonValue::MakeString(turnUrl);
  }
  if (!turnUsername.empty()) {
    root.objectVal["turn_username"] = JsonValue::MakeString(turnUsername);
  }
  if (!turnCredential.empty()) {
    root.objectVal["turn_credential"] = JsonValue::MakeString(turnCredential);
  }
  root.objectVal["udp_port"] = JsonValue::MakeInt(udpPort);
  std::ofstream ofs(path, std::ios::trunc);
  if (!ofs.is_open()) {
    return false;
  }
  ofs << SerializeJson(root) << "\n";
  return ofs.good();
}

void SerializePacket(const OnlineInputPacket& pkt, std::vector<uint8_t>& outBytes) {
  outBytes.assign(OnlineInputPacket::kSerializedSize, 0);
  WriteU32LE(outBytes.data() + 0, pkt.magic);
  outBytes[4] = pkt.type;
  WriteU32LE(outBytes.data() + 8, pkt.sequence);
  WriteU32LE(outBytes.data() + 12, FloatToU32(pkt.dirX));
  WriteU32LE(outBytes.data() + 16, FloatToU32(pkt.dirY));
  WriteU32LE(outBytes.data() + 20, pkt.buttonMask);
  WriteU32LE(outBytes.data() + 24, static_cast<uint32_t>(pkt.teamId));
}

bool DeserializePacket(const uint8_t* data, size_t len, OnlineInputPacket& outPkt) {
  if (!data || len < OnlineInputPacket::kSerializedSize) {
    return false;
  }
  const uint32_t magic = ReadU32LE(data + 0);
  if (magic != OnlineInputPacket::kMagic) {
    return false;
  }
  outPkt.magic = magic;
  outPkt.type = data[4];
  outPkt.sequence = ReadU32LE(data + 8);
  outPkt.dirX = U32ToFloat(ReadU32LE(data + 12));
  outPkt.dirY = U32ToFloat(ReadU32LE(data + 16));
  outPkt.buttonMask = ReadU32LE(data + 20);
  outPkt.teamId = static_cast<int32_t>(ReadU32LE(data + 24));
  return true;
}

void SerializeMatchSnapshot(const OnlineMatchSnapshot& snap, std::vector<uint8_t>& outBytes) {
  const uint8_t count = std::min<uint8_t>(snap.playerCount, OnlineMatchSnapshot::kMaxPlayers);
  outBytes.assign(OnlineMatchSnapshot::kHeaderSize +
                      static_cast<size_t>(count) * OnlineMatchSnapshot::kPlayerRecordSize,
                  0);
  uint8_t* dst = outBytes.data();

  WriteU32LE(dst + 0, OnlineMatchSnapshot::kMagic);
  dst[4] = OnlineMatchSnapshot::kTypeStateSnapshot;
  dst[5] = snap.flags;
  dst[6] = snap.matchPhase;
  dst[7] = count;
  WriteU32LE(dst + 8, snap.sequence);
  WriteU32LE(dst + 12, snap.matchTime_ms);
  WriteU32LE(dst + 16, snap.actualTime_ms);
  dst[20] = snap.scoreHome;
  dst[21] = snap.scoreAway;
  dst[22] = static_cast<uint8_t>(snap.team0Side);
  dst[23] = static_cast<uint8_t>(snap.lastGoalTeamId);
  dst[24] = static_cast<uint8_t>(snap.homeControlledSlot);
  dst[25] = static_cast<uint8_t>(snap.awayControlledSlot);
  dst[26] = static_cast<uint8_t>(snap.ballRetainerTeam);
  dst[27] = static_cast<uint8_t>(snap.ballRetainerSlot);
  WriteU32LE(dst + 28, FloatToU32(snap.ballPos[0]));
  WriteU32LE(dst + 32, FloatToU32(snap.ballPos[1]));
  WriteU32LE(dst + 36, FloatToU32(snap.ballPos[2]));
  WriteU32LE(dst + 40, FloatToU32(snap.ballVel[0]));
  WriteU32LE(dst + 44, FloatToU32(snap.ballVel[1]));
  WriteU32LE(dst + 48, FloatToU32(snap.ballVel[2]));

  for (uint8_t i = 0; i < count; ++i) {
    const OnlinePlayerSyncState& ps = snap.players[i];
    uint8_t* rec =
        dst + OnlineMatchSnapshot::kHeaderSize + i * OnlineMatchSnapshot::kPlayerRecordSize;
    rec[0] = ps.teamIdx;
    rec[1] = ps.slotIdx;
    WriteU16LE(rec + 2, static_cast<uint16_t>(ps.animId));
    WriteU16LE(rec + 4, ps.frameNum);
    WriteU16LE(rec + 6, PackI16Float(ps.posX, 100.0f));
    WriteU16LE(rec + 8, PackI16Float(ps.posY, 100.0f));
    WriteU16LE(rec + 10, PackI16Float(WrapPi(ps.orientation), 1000.0f));
    WriteU16LE(rec + 12, PackI16Float(ps.velX, 100.0f));
    WriteU16LE(rec + 14, PackI16Float(ps.velY, 100.0f));
  }
}

bool DeserializeMatchSnapshot(const uint8_t* data, size_t len, OnlineMatchSnapshot& outSnap) {
  if (!data || len < OnlineMatchSnapshot::kHeaderSize) {
    return false;
  }
  if (ReadU32LE(data + 0) != OnlineMatchSnapshot::kMagic) {
    return false;
  }
  if (data[4] != OnlineMatchSnapshot::kTypeStateSnapshot) {
    return false;
  }
  const uint8_t count = data[7];
  if (count > OnlineMatchSnapshot::kMaxPlayers) {
    return false;
  }
  const size_t expectedLen =
      OnlineMatchSnapshot::kHeaderSize +
      static_cast<size_t>(count) * OnlineMatchSnapshot::kPlayerRecordSize;
  if (len < expectedLen) {
    return false;
  }

  outSnap = OnlineMatchSnapshot{};
  outSnap.flags = data[5];
  outSnap.matchPhase = data[6];
  outSnap.playerCount = count;
  outSnap.sequence = ReadU32LE(data + 8);
  outSnap.matchTime_ms = ReadU32LE(data + 12);
  outSnap.actualTime_ms = ReadU32LE(data + 16);
  outSnap.scoreHome = data[20];
  outSnap.scoreAway = data[21];
  outSnap.team0Side = static_cast<int8_t>(data[22]);
  outSnap.lastGoalTeamId = static_cast<int8_t>(data[23]);
  outSnap.homeControlledSlot = static_cast<int8_t>(data[24]);
  outSnap.awayControlledSlot = static_cast<int8_t>(data[25]);
  outSnap.ballRetainerTeam = static_cast<int8_t>(data[26]);
  outSnap.ballRetainerSlot = static_cast<int8_t>(data[27]);
  outSnap.ballPos[0] = U32ToFloat(ReadU32LE(data + 28));
  outSnap.ballPos[1] = U32ToFloat(ReadU32LE(data + 32));
  outSnap.ballPos[2] = U32ToFloat(ReadU32LE(data + 36));
  outSnap.ballVel[0] = U32ToFloat(ReadU32LE(data + 40));
  outSnap.ballVel[1] = U32ToFloat(ReadU32LE(data + 44));
  outSnap.ballVel[2] = U32ToFloat(ReadU32LE(data + 48));

  for (uint8_t i = 0; i < count; ++i) {
    const uint8_t* rec =
        data + OnlineMatchSnapshot::kHeaderSize + i * OnlineMatchSnapshot::kPlayerRecordSize;
    OnlinePlayerSyncState& ps = outSnap.players[i];
    ps.teamIdx = rec[0];
    ps.slotIdx = rec[1];
    ps.animId = static_cast<int16_t>(ReadU16LE(rec + 2));
    ps.frameNum = ReadU16LE(rec + 4);
    ps.posX = UnpackI16Float(ReadU16LE(rec + 6), 0.01f);
    ps.posY = UnpackI16Float(ReadU16LE(rec + 8), 0.01f);
    ps.orientation = UnpackI16Float(ReadU16LE(rec + 10), 0.001f);
    ps.velX = UnpackI16Float(ReadU16LE(rec + 12), 0.01f);
    ps.velY = UnpackI16Float(ReadU16LE(rec + 14), 0.01f);
  }
  return true;
}

std::string EncodeControllerList(const std::vector<SyncedController>& list) {
  std::string out;
  const size_t limit = std::min<size_t>(list.size(), 4);
  for (size_t i = 0; i < limit; ++i) {
    if (!out.empty())
      out.push_back(';');
    const int dev = std::clamp(list[i].deviceType, 0, 1);
    const int side = std::clamp(list[i].side, -1, 1);
    out += std::to_string(dev) + ":" + std::to_string(side);
  }
  return out;
}

std::vector<SyncedController> DecodeControllerList(const std::string& encoded) {
  std::vector<SyncedController> out;
  if (encoded.empty())
    return out;
  std::stringstream ss(encoded);
  std::string item;
  while (std::getline(ss, item, ';') && out.size() < 4) {
    const size_t colon = item.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 >= item.size())
      continue;
    try {
      const int dev = std::clamp(std::stoi(item.substr(0, colon)), 0, 1);
      const int side = std::clamp(std::stoi(item.substr(colon + 1)), -1, 1);
      out.push_back({dev, side});
    } catch (...) {
      continue;
    }
  }
  return out;
}

int32_t PackControllersPacket(const std::vector<SyncedController>& list) {
  const size_t count = std::min<size_t>(list.size(), 4);
  uint32_t packed = static_cast<uint32_t>((count & 0xFu) << 24);
  for (size_t i = 0; i < count; ++i) {
    const uint32_t dev = static_cast<uint32_t>(std::clamp(list[i].deviceType, 0, 1)) & 0x1u;
    const uint32_t sideCode = static_cast<uint32_t>(std::clamp(list[i].side, -1, 1) + 1) & 0x3u;
    const uint32_t nibble = dev | (sideCode << 1) | 0x8u;
    packed |= (nibble << (i * 4));
  }
  return static_cast<int32_t>(packed);
}

std::vector<SyncedController> UnpackControllersPacket(int32_t packedVal) {
  const uint32_t packed = static_cast<uint32_t>(packedVal);
  const size_t count = std::min<size_t>((packed >> 24) & 0xFu, 4);
  std::vector<SyncedController> out;
  out.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const uint32_t nibble = (packed >> (i * 4)) & 0xFu;
    if ((nibble & 0x8u) == 0)
      continue;
    const int dev = static_cast<int>(nibble & 0x1u);
    const int side = std::clamp(static_cast<int>((nibble >> 1) & 0x3u) - 1, -1, 1);
    out.push_back({dev, side});
  }
  return out;
}

std::string HashRoomPassword(const std::string& roomKey, const std::string& password) {
  if (password.empty()) {
    return "";
  }
  return Sha256Hex("LeagueSoccerRoom:" + roomKey + ":" + password);
}

bool VerifyRoomPassword(const std::string& roomKey, const std::string& password,
                        const std::string& expectedHash) {
  if (expectedHash.empty()) {
    return true;
  }
  return HashRoomPassword(roomKey, password) == expectedHash;
}

std::string GenerateRoomKey() {
  static constexpr const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  static constexpr size_t kLen = sizeof(kAlphabet) - 1;
  std::random_device rd;
  std::mt19937_64 rng(rd() ^ static_cast<uint64_t>(CurrentEpochMs()));
  std::uniform_int_distribution<size_t> dist(0, kLen - 1);
  std::string key = "LS-";
  for (int i = 0; i < 6; ++i) {
    key.push_back(kAlphabet[dist(rng)]);
  }
  return key;
}

std::string NormalizeUsername(const std::string& username) {
  std::string out;
  out.reserve(username.size());
  for (unsigned char c : username) {
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
               c == '-') {
      out.push_back(static_cast<char>(c));
    }
  }
  return out;
}

bool IsValidMemberUsername(const std::string& username) {
  if (username.size() < 3 || username.size() > 24) {
    return false;
  }
  for (unsigned char c : username) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    if (!ok) {
      return false;
    }
  }
  return true;
}

std::string UsernameToFirebaseEmail(const std::string& username) {
  const std::string norm = NormalizeUsername(username);
  if (norm.empty()) {
    return "";
  }
  return norm + "@leaguesoccer.app";
}

bool IsVersionCompatible(const std::string& roomVersion) {
  return !roomVersion.empty() && roomVersion == kOnlineGameVersion;
}

int64_t CurrentEpochMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace online
