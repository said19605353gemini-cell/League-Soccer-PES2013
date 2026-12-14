#include "button.hpp"

#include <algorithm>
#include <cmath>

#include "base/sdl_surface.hpp"

namespace blunted {

Gui2Button::Gui2Button(Gui2WindowManager* windowManager, const std::string& name, float x_percent,
                       float y_percent, float width_percent, float height_percent,
                       const std::string& caption)
    : Gui2View(windowManager, name, x_percent, y_percent, width_percent, height_percent) {
  isSelectable = true;

  color = windowManager->GetStyle()->GetColor(e_DecorationType_Bright1);

  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  image = windowManager->CreateImage2D(name, w, h, true);

  captionView =
      new Gui2Caption(windowManager, name + "caption", 1.2, 0.3,
                      std::max(0.1f, width_percent - 2.4f), height_percent - 0.6, caption);
  this->AddView(captionView);
  captionView->Show();

  fadeOutTime_ms = 200;
  fadeOut_ms = fadeOutTime_ms;

  toggleable = false;
  toggled = false;
  active = true;

  Redraw();
}

Gui2Button::~Gui2Button() {}

void Gui2Button::GetImages(std::vector<boost::intrusive_ptr<Image2D>>& target) {
  target.push_back(image);
  Gui2View::GetImages(target);
}

void Gui2Button::Process() {
  // printf("gui2button %s :: processing\n", name.c_str());
  if (fadeOut_ms <= fadeOutTime_ms) {
    fadeOut_ms += windowManager->GetTimeStep_ms();
    if (!IsFocussed() && fadeOut_ms <= fadeOutTime_ms) {  // cool fadeout effect!
      Redraw();
    }
  }

  Gui2View::Process();
}

void Gui2Button::SetColor(const Vector3& color) {
  this->color = color;
  captionView->SetColor(color);
  Redraw();
}

void Gui2Button::Redraw() {
  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);

  // PES 2013 metallic horizontal menu bar with left accent stripe
  Vector3 baseColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark1);
  Vector3 borderColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark2);
  if (!active) {
    baseColor = borderColor;
    image->DrawRectangle(0, 0, w, h, baseColor, 120);
  } else {
    float bias = IsFocussed() ? 0.0f : std::clamp(fadeOut_ms / (float)fadeOutTime_ms, 0.0f, 1.0f);
    Vector3 accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);

    if (toggleable && toggled) {
      accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);
      bias = 0.0f;
    }

    Vector3 activeTop = accentColor * 0.56f + baseColor * 0.44f;
    Vector3 activeBottom = accentColor * 0.20f + baseColor * 0.80f;
    Vector3 idleTop(20, 34, 62);
    Vector3 idleBottom(9, 16, 32);
    int finalAlpha = 216 + int(39.0f * (1.0f - bias));

    for (int row = 0; row < h; row++) {
      float t = (h > 1) ? static_cast<float>(row) / static_cast<float>(h - 1) : 0.0f;
      // Glossy PES 2013 upper bevel in the top 42% of the bar
      float gloss = (t < 0.42f) ? (1.0f - t / 0.42f) * 0.14f * (1.0f - bias * 0.6f) : 0.0f;
      Vector3 rowActive = activeTop * (1.0f - t) + activeBottom * t;
      Vector3 rowIdle = idleTop * (1.0f - t) + idleBottom * t;
      Vector3 rowColor = rowActive * (1.0f - bias) + rowIdle * bias;
      rowColor = rowColor * (1.0f - gloss) + Vector3(240, 250, 255) * gloss;
      image->DrawRectangle(0, row, w, 1, rowColor, finalAlpha);
    }

    int stripeW = std::min(6, std::max(2, w));
    Vector3 stripeColor = accentColor * (1.0f - bias) + borderColor * bias;
    image->DrawRectangle(0, 0, stripeW, h, stripeColor, 255);

    if (IsFocussed() || (toggleable && toggled)) {
      image->DrawRectangle(0, 0, w, 1, accentColor, 255);
      image->DrawRectangle(0, h - 1, w, 1, accentColor, 255);
      if (w > 2)
        image->DrawRectangle(w - 1, 0, 1, h, accentColor, 200);
    } else {
      image->DrawRectangle(0, 0, w, 1, borderColor, 140);
      image->DrawRectangle(0, h - 1, w, 1, borderColor, 190);
    }
  }

  image->OnChange();
}

void Gui2Button::ProcessWindowingEvent(WindowingEvent* event) {
  if (event->IsActivate() && active) {
    windowManager->PlayClickSound();
    if (toggleable) {
      if (toggled) {
        toggled = false;
      } else {
        toggled = true;
      }
      Redraw();
    }
    sig_OnClick(this);
  } else {
    event->Ignore();
  }
}

void Gui2Button::OnGainFocus() {
  windowManager->PlayHoverSound();
  Redraw();
  sig_OnGainFocus(this);
}

void Gui2Button::OnLoseFocus() {
  fadeOut_ms = 0;
  sig_OnLoseFocus(this);
}

}  // namespace blunted
