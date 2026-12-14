#include "cameramenu.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "../main.hpp"
#include "../onthepitch/match.hpp"
#include "menuscene.hpp"
#include "pes13_ui.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

constexpr int kRowCount = 6;  // Type, Follow, Zoom, Height, Angle, Back

const char* CameraTypeLocaleKey(int type) {
  static constexpr const char* kKeys[8] = {
      "camera_type_wide",      "camera_type_midrange", "camera_type_long",
      "camera_type_pitchside", "camera_type_broadcast", "camera_type_blimp",
      "camera_type_player",    "camera_type_vertical",
  };
  return kKeys[std::clamp(type, 0, 7)];
}

void DrawDottedLine(SDL_Surface* dst, int x0, int x1, int y, SDL_Color col, int stepPx = 10,
                    int dotSz = 3) {
  for (int x = x0; x <= x1; x += stepPx) {
    pes13::FillRectAlpha(dst, {x, y, dotSz, dotSz}, col.r, col.g, col.b, col.a);
  }
}

void DrawCyanGlowBar(SDL_Surface* dst, int x0, int w, int y, int h) {
  for (int dy = 0; dy < h; ++dy) {
    const float yd = std::fabs((static_cast<float>(dy) / std::max(1, h - 1)) * 2.0f - 1.0f);
    const float yAlpha = std::clamp(1.0f - std::pow(yd, 1.4f), 0.0f, 1.0f);
    for (int dx = 0; dx < w; dx += 2) {
      const float xd = std::fabs((static_cast<float>(dx) / std::max(1, w - 1)) * 2.0f - 1.0f);
      const float xAlpha = std::clamp(1.0f - std::pow(xd, 2.0f), 0.0f, 1.0f);
      const Uint8 a = static_cast<Uint8>(170.0f * yAlpha * xAlpha);
      if (a > 4) {
        pes13::FillRectAlpha(dst, {x0 + dx, y + dy, 2, 1}, 40, 218, 255, a);
      }
    }
  }
  DrawDottedLine(dst, x0 + 18, x0 + w - 18, y + h - 4, {165, 248, 255, 245}, 12, 4);
}

void DrawTrianglePointer(SDL_Surface* dst, int tipRightX, int centerY, int halfH) {
  for (int dx = 0; dx <= halfH * 2; ++dx) {
    const int x = tipRightX - dx;
    const int span = (dx * halfH) / std::max(1, halfH * 2);
    pes13::FillRectAlpha(dst, {x, centerY - span, 1, std::max(1, span * 2)}, 245, 250, 255, 245);
  }
}

}  // namespace

CameraPage::CameraPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  this->sig_OnClose.connect([this](...) { OnClose(); });

  Match* match = GetGameTask() ? GetGameTask()->GetMatch() : nullptr;
  if (match) {
    match->GetCameraParams(camZoom, camHeight, camFov, camAngle);
    cameraType = match->GetCameraType();
    cameraFollow = match->GetCameraFollow();
  } else {
    camZoom = GetConfiguration()->GetReal("camera_zoom", _default_CameraZoom);
    camHeight = GetConfiguration()->GetReal("camera_height", _default_CameraHeight);
    camFov = GetConfiguration()->GetReal("camera_fov", _default_CameraFOV);
    camAngle = GetConfiguration()->GetReal("camera_anglefactor", _default_CameraAngleFactor);
    cameraType = std::clamp(GetConfiguration()->GetInt("camera_type", 0), 0, 7);
    cameraFollow = std::clamp(GetConfiguration()->GetInt("camera_follow", 0), 0, 1);
  }

  canvas = new Gui2Image(windowManager, "image_pes13_camera_menu", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  this->SetFocus();
  this->Show();
  RenderCanvas();
}

CameraPage::~CameraPage() {}

void CameraPage::ApplyPreset(float zoom, float height, float fov, float angleFactor) {
  camZoom = std::clamp(zoom, 0.0f, 1.0f);
  camHeight = std::clamp(height, 0.0f, 1.0f);
  camFov = std::clamp(fov, 0.0f, 1.0f);
  camAngle = std::clamp(angleFactor, 0.0f, 1.0f);
  UpdateCamera();
  needsRedraw = true;
}

void CameraPage::OnClose() {
  if (Verbose())
    printf("saving camera settings\n");
  GetConfiguration()->SaveFile(GetConfigFilename());
}

