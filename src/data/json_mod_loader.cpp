#include "json_mod_loader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace {

struct SimpleJson {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool boolVal = false;
  double numVal = 0.0;
  std::string strVal;
  std::vector<SimpleJson> arrayVal;
  std::map<std::string, SimpleJson> objectVal;

  const SimpleJson* Get(const std::string& k) const {
    if (type != Type::Object) return nullptr;
    auto it = objectVal.find(k);
    return it == objectVal.end() ? nullptr : &it->second;
  }
  double GetDouble(const std::string& k, double def) const {
    const SimpleJson* v = Get(k);
    return (v && v->type == Type::Number) ? v->numVal : def;
  }
  std::string GetString(const std::string& k, const std::string& def = "") const {
    const SimpleJson* v = Get(k);
    return (v && v->type == Type::String) ? v->strVal : def;
  }
  bool GetBool(const std::string& k, bool def) const {
    const SimpleJson* v = Get(k);
    return (v && v->type == Type::Bool) ? v->boolVal : def;
  }
};

class Parser {
public:
  explicit Parser(const std::string& src) : s_(src) {}

  bool Parse(SimpleJson& out) {
    SkipWs();
    if (!ParseValue(out)) return false;
    SkipWs();
    return pos_ == s_.size();
  }

private:
  void SkipWs() {
    while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
      ++pos_;
    }
  }

  bool ParseValue(SimpleJson& out) {
    SkipWs();
    if (pos_ >= s_.size()) return false;
    char c = s_[pos_];
    if (c == '{') return ParseObject(out);
    if (c == '[') return ParseArray(out);
    if (c == '"') {
      out = SimpleJson{};
      out.type = SimpleJson::Type::String;
      return ParseString(out.strVal);
    }
    if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
      pos_ += 4;
      out = SimpleJson{};
      out.type = SimpleJson::Type::Bool;
      out.boolVal = true;
      return true;
    }
    if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
      pos_ += 5;
      out = SimpleJson{};
      out.type = SimpleJson::Type::Bool;
      out.boolVal = false;
      return true;
    }
    if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
      pos_ += 4;
      out = SimpleJson{};
      return true;
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return ParseNumber(out);
    }
    return false;
  }

  bool ParseString(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"') return false;
    ++pos_;
    out.clear();
    while (pos_ < s_.size()) {
      char c = s_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos_ >= s_.size()) return false;
        char e = s_[pos_++];
        switch (e) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          default: out.push_back(e); break;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool ParseNumber(SimpleJson& out) {
    const char* start = s_.c_str() + pos_;
    char* end = nullptr;
    double v = std::strtod(start, &end);
    if (end == start) return false;
    pos_ = static_cast<size_t>(end - s_.c_str());
    out = SimpleJson{};
    out.type = SimpleJson::Type::Number;
    out.numVal = v;
    return true;
  }

  bool ParseArray(SimpleJson& out) {
    ++pos_;  // '['
    out = SimpleJson{};
    out.type = SimpleJson::Type::Array;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      SimpleJson elem;
      if (!ParseValue(elem)) return false;
      out.arrayVal.push_back(std::move(elem));
      SkipWs();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }

  bool ParseObject(SimpleJson& out) {
    ++pos_;  // '{'
    out = SimpleJson{};
    out.type = SimpleJson::Type::Object;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      SkipWs();
      std::string key;
      if (!ParseString(key)) return false;
      SkipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':') return false;
      ++pos_;
      SimpleJson val;
      if (!ParseValue(val)) return false;
      out.objectVal[std::move(key)] = std::move(val);
      SkipWs();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      return false;
    }
    return false;
  }

  const std::string& s_;
  size_t pos_ = 0;
};

std::string NormalizeName(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    if (!std::isspace(c)) out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

bool ReadFileText(const std::string& path, std::string& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f.is_open()) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

std::string DetectDataRoot() {
  namespace fs = std::filesystem;
  const char* candidates[] = {"data", "../data", "../../data"};
  for (const char* c : candidates) {
    std::error_code ec;
    if (fs::exists(fs::path(c) / "camera_profiles.json", ec) || fs::is_directory(c, ec)) {
      return c;
    }
  }
  return "data";
}

}  // namespace

JsonModLoader& JsonModLoader::GetInstance() {
  static JsonModLoader instance;
  return instance;
}

void JsonModLoader::Clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  initialized_ = false;
  cameraProfiles_.clear();
  playerById_.clear();
  playerByName_.clear();
}

void JsonModLoader::EnsureLoaded() const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_) {
    LoadDefaultsLocked();
    initialized_ = true;
  }
}

void JsonModLoader::Reload(const std::string& dataRoot) {
  std::lock_guard<std::mutex> lock(mutex_);
  cameraProfiles_.clear();
  playerById_.clear();
  playerByName_.clear();
  namespace fs = std::filesystem;
  const std::string root = dataRoot.empty() ? DetectDataRoot() : dataRoot;
  ParseCameraProfilesFileLocked((fs::path(root) / "camera_profiles.json").string());

  std::error_code ec;
  fs::path modsDir = fs::path(root) / "mods";
  if (fs::exists(modsDir, ec) && fs::is_directory(modsDir, ec)) {
    std::vector<std::string> files;
    for (const auto& entry : fs::directory_iterator(modsDir, ec)) {
      if (entry.is_regular_file() && entry.path().extension() == ".json") {
        files.push_back(entry.path().string());
      }
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
      ParseRosterModFileLocked(file);
    }
  }
  initialized_ = true;
}

