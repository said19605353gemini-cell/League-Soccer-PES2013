#include "online_types.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include "http_json.hpp"

namespace online {

namespace {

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
