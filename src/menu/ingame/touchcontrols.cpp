#include "touchcontrols.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "managers/usereventmanager.hpp"
#include "utils/gui2/windowmanager.hpp"
#include "utils/localization.hpp"
#ifdef GF_USE_RMLUI
#include "systems/graphics/ui/rml_ui_manager.hpp"
#endif

namespace {

struct TouchBtnSpec {
  float cx, cy, w, h;
  const char* label;
  unsigned char r, g, b;
};

static constexpr TouchBtnSpec kTouchBtnSpecs[4] = {
    {76.5f, 84.5f, 8.8f, 15.6f, "PAS", 95, 217, 70},
    {79.5f, 62.5f, 8.8f, 15.6f, "ARA", 230, 204, 60},
    {90.5f, 54.5f, 9.2f, 16.4f, "SUT", 223, 83, 83},
    {90.0f, 81.5f, 11.2f, 19.9f, "KOSU", 52, 184, 234},
};

}  // namespace

Gui2TouchControls::Gui2TouchControls(Gui2WindowManager* windowManager)
    : Gui2View(windowManager, "touch_controls", 0.0f, 0.0f, 100.0f, 100.0f) {
#ifdef GF_USE_RMLUI
  return;
#endif
  stickBaseImg = new Gui2Image(windowManager, "touch_stick_base", 7.5f, 60.7f, 15.6f, 27.6f);
  this->AddView(stickBaseImg);
  stickBaseImg->Show();

  stickKnobImg = new Gui2Image(windowManager, "touch_stick_knob", 11.5f, 67.8f, 7.6f, 13.5f);
  this->AddView(stickKnobImg);
  stickKnobImg->Show();

  for (int i = 0; i < 4; ++i) {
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

  pauseBg = new Gui2Image(windowManager, "touch_pause_bg", 92.8f, 2.2f, 5.2f, 8.2f);
  this->AddView(pauseBg);
  pauseBg->Show();

  pauseCap = new Gui2Caption(windowManager, "touch_pause_lbl", 93.6f, 4.4f, 4.0f, 2.8f, "II");
  pauseCap->SetColor(Vector3(245, 250, 255));
  pauseCap->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(pauseCap);
  pauseCap->SetPosition(95.4f - pauseCap->GetTextWidthPercent() * 0.5f, 4.5f);
  pauseCap->Show();

  academyGkBg = new Gui2Image(windowManager, "touch_gk_bg", 72.8f, 2.2f, 18.0f, 8.2f);
  this->AddView(academyGkBg);
  academyGkBg->Hide();

  academyGkCap =
      new Gui2Caption(windowManager, "touch_gk_lbl", 73.5f, 4.5f, 16.5f, 2.5f, "KALECI");
  academyGkCap->SetColor(Vector3(255, 230, 110));
  academyGkCap->SetOutlineColor(Vector3(0, 0, 0));
  this->AddView(academyGkCap);
  academyGkCap->SetPosition(81.8f - academyGkCap->GetTextWidthPercent() * 0.5f, 4.6f);
  academyGkCap->Hide();

  ApplyResponsiveLayout();
}

Gui2TouchControls::~Gui2TouchControls() {
#ifdef GF_USE_RMLUI
  TouchVisualSnapshot empty;
  std::array<std::string, 5> labels{};
  std::array<std::string, 5> icons{};
  RmlUiManager::GetInstance().UpdateGameplayTouchState(false, false, empty, labels, icons, "", "",
                                                      "");
#endif
}

void Gui2TouchControls::Hide() {
  Gui2View::Hide();
#ifdef GF_USE_RMLUI
  TouchVisualSnapshot empty;
  std::array<std::string, 5> labels{};
  std::array<std::string, 5> icons{};
  RmlUiManager::GetInstance().UpdateGameplayTouchState(false, false, empty, labels, icons, "", "",
                                                      "");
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
      if (dist <= rad) {
        if (dist >= rad - 2.0f) {
          i2d->DrawRectangle(x, y, 1, 1, Vector3(220, 235, 245), 95);
        } else {
          i2d->DrawRectangle(x, y, 1, 1, Vector3(12, 20, 30), 100);
        }
      }
    }
  }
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
        if (dist >= rad - 2.4f) {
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
  PaintCircleImage(stickKnobImg, 240, 245, 250, 235, 255, 255, 255, 245);
  for (int i = 0; i < 4; ++i) {
    const auto& s = kTouchBtnSpecs[i];
    PaintCircleImage(btnImgs[i], 14, 22, 36, 150, s.r, s.g, s.b, 235);
  }
  PaintPillImage(pauseBg, 14, 24, 42, 175, 220, 235, 250, 200);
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
  for (int i = 0; i < 4; ++i) {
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
    pauseCap->SetPosition(
        (L.pauseX + L.pauseW * 0.5f) * 100.0f - pauseCap->GetTextWidthPercent() * 0.5f,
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

  RepaintAllControls();
}

void Gui2TouchControls::UpdateVisuals(bool isAcademyMode) {
#ifdef GF_USE_RMLUI
  const TouchVisualSnapshot snap = UserEventManager::GetInstance().GetTouchVisualSnapshot();
  std::array<std::string, 5> labels;
  std::array<std::string, 5> icons;
  if (snap.context == TouchGameplayContext::Defense) {
    labels = {TR("touch_switch"), TR("touch_press"), TR("touch_slide"), TR("touch_sprint"),
              TR("touch_team_press")};
    icons = {
        "media/ui/touch/icon_switch.png",
        "media/ui/touch/icon_press.png",
        "media/ui/touch/icon_slide.png",
        "media/ui/touch/icon_sprint.png",
        "media/ui/touch/icon_press.png",
    };
  } else {
    labels = {TR("touch_pass"), TR("touch_cross"), TR("touch_shoot"), TR("touch_sprint_skill"),
              TR("touch_through")};
    icons = {
        "media/ui/touch/icon_pass.png",
        "media/ui/touch/icon_pass.png",
        "media/ui/touch/icon_shoot.png",
        "media/ui/touch/icon_sprint.png",
        "media/ui/touch/icon_through.png",
    };
  }

  std::string callout;
  if (snap.context == TouchGameplayContext::Defense) {
    if (snap.btnActive[1] && !snap.btnLocked[1] && snap.btnSwipe[1] == TouchSwipeDir::Up) {
      callout = "TEAMMATE PRESS";
    }
  } else {
    if (snap.btnActive[0] && !snap.btnLocked[0] && snap.btnSwipe[0] == TouchSwipeDir::Up) {
      callout = "LOB PASS";
    } else if (snap.btnActive[1] && !snap.btnLocked[1] && snap.btnSwipe[1] == TouchSwipeDir::Up) {
      callout = "LOB THROUGH";
    } else if (snap.btnActive[2] && !snap.btnLocked[2]) {
      switch (snap.btnSwipe[2]) {
        case TouchSwipeDir::Up:
          callout = "CHIP SHOT";
          break;
        case TouchSwipeDir::Right:
          callout = "POWER SHOT";
          break;
        case TouchSwipeDir::Down:
          callout = "FINESSE SHOT";
          break;
        case TouchSwipeDir::Left:
          callout = "FAKE SHOT";
          break;
        default:
          break;
      }
    } else if (snap.btnActive[3] && !snap.btnLocked[3] && snap.btnSwipe[3] != TouchSwipeDir::None) {
      callout = "SKILL MOVE";
    }
  }

  std::string spTitle;
  std::string spHint;
  if (snap.context == TouchGameplayContext::SetPieceFreeKick) {
    spTitle = TR("touch_setpiece_fk");
    spHint = TR("touch_setpiece_hint");
  } else if (snap.context == TouchGameplayContext::SetPieceCorner) {
    spTitle = TR("touch_setpiece_corner");
    spHint = TR("touch_setpiece_hint");
  } else if (snap.context == TouchGameplayContext::SetPiecePenalty) {
    spTitle = TR("touch_setpiece_penalty");
    spHint = TR("touch_setpiece_hint");
  }

  RmlUiManager::GetInstance().UpdateGameplayTouchState(true, isAcademyMode, snap, labels, icons,
                                                      callout, spTitle, spHint);
#else
  ApplyResponsiveLayout();

  const TouchVisualSnapshot snap = UserEventManager::GetInstance().GetTouchVisualSnapshot();

  if (std::fabs(snap.stickX - prevStickX) > 0.01f || std::fabs(snap.stickY - prevStickY) > 0.01f) {
    prevStickX = snap.stickX;
    prevStickY = snap.stickY;
    if (stickKnobImg) {
      const TouchControlLayout L = UserEventManager::GetInstance().GetTouchControlLayout();
      const float kw = L.stickKnobW * 100.0f;
      const float kh = L.stickKnobH * 100.0f;
      stickKnobImg->SetPosition(L.stickCx * 100.0f - kw * 0.5f + snap.stickX * 4.8f * L.aspectScale,
                                L.stickCy * 100.0f - kh * 0.5f - snap.stickY * 8.4f);
    }
  }

  for (int i = 0; i < 4; ++i) {
    if (snap.btnActive[i] != prevBtnState[i]) {
      prevBtnState[i] = snap.btnActive[i];
      if (btnCaps[i]) {
        btnCaps[i]->SetColor(snap.btnActive[i] ? Vector3(255, 225, 80) : Vector3(245, 250, 255));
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
