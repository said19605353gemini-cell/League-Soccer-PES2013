#ifndef _HPP_JSON_MOD_LOADER
#define _HPP_JSON_MOD_LOADER

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct CameraProfileOverride {
  float zoomMult = 1.0f;
  float heightOffset = 0.0f;
  float fovOffset = 0.0f;
  float angleScale = 1.0f;
};

struct PlayerModOverride {
  int playerId = -1;
  std::string matchName;
  float baseStatScale = 1.0f;
  std::unordered_map<std::string, float> statOverrides;
  std::string skillCards;
  std::string styleCards;
};

// Pure C++17 (no Boost) loader for external camera profiles (data/camera_profiles.json)
// and community roster/stat mods (data/mods/*.json).
class JsonModLoader {
public:
  static JsonModLoader& GetInstance();

  // Lazily reloads default paths once unless Reload() or LoadFromFiles() is called explicitly.
  void EnsureLoaded() const;
  void Reload(const std::string& dataRoot = "");
  bool LoadFromFiles(const std::string& cameraProfilesPath,
                     const std::vector<std::string>& modPaths);
  void Clear();

  std::optional<CameraProfileOverride> GetCameraProfile(int cameraType) const;
  std::optional<PlayerModOverride> GetPlayerOverride(int playerId,
                                                     const std::string& fullName) const;

  size_t GetCameraProfileCount() const;
  size_t GetPlayerOverrideCount() const;

private:
  JsonModLoader() = default;
  void LoadDefaultsLocked() const;
  bool ParseCameraProfilesFileLocked(const std::string& path) const;
  bool ParseRosterModFileLocked(const std::string& path) const;

  mutable std::mutex mutex_;
  mutable bool initialized_ = false;
  mutable std::unordered_map<int, CameraProfileOverride> cameraProfiles_;
  mutable std::unordered_map<int, PlayerModOverride> playerById_;
  mutable std::unordered_map<std::string, PlayerModOverride> playerByName_;
};

#endif