void JsonModLoader::LoadDefaultsLocked() const {
  namespace fs = std::filesystem;
  const std::string root = DetectDataRoot();
  ParseCameraProfilesFileLocked((fs::path(root) / "camera_profiles.json").string());

  std::error_code ec;
  fs::path modsDir = fs::path(root) / "mods";
  if (fs::exists(modsDir, ec) && fs::is_directory(modsDir, ec)) {
    std::vector<std::string> files;
    for (const auto& entry : fs::directory_iterator(modsDir, ec)) {
      if (entry.is_regular_file() && entry.path().extension() == ".json") {
        files.push_back(entry.path().string());
      }
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
      ParseRosterModFileLocked(file);
    }
  }
}

bool JsonModLoader::LoadFromFiles(const std::string& cameraProfilesPath,
                                  const std::vector<std::string>& modPaths) {
  std::lock_guard<std::mutex> lock(mutex_);
  cameraProfiles_.clear();
  playerById_.clear();
  playerByName_.clear();
  bool ok = true;
  if (!cameraProfilesPath.empty()) {
    ok = ParseCameraProfilesFileLocked(cameraProfilesPath) && ok;
  }
  for (const auto& p : modPaths) {
    ok = ParseRosterModFileLocked(p) && ok;
  }
  initialized_ = true;
  return ok;
}

bool JsonModLoader::ParseCameraProfilesFileLocked(const std::string& path) const {
  std::string text;
  if (!ReadFileText(path, text)) return false;
  SimpleJson root;
  Parser parser(text);
  if (!parser.Parse(root) || root.type != SimpleJson::Type::Object) return false;
  const SimpleJson* profiles = root.Get("profiles");
  if (!profiles || profiles->type != SimpleJson::Type::Object) return false;

  for (const auto& kv : profiles->objectVal) {
    char* end = nullptr;
    long idx = std::strtol(kv.first.c_str(), &end, 10);
    if (end == kv.first.c_str()) continue;
    CameraProfileOverride prof;
    prof.zoomMult = static_cast<float>(kv.second.GetDouble("zoomMult", 1.0));
    prof.heightOffset = static_cast<float>(kv.second.GetDouble("heightOffset", 0.0));
    prof.fovOffset = static_cast<float>(kv.second.GetDouble("fovOffset", 0.0));
    prof.angleScale = static_cast<float>(kv.second.GetDouble("angleScale", 1.0));
    cameraProfiles_[static_cast<int>(idx)] = prof;
  }
  return true;
}

bool JsonModLoader::ParseRosterModFileLocked(const std::string& path) const {
  std::string text;
  if (!ReadFileText(path, text)) return false;
  SimpleJson root;
  Parser parser(text);
  if (!parser.Parse(root) || root.type != SimpleJson::Type::Object) return false;
  if (!root.GetBool("enabled", true)) return true;

  const SimpleJson* list = root.Get("playerOverrides");
  if (!list || list->type != SimpleJson::Type::Array) return true;
  for (const auto& entry : list->arrayVal) {
    if (entry.type != SimpleJson::Type::Object) continue;
    PlayerModOverride ov;
    ov.playerId = static_cast<int>(entry.GetDouble("playerId", -1.0));
    ov.matchName = entry.GetString("matchName");
    ov.baseStatScale = static_cast<float>(entry.GetDouble("baseStatScale", 1.0));
    ov.skillCards = entry.GetString("skill_cards");
    ov.styleCards = entry.GetString("style_cards");
    const SimpleJson* statsObj = entry.Get("stats");
    if (statsObj && statsObj->type == SimpleJson::Type::Object) {
      for (const auto& skv : statsObj->objectVal) {
        if (skv.second.type == SimpleJson::Type::Number) {
          ov.statOverrides[skv.first] = static_cast<float>(skv.second.numVal);
        }
      }
    }
    if (ov.playerId > 0) {
      playerById_[ov.playerId] = ov;
    }
    if (!ov.matchName.empty()) {
      playerByName_[NormalizeName(ov.matchName)] = ov;
    }
  }
  return true;
}

std::optional<CameraProfileOverride> JsonModLoader::GetCameraProfile(int cameraType) const {
  EnsureLoaded();
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = cameraProfiles_.find(cameraType);
  if (it == cameraProfiles_.end()) return std::nullopt;
  return it->second;
}

std::optional<PlayerModOverride> JsonModLoader::GetPlayerOverride(
    int playerId, const std::string& fullName) const {
  EnsureLoaded();
  std::lock_guard<std::mutex> lock(mutex_);
  if (playerId > 0) {
    auto it = playerById_.find(playerId);
    if (it != playerById_.end()) return it->second;
  }
  if (!fullName.empty()) {
    auto it = playerByName_.find(NormalizeName(fullName));
    if (it != playerByName_.end()) return it->second;
  }
  return std::nullopt;
}

size_t JsonModLoader::GetCameraProfileCount() const {
  EnsureLoaded();
  std::lock_guard<std::mutex> lock(mutex_);
  return cameraProfiles_.size();
}

size_t JsonModLoader::GetPlayerOverrideCount() const {
  EnsureLoaded();
  std::lock_guard<std::mutex> lock(mutex_);
  return std::max(playerById_.size(), playerByName_.size());
}

