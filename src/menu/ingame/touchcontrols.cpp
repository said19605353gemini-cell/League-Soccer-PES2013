#include "touchcontrols.hpp"

#include <algorithm>
#include <cmath>

#include "managers/usereventmanager.hpp"
#include "utils/gui2/windowmanager.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif

namespace {

struct TouchBtnSpec {
  float cx, cy, w, h;
  const char* label;
  unsigned char r, g, b;
};

static constexpr TouchBtnSpec kTouchBtnSpecs[7] = {
    {79.0f, 83.0f, 7.6f, 13.5f, "PAS", 30, 120, 225},     // ShortPass / Pressure
    {72.0f, 67.5f, 7.0f, 12.4f, "ARA", 16, 175, 200},     // LongPass / KeeperRush
    {85.5f, 55.5f, 7.0f, 12.4f, "ORTA", 215, 155, 24},    // HighPass / Sliding
    {91.5f, 72.0f, 8.2f, 14.6f, "SUT", 215, 45, 58},      // Shot / TeamPressure
    {92.0f, 37.5f, 6.8f, 12.0f, "KOSU", 32, 175, 95},     // Sprint
    {65.0f, 84.0f, 6.5f, 11.5f, "DEGIS", 85, 105, 135},   // Switch
    {80.0f, 40.0f, 6.4f, 11.3f, "PLASE", 135, 75, 210},   // R2 Finesse Shot / Dribble
};

}  // namespace

Gui2TouchControls::Gui2TouchControls(Gui2WindowManager* windowManager)
    : Gui2View(windowManager, "touch_controls", 0.0f, 0.0f, 100.0f, 100.0f) {
#ifdef GF_USE_RMLUI
  return;
#endif
  // Left analog pad centered at (14.5%, 74.0%) matching UserEventManager::HandleTouchEvent
  stickBaseImg = new Gui2Image(windowManager, "touch_stick_base", 6.5f, 59.8f, 16.0f, 28.4f);
  this->AddView(stickBaseImg);
  stickBaseImg->Show();

  stickKnobImg = new Gui2Image(windowManager, "touch_stick_knob", 11.2f, 68.1f, 6.6f, 11.8f);
  this->AddView(stickKnobImg);
  stickKnobImg->Show();

  for (int i = 0; i < 7; ++i) {
    const auto& s = kTouchBtnSpecs[i];
    btnImgs[i] = new Gui2Image(windowManager, "touch_btn_" + std::to_string(i), s.cx - s.w * 0.5f,
                               s.cy - s.h * 0.5f, s.w, s.h);
    this->AddView(btnImgs[i]);
    btnImgs[i]->Show();

    btnCaps[i] = new Gui2Caption(windowManager, "touch_lbl_" + std::to_string(i), s.cx - s.w * 0.5f,
                                 s.cy - 1.3f, s.w, 2.6f, s.label);
    btnCaps[i]->SetColor(Vector3(245, 250, 255));
    btnCaps[i]->SetOutlineColor(Vector3(0, 0, 0));
    this->AddView(btnCaps[i]);
    const float tw = btnCaps[i]->GetTextWidthPercent();
    btnCaps[i]->SetPosition(s.cx - tw * 0.5f, s.cy - 1.3f);
    btnCaps[i]->Show();
  }

  // Top-right Pause touch pill
  pauseBg = new Gui2Image(windowManager, "touch_pause_bg", 89.0f, 2.8f, 9.2f, 6.4f);
  this->AddView(pauseBg);
  pauseBg->Show();

  pauseCap = new Gui2Caption(windowManager, "touch_pause_lbl", 91.6f, 4.4f, 6.0f, 2.8f, "II");
  pauseCap->SetColor(Vector3(245, 250, 255));
  pauseCap->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(pauseCap);
  pauseCap->SetPosition(93.6f - pauseCap->GetTextWidthPercent() * 0.5f, 4.5f);
  pauseCap->Show();

  // Academy Goalkeeper toggle touch pill
  academyGkBg = new Gui2Image(windowManager, "touch_gk_bg", 69.0f, 2.8f, 18.5f, 6.4f);
  this->AddView(academyGkBg);
  academyGkBg->Hide();

  academyGkCap =
      new Gui2Caption(windowManager, "touch_gk_lbl", 70.0f, 4.5f, 16.5f, 2.5f, "KALECI");
  academyGkCap->SetColor(Vector3(255, 230, 110));
  academyGkCap->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(academyGkCap);
  academyGkCap->SetPosition(78.25f - academyGkCap->GetTextWidthPercent() * 0.5f, 4.6f);
  academyGkCap->Hide();

  ApplyResponsiveLayout();
}