void CameraPage::UpdateCamera() {
  GetConfiguration()->Set("camera_zoom", camZoom);
  GetConfiguration()->Set("camera_height", camHeight);
  GetConfiguration()->Set("camera_fov", camFov);
  GetConfiguration()->Set("camera_anglefactor", camAngle);
  GetConfiguration()->SetInt("camera_type", cameraType);
  GetConfiguration()->SetInt("camera_follow", cameraFollow);
  if (Match* match = GetGameTask() ? GetGameTask()->GetMatch() : nullptr) {
    match->SetCameraParams(camZoom, camHeight, camFov, camAngle);
    match->SetCameraType(cameraType);
    match->SetCameraFollow(cameraFollow);
    match->RefreshPausedCamera();
  }
}

void CameraPage::RenderCanvas() {
  needsRedraw = false;
  rowHits.clear();

  const unsigned long now_ms = EnvironmentManager::GetInstance().GetTime_ms();
  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);
  std::string trackTitle = "Rio Stadium Groove";
  if (GetGameTask() && GetGameTask()->GetMenuScene()) {
    trackTitle = GetGameTask()->GetMenuScene()->GetCurrentTrackTitle();
  }

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    // Translucent dark wash over the LIVE pitch behind so camera changes preview immediately.
    pes13::ClearSurface(dst, 4, 8, 14, 92);
    pes13::DrawTopLeftMusicPill(dst, font, trackTitle, now_ms, hoveredMusicPill, musicPillHitPx);

    const int leftX = static_cast<int>(W * 0.14f);
    const int rightX = static_cast<int>(W * 0.86f);
    const int headerY = static_cast<int>(H * 0.145f);
    pes13::DrawTextUTF8(dst, font, TR("camera_title"), leftX + 20, headerY,
                        std::max(18, static_cast<int>(H * 0.036f)), {245, 250, 255, 255},
                        static_cast<int>(W * 0.45f), false, true);
    DrawDottedLine(dst, static_cast<int>(W * 0.06f), rightX, headerY + static_cast<int>(H * 0.045f),
                   {220, 238, 255, 220}, 10, 3);

    const std::string valFollow =
        (cameraFollow == 0) ? TR("camera_follow_ball") : TR("camera_follow_player");
    const std::string zoomStr = std::to_string(static_cast<int>(std::lround(camZoom * 10.0f)));
    const std::string heightStr = std::to_string(static_cast<int>(std::lround(camHeight * 10.0f)));
    const std::string angleStr = std::to_string(static_cast<int>(std::lround(camAngle * 10.0f)));

    struct RowDef {
      std::string label;
      std::string value;
      bool hasValue = true;
    };
    const RowDef rows[kRowCount] = {
        {TR("camera_type_label"), TR(CameraTypeLocaleKey(cameraType)), true},
        {TR("camera_follow_label"), valFollow, true},
        {TR("camera_zoom"), zoomStr, true},
        {TR("camera_height"), heightStr, true},
        {TR("camera_angle"), angleStr, true},
        {TR("action_back"), "", false},
    };

    const float startYPct = 25.0f;
    const float stepYPct = 6.6f;
    const int fontPx = std::max(16, static_cast<int>(H * 0.032f));
    for (int i = 0; i < kRowCount; ++i) {
      const float ryPct = startYPct + i * stepYPct;
      const int ry = static_cast<int>(H * ryPct / 100.0f);
      const int rh = static_cast<int>(H * 0.056f);
      const bool active = (i == selectedRow);
      const bool hovered = (i == hoveredRow);

      if (active) {
        DrawCyanGlowBar(dst, leftX + 4, rightX - leftX - 4, ry - 2, rh);
        DrawTrianglePointer(dst, leftX + 12, ry + rh / 2 - 2, std::max(6, rh / 4));
      } else if (hovered) {
        pes13::FillRectAlpha(dst, {leftX + 12, ry, rightX - leftX - 24, rh - 4}, 25, 95, 165, 95);
      }

      const SDL_Color col =
          active ? SDL_Color{255, 255, 255, 255} : SDL_Color{225, 236, 248, 228};
      pes13::DrawTextUTF8(dst, font, rows[i].label, leftX + 24, ry + 4, fontPx, col,
                          static_cast<int>(W * 0.36f), false, true);

      if (rows[i].hasValue) {
        const int valCenterX = static_cast<int>(W * 0.675f);
        if (active) {
          pes13::DrawTextUTF8(dst, font, "<", static_cast<int>(W * 0.515f), ry + 4, fontPx,
                              {120, 238, 255, 255}, 30, true, true);
          pes13::DrawTextUTF8(dst, font, ">", static_cast<int>(W * 0.835f), ry + 4, fontPx,
                              {120, 238, 255, 255}, 30, true, true);
        }
        pes13::DrawTextUTF8(dst, font, rows[i].value, valCenterX, ry + 4, fontPx, col,
                            static_cast<int>(W * 0.28f), true, true);
      }

      rowHits.push_back({13.0f, ryPct, 74.0f, 5.8f, i});
    }
  });
}

