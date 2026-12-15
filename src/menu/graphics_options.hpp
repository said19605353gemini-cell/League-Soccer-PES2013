#ifndef _HPP_MENU_GRAPHICS_OPTIONS
#define _HPP_MENU_GRAPHICS_OPTIONS

#include <algorithm>
#include <array>
#include <cstdlib>

#include "base/properties.hpp"

namespace blunted {

inline constexpr std::array<int, 6> kSupportedTargetFps = {30, 60, 75, 120, 144, 240};

inline int TargetFpsToFrameTimeMs(int fps) {
  switch (fps) {
    case 30:
      return 33;
    case 60:
      return 16;
    case 75:
      return 13;
    case 120:
      return 8;
    case 144:
      return 7;
    case 240:
      return 4;
    default:
      return 16;
  }
}

inline int NormalizeTargetFps(int fps) {
  if (fps <= 0) {
    return 60;
  }
  int best = kSupportedTargetFps[0];
  int bestDiff = std::abs(fps - best);
  for (int preset : kSupportedTargetFps) {
    const int d = std::abs(fps - preset);
    if (d < bestDiff) {
      best = preset;
      bestDiff = d;
    }
  }
  return best;
}

inline int ResolveTargetFps(const Properties& cfg) {
  const int explicitFps = cfg.GetInt("graphics_target_fps", 0);
  if (explicitFps > 0) {
    return NormalizeTargetFps(explicitFps);
  }
  const int rawMs = cfg.GetInt("graphics3d_frametime_ms", 16);
  if (rawMs <= 0 || rawMs <= 5) {
    return 240;
  }
  if (rawMs <= 7) {
    return 144;
  }
  if (rawMs <= 9) {
    return 120;
  }
  if (rawMs <= 14) {
    return 75;
  }
  if (rawMs <= 22) {
    return 60;
  }
  return 30;
}

inline int NextTargetFps(int curFps) {
  const int norm = NormalizeTargetFps(curFps);
  for (size_t i = 0; i < kSupportedTargetFps.size(); ++i) {
    if (kSupportedTargetFps[i] == norm) {
      return kSupportedTargetFps[(i + 1) % kSupportedTargetFps.size()];
    }
  }
  return 60;
}

}  // namespace blunted

#endif  // _HPP_MENU_GRAPHICS_OPTIONS