Gui2TouchControls::~Gui2TouchControls() {
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().UpdateGameplayTouchState(false, false, 0.0f, 0.0f, nullptr);
#endif
}

void Gui2TouchControls::Hide() {
  Gui2View::Hide();
#ifdef GF_USE_RMLUI
  RmlUiManager::GetInstance().UpdateGameplayTouchState(false, false, 0.0f, 0.0f, nullptr);
#endif
}

void Gui2TouchControls::PaintJoystickBaseImage(Gui2Image* img) {
  if (!img || !img->GetImage2D()) {
    return;
  }
  auto i2d = img->GetImage2D();
  const Vector3 sz = i2d->GetSize();
  const int w = static_cast<int>(sz.coords[0]);
  const int h = static_cast<int>(sz.coords[1]);
  if (w < 8 || h < 8) {
    return;
  }
  const float cx = (w - 1) * 0.5f;
  const float cy = (h - 1) * 0.5f;
  const float rad = std::min(cx, cy) - 1.5f;
  i2d->DrawRectangle(0, 0, w, h, Vector3(0, 0, 0), 0);

  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const float dx = static_cast<float>(x) - cx;
      const float dy = static_cast<float>(y) - cy;
      const float dist = std::sqrt(dx * dx + dy * dy);
      if (dist > rad) {
        continue;
      }
      if (dist >= rad - 2.6f) {
        i2d->DrawRectangle(x, y, 1, 1, Vector3(110, 215, 255), 215);
      } else if (std::fabs(dist - rad * 0.55f) < 1.0f) {
        i2d->DrawRectangle(x, y, 1, 1, Vector3(120, 195, 240), 115);
      } else {
        i2d->DrawRectangle(x, y, 1, 1, Vector3(12, 22, 38), 125);
      }
    }
  }

  const int markerOffset = std::max(4, static_cast<int>(rad * 0.78f));
  const int cxI = static_cast<int>(cx);
  const int cyI = static_cast<int>(cy);
  i2d->DrawRectangle(cxI - 3, cyI - markerOffset - 2, 7, 4, Vector3(150, 225, 255), 180);
  i2d->DrawRectangle(cxI - 3, cyI + markerOffset - 2, 7, 4, Vector3(150, 225, 255), 180);
  i2d->DrawRectangle(cxI - markerOffset - 2, cyI - 3, 4, 7, Vector3(150, 225, 255), 180);
  i2d->DrawRectangle(cxI + markerOffset - 2, cyI - 3, 4, 7, Vector3(150, 225, 255), 180);
  i2d->OnChange();
}

void Gui2TouchControls::PaintCircleImage(Gui2Image* img, unsigned char r, unsigned char g,
                                         unsigned char b, unsigned char fillAlpha,
                                         unsigned char borderR, unsigned char borderG,
                                         unsigned char borderB, unsigned char borderAlpha) {
  if (!img || !img->GetImage2D()) {
    return;
  }
  auto i2d = img->GetImage2D();
  const Vector3 sz = i2d->GetSize();
  const int w = static_cast<int>(sz.coords[0]);
  const int h = static_cast<int>(sz.coords[1]);
  if (w < 4 || h < 4) {
    return;
  }
  const float cx = (w - 1) * 0.5f;
  const float cy = (h - 1) * 0.5f;
  const float rad = std::min(cx, cy) - 1.0f;
  i2d->DrawRectangle(0, 0, w, h, Vector3(0, 0, 0), 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const float dx = static_cast<float>(x) - cx;
      const float dy = static_cast<float>(y) - cy;
      const float dist = std::sqrt(dx * dx + dy * dy);
      if (dist <= rad) {
        if (dist >= rad - 2.2f) {
          i2d->DrawRectangle(x, y, 1, 1, Vector3(borderR, borderG, borderB), borderAlpha);
        } else {
          i2d->DrawRectangle(x, y, 1, 1, Vector3(r, g, b), fillAlpha);
        }
      }
    }
  }
  i2d->OnChange();
}

