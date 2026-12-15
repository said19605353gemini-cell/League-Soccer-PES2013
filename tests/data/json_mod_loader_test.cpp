#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "data/json_mod_loader.hpp"

TEST(JsonModLoaderTest, LoadsDefaultCameraProfilesAndParsesTempOverrides) {
  namespace fs = std::filesystem;
  auto& loader = JsonModLoader::GetInstance();
  loader.Reload("data");

  // All 8 PES 2013 camera profiles (0..7) should be loaded from data/camera_profiles.json
  EXPECT_EQ(loader.GetCameraProfileCount(), 8u);
  for (int cam = 0; cam < 8; ++cam) {
    auto prof = loader.GetCameraProfile(cam);
    ASSERT_TRUE(prof.has_value()) << "Missing camera profile " << cam;
    EXPECT_FLOAT_EQ(prof->zoomMult, 1.0f);
  }

  // Test isolated temp camera & enabled player mod overrides
  const fs::path tmpCam = fs::temp_directory_path() / "gf_test_cam_profiles.json";
  const fs::path tmpMod = fs::temp_directory_path() / "gf_test_roster_mod.json";
  {
    std::ofstream f(tmpCam);
    f << R"({"version":1,"profiles":{"0":{"zoomMult":1.25,"heightOffset":1.5,"fovOffset":0.1,"angleScale":0.9}}})";
  }
  {
    std::ofstream f(tmpMod);
    f << R"({
      "enabled": true,
      "playerOverrides": [
        {
          "playerId": 99999,
          "matchName": "Test Striker",
          "baseStatScale": 1.08,
          "stats": {"technical_shot": 0.97},
          "skill_cards": "S05,S13",
          "style_cards": "P12"
        }
      ]
    })";
  }

  ASSERT_TRUE(loader.LoadFromFiles(tmpCam.string(), {tmpMod.string()}));
  auto customCam = loader.GetCameraProfile(0);
  ASSERT_TRUE(customCam.has_value());
  EXPECT_FLOAT_EQ(customCam->zoomMult, 1.25f);
  EXPECT_FLOAT_EQ(customCam->heightOffset, 1.5f);

  auto modById = loader.GetPlayerOverride(99999, "");
  ASSERT_TRUE(modById.has_value());
  EXPECT_FLOAT_EQ(modById->baseStatScale, 1.08f);
  EXPECT_FLOAT_EQ(modById->statOverrides["technical_shot"], 0.97f);
  EXPECT_EQ(modById->skillCards, "S05,S13");
  EXPECT_EQ(modById->styleCards, "P12");

  auto modByName = loader.GetPlayerOverride(0, "test   striker");
  ASSERT_TRUE(modByName.has_value());
  EXPECT_EQ(modByName->playerId, 99999);

  std::error_code ec;
  fs::remove(tmpCam, ec);
  fs::remove(tmpMod, ec);
  loader.Clear();
}

TEST(PerformanceOptionsTest, DefaultFootballConfigAndOptimizedShadersAreConsistent) {
  auto readAll = [](const char* path) -> std::string {
    std::ifstream in(path);
    EXPECT_TRUE(in.is_open()) << path;
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };

  const std::string cfg = readAll("data/football.config");
  EXPECT_NE(cfg.find("\"graphics_target_fps\" \"60\""), std::string::npos);
  EXPECT_NE(cfg.find("\"graphics3d_frametime_ms\" \"16\""), std::string::npos);
  EXPECT_NE(cfg.find("\"graphics_menu_fps_cap\" \"0\""), std::string::npos);
  EXPECT_NE(cfg.find("\"graphics_ssao_samples\" \"12\""), std::string::npos);
  EXPECT_NE(cfg.find("\"graphics_shadow_pcf_samples\" \"8\""), std::string::npos);
  EXPECT_NE(cfg.find("\"graphics_bloom_quality\" \"1\""), std::string::npos);

  EXPECT_NE(readAll("data/media/shaders/ambient.frag").find("uniform int ssaoSampleCount;"),
            std::string::npos);
  EXPECT_NE(readAll("data/media/shaders/lighting.frag").find("uniform int shadowPcfSamples;"),
            std::string::npos);
  EXPECT_NE(readAll("data/media/shaders/postprocess.frag").find("uniform int bloomQuality;"),
            std::string::npos);
}