void CameraPage::AdjustRow(int delta) {
  windowManager->PlayHoverSound();
  switch (selectedRow) {
    case 0:
      cameraType = ((cameraType + delta) % 8 + 8) % 8;
      break;
    case 1:
      cameraFollow = ((cameraFollow + delta) % 2 + 2) % 2;
      break;
    case 2:
      camZoom = std::clamp(camZoom + delta * 0.1f, 0.0f, 1.0f);
      break;
    case 3:
      camHeight = std::clamp(camHeight + delta * 0.1f, 0.0f, 1.0f);
      break;
    case 4:
      camAngle = std::clamp(camAngle + delta * 0.1f, 0.0f, 1.0f);
      break;
    default:
      return;
  }
  UpdateCamera();
  needsRedraw = true;
}

void CameraPage::ActivateRow() {
  windowManager->PlayClickSound();
  if (selectedRow == kRowCount - 1) {
    GoBack();
  } else {
    AdjustRow(1);
  }
}

void CameraPage::Process() {
  Gui2Page::Process();

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);
  const bool nowHoverMusic = pes13::HitRect(mouse, 3.2f, 3.2f, 25.5f, 5.0f);
  if (nowHoverMusic != hoveredMusicPill) {
    hoveredMusicPill = nowHoverMusic;
    needsRedraw = true;
  }
  if (mouse.clicked && nowHoverMusic) {
    windowManager->PlayClickSound();
    if (GetGameTask() && GetGameTask()->GetMenuScene())
      GetGameTask()->GetMenuScene()->NextTrack();
    needsRedraw = true;
    return;
  }

  int nowHover = -1;
  if (mouse.inBounds) {
    for (const auto& rh : rowHits) {
      if (pes13::HitRect(mouse, rh.x, rh.y, rh.w, rh.h)) {
        nowHover = rh.rowIdx;
        break;
      }
    }
  }
  if (nowHover != hoveredRow) {
    hoveredRow = nowHover;
    if (nowHover >= 0 && nowHover != selectedRow) {
      selectedRow = nowHover;
      windowManager->PlayHoverSound();
    }
    needsRedraw = true;
  }
  if (mouse.clicked && nowHover >= 0) {
    selectedRow = nowHover;
    if (selectedRow == kRowCount - 1) {
      ActivateRow();
      return;
    }
    if (mouse.x < 67.5f) {
      AdjustRow(-1);
    } else {
      AdjustRow(1);
    }
    return;
  }

  if (needsRedraw) {
    RenderCanvas();
  }
}

void CameraPage::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsTabNext() || event->IsTabPrev()) {
    const int delta = event->IsTabNext() ? 1 : -1;
    selectedRow = ((selectedRow + delta) % kRowCount + kRowCount) % kRowCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  const Vector3 dir = event->GetDirection();
  if (fabs(dir.coords[1]) > 0.5f) {
    const int delta = (dir.coords[1] > 0.0f) ? 1 : -1;
    selectedRow = ((selectedRow + delta) % kRowCount + kRowCount) % kRowCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (fabs(dir.coords[0]) > 0.5f) {
    AdjustRow(dir.coords[0] > 0.0f ? 1 : -1);
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivateRow();
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    windowManager->PlayClickSound();
    GoBack();
    event->Accept();
    return;
  }
  event->Ignore();
}

void CameraPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_UP)) {
    selectedRow = ((selectedRow - 1) % kRowCount + kRowCount) % kRowCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_DOWN)) {
    selectedRow = (selectedRow + 1) % kRowCount;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_LEFT)) {
    AdjustRow(-1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RIGHT)) {
    AdjustRow(1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_RETURN) || event->GetKeyOnce(SDLK_KP_ENTER)) {
    ActivateRow();
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_ESCAPE)) {
    windowManager->PlayClickSound();
    GoBack();
    event->Accept();
    return;
  }
  event->Ignore();
}