void Gui2TouchControls::PaintPillImage(Gui2Image* img, unsigned char r, unsigned char g,
                                       unsigned char b, unsigned char fillAlpha,
                                       unsigned char borderR, unsigned char borderG,
                                       unsigned char borderB, unsigned char borderAlpha) {
  if (!img || !img->GetImage2D()) {
    return;
  }
  auto i2d = img->GetImage2D();
  const Vector3 sz = i2d->GetSize();
  const int w = static_cast<int>(sz.coords[0]);
  const int h = static_cast<int>(sz.coords[1]);
  if (w < 4 || h < 4) {
    return;
  }
  i2d->DrawRectangle(0, 0, w, h, Vector3(r, g, b), fillAlpha);
  i2d->DrawRectangle(0, 0, w, 2, Vector3(borderR, borderG, borderB), borderAlpha);
  i2d->DrawRectangle(0, h - 2, w, 2, Vector3(borderR, borderG, borderB), borderAlpha);
  i2d->DrawRectangle(0, 0, 2, h, Vector3(borderR, borderG, borderB), borderAlpha);
  i2d->DrawRectangle(w - 2, 0, 2, h, Vector3(borderR, borderG, borderB), borderAlpha);
  i2d->OnChange();
}

void Gui2TouchControls::RepaintAllControls() {
  PaintJoystickBaseImage(stickBaseImg);
  PaintCircleImage(stickKnobImg, 25, 195, 255, 200, 235, 248, 255, 240);
  for (int i = 0; i < 7; ++i) {
    const auto& s = kTouchBtnSpecs[i];
    PaintCircleImage(btnImgs[i], s.r, s.g, s.b, 145, 235, 242, 255, 210);
  }
  PaintPillImage(pauseBg, 14, 24, 42, 165, 160, 210, 255, 215);
  PaintPillImage(academyGkBg, 22, 60, 108, 175, 255, 210, 65, 225);
}

void Gui2TouchControls::ApplyResponsiveLayout() {
  const TouchControlLayout L = UserEventManager::GetInstance().GetTouchControlLayout();
  const float sig = L.stickCx * 100.0f + L.pauseX * 10.0f + L.aspectScale;
  if (std::fabs(sig - prevLayoutSignature) < 0.005f) {
    return;
  }
  prevLayoutSignature = sig;

  if (stickBaseImg) {
    const float w = L.stickRx * 200.0f;
    const float h = L.stickRy * 200.0f;
    stickBaseImg->SetSize(w, h);
    stickBaseImg->SetPosition(L.stickCx * 100.0f - w * 0.5f, L.stickCy * 100.0f - h * 0.5f);
  }
  if (stickKnobImg) {
    const float kw = L.stickKnobW * 100.0f;
    const float kh = L.stickKnobH * 100.0f;
    const float curX = (prevStickX > -50.0f) ? prevStickX : 0.0f;
    const float curY = (prevStickY > -50.0f) ? prevStickY : 0.0f;
    stickKnobImg->SetSize(kw, kh);
    stickKnobImg->SetPosition(L.stickCx * 100.0f - kw * 0.5f + curX * 4.8f * L.aspectScale,
                              L.stickCy * 100.0f - kh * 0.5f - curY * 8.4f);
  }
  for (int i = 0; i < 7; ++i) {
    const float bw = L.btnW[i] * 100.0f;
    const float bh = L.btnH[i] * 100.0f;
    const float cx = L.btnCx[i] * 100.0f;
    const float cy = L.btnCy[i] * 100.0f;
    if (btnImgs[i]) {
      btnImgs[i]->SetSize(bw, bh);
      btnImgs[i]->SetPosition(cx - bw * 0.5f, cy - bh * 0.5f);
    }
    if (btnCaps[i]) {
      const float tw = btnCaps[i]->GetTextWidthPercent();
      btnCaps[i]->SetPosition(cx - tw * 0.5f, cy - 1.3f);
    }
  }
  if (pauseBg) {
    pauseBg->SetSize(L.pauseW * 100.0f, L.pauseH * 100.0f);
    pauseBg->SetPosition(L.pauseX * 100.0f, L.pauseY * 100.0f);
  }
  if (pauseCap) {
    pauseCap->SetPosition((L.pauseX + L.pauseW * 0.5f) * 100.0f - pauseCap->GetTextWidthPercent() * 0.5f,
                          L.pauseY * 100.0f + 1.7f);
  }
  if (academyGkBg) {
    academyGkBg->SetSize(L.gkW * 100.0f, L.gkH * 100.0f);
    academyGkBg->SetPosition(L.gkX * 100.0f, L.gkY * 100.0f);
  }
  if (academyGkCap) {
    academyGkCap->SetPosition(
        (L.gkX + L.gkW * 0.5f) * 100.0f - academyGkCap->GetTextWidthPercent() * 0.5f,
        L.gkY * 100.0f + 1.8f);
  }

  // Gui2Image::SetSize reallocates an empty transparent surface, so repaint AFTER resizing.
  RepaintAllControls();
}

void Gui2TouchControls::UpdateVisuals(bool isAcademyMode) {
#ifdef GF_USE_RMLUI
  float sx = 0.0f;
  float sy = 0.0f;
  bool stickActive = false;
  bool btnState[7] = {false, false, false, false, false, false, false};
  UserEventManager::GetInstance().GetTouchVisualState(sx, sy, stickActive, btnState);
  (void)stickActive;
  RmlUiManager::GetInstance().UpdateGameplayTouchState(true, isAcademyMode, sx, sy, btnState);
#else
  ApplyResponsiveLayout();

  float sx = 0.0f;
  float sy = 0.0f;
  bool stickActive = false;
  bool btnState[7] = {false, false, false, false, false, false, false};
  UserEventManager::GetInstance().GetTouchVisualState(sx, sy, stickActive, btnState);
  (void)stickActive;

  if (std::fabs(sx - prevStickX) > 0.01f || std::fabs(sy - prevStickY) > 0.01f) {
    prevStickX = sx;
    prevStickY = sy;
    if (stickKnobImg) {
      const TouchControlLayout L = UserEventManager::GetInstance().GetTouchControlLayout();
      const float kw = L.stickKnobW * 100.0f;
      const float kh = L.stickKnobH * 100.0f;
      stickKnobImg->SetPosition(L.stickCx * 100.0f - kw * 0.5f + sx * 4.8f * L.aspectScale,
                                L.stickCy * 100.0f - kh * 0.5f - sy * 8.4f);
    }
  }

  for (int i = 0; i < 7; ++i) {
    if (btnState[i] != prevBtnState[i]) {
      prevBtnState[i] = btnState[i];
      if (btnCaps[i]) {
        btnCaps[i]->SetColor(btnState[i] ? Vector3(255, 225, 80) : Vector3(245, 250, 255));
      }
    }
  }

  if (isAcademyMode != prevAcademyVisible) {
    prevAcademyVisible = isAcademyMode;
    if (academyGkBg && academyGkCap) {
      if (isAcademyMode) {
        academyGkBg->Show();
        academyGkCap->Show();
      } else {
        academyGkBg->Hide();
        academyGkCap->Hide();
      }
    }
  }
#endif
}
