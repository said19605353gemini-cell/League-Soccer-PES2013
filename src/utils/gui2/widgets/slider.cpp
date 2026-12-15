#include "slider.hpp"

#include <algorithm>
#include <cmath>

#include "../windowmanager.hpp"
#include "base/sdl_surface.hpp"

namespace blunted {

Gui2Slider::Gui2Slider(Gui2WindowManager* windowManager, const std::string& name, float x_percent,
                       float y_percent, float width_percent, float height_percent,
                       const std::string& caption)
    : Gui2View(windowManager, name, x_percent, y_percent, width_percent, height_percent),
      quantizationSteps(51),
      caption(caption) {
  isSelectable = true;

  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  image = windowManager->CreateImage2D(name, w, h, true);

  fadeOutTime_ms = 200;
  fadeOut_ms = fadeOutTime_ms;
  switchHelperDescriptionTime_ms = -1;
  switchHelperDescription_ms = 0;
  activeDescription = -1;

  value = 0.5f;
  quantizedValue = value;

  titleCaption = new Gui2Caption(windowManager, name + "caption", 1.0, height_percent * 0.03f,
                                 width_percent - 2.0f, height_percent * 0.34f, caption);
  this->AddView(titleCaption);
  titleCaption->Show();

  // Value text sits between the title and the track (drawn at 80% height);
  // 31% keeps it close to the title's size so it stays readable.
  valueCaption = new Gui2Caption(windowManager, name + "valuecaption", 1.0, height_percent * 0.39f,
                                 width_percent - 2.0f, height_percent * 0.31f, "");
  this->AddView(valueCaption);
  valueCaption->Show();

  customValueText = "";

  Redraw();
}

Gui2Slider::~Gui2Slider() {}

void Gui2Slider::GetImages(std::vector<boost::intrusive_ptr<Image2D>>& target) {
  target.push_back(image);
  Gui2View::GetImages(target);
}

void Gui2Slider::Process() {
  // printf("gui2slider %s :: processing\n", name.c_str());
  if (fadeOut_ms <= fadeOutTime_ms) {
    fadeOut_ms += windowManager->GetTimeStep_ms();
    if (!IsFocussed() && fadeOut_ms <= fadeOutTime_ms) {  // cool fadeout effect!
      Redraw();
    }
  }

  if (IsFocussed())
    switchHelperDescription_ms += windowManager->GetTimeStep_ms();
  if (switchHelperDescriptionTime_ms != -1 &&
      switchHelperDescription_ms > switchHelperDescriptionTime_ms) {
    switchHelperDescription_ms = 0;
    activeDescription++;
    if (activeDescription >= (signed int)helperValues.size())
      activeDescription = -1;  // reset loop
    if (!IsFocussed())
      activeDescription = -1;
    for (int i = -1; i < (signed int)helperValues.size(); i++) {
      if (i != activeDescription) {
        if (i == -1) {
          titleCaption->Hide();
        } else {
          helperValues.at((unsigned int)i).descriptionCaption->Hide();
        }

      } else {
        if (i == -1) {
          titleCaption->Show();
        } else {
          helperValues.at((unsigned int)i).descriptionCaption->Show();
        }
      }
    }
  }

  Gui2View::Process();
}

void Gui2Slider::Redraw() {
  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  float x_ratio = w / width_percent;   // 1% width in px
  float y_ratio = h / height_percent;  // 1% height in px
  (void)y_ratio;

  Vector3 darkColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark1);
  Vector3 brightColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  Vector3 accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright1);
  Vector3 trackColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark2);
  Vector3 goldColor = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);

  float bias = IsFocussed() ? 0.0f : (fadeOut_ms / (float)fadeOutTime_ms);
  bias = std::max(0.0f, std::min(1.0f, bias));

  // PES 2013 metallic horizontal slider card
  Vector3 activeTop = brightColor * 0.42f + darkColor * 0.58f;
  Vector3 activeBottom = brightColor * 0.16f + darkColor * 0.84f;
  Vector3 idleTop(18, 30, 56);
  Vector3 idleBottom(9, 16, 32);
  int bgAlpha = 212 + int(43.0f * (1.0f - bias));

  for (int row = 0; row < h; row++) {
    float t = (h > 1) ? static_cast<float>(row) / static_cast<float>(h - 1) : 0.0f;
    float gloss = (t < 0.35f) ? (1.0f - t / 0.35f) * 0.08f * (1.0f - bias * 0.5f) : 0.0f;
    Vector3 rowActive = activeTop * (1.0f - t) + activeBottom * t;
    Vector3 rowIdle = idleTop * (1.0f - t) + idleBottom * t;
    Vector3 rowColor = rowActive * (1.0f - bias) + rowIdle * bias;
    rowColor = rowColor * (1.0f - gloss) + Vector3(230, 246, 255) * gloss;
    image->DrawRectangle(0, row, w, 1, rowColor, bgAlpha);
  }

  int stripeW = std::min(5, std::max(2, w));
  Vector3 stripeCol = IsFocussed() ? goldColor : (brightColor * (1.0f - bias) + trackColor * bias);
  image->DrawRectangle(0, 0, stripeW, h, stripeCol, 255);

  if (IsFocussed()) {
    image->DrawRectangle(0, 0, w, 1, brightColor, 255);
    image->DrawRectangle(0, h - 1, w, 1, brightColor, 255);
    if (w > 2)
      image->DrawRectangle(w - 1, 0, 1, h, brightColor, 200);
  } else {
    image->DrawRectangle(0, 0, w, 1, trackColor, 150);
    image->DrawRectangle(0, h - 1, w, 1, trackColor, 190);
  }

  if (valueCaption) {
    valueCaption->SetColor(IsFocussed() ? goldColor : brightColor);
  }

  // PES 2013 segmented power bar groove / track geometry
  int trackMarginX = int(round(x_ratio * 0.9f));
  int trackX = trackMarginX;
  int trackY = int(h * 0.78f);
  int trackW = std::max(4, w - trackMarginX * 2);
  int trackH = std::max(4, int(h * 0.14f));

  // Recessed track background
  image->DrawRectangle(trackX, trackY, trackW, trackH, Vector3(6, 12, 24), 235);

  // Filled progress bar (cyan -> ice-white sheen)
  int fillW = int(round(quantizedValue * trackW));
  if (fillW > 0) {
    for (int row = 0; row < trackH; row++) {
      float rt = (trackH > 1) ? static_cast<float>(row) / static_cast<float>(trackH - 1) : 0.0f;
      Vector3 topFill = IsFocussed() ? accentColor : brightColor;
      Vector3 botFill = IsFocussed() ? brightColor : (brightColor * 0.65f + darkColor * 0.35f);
      Vector3 rowFill = topFill * (1.0f - rt) + botFill * rt;
      image->DrawRectangle(trackX, trackY + row, fillW, 1, rowFill, 245);
    }
  }

  // Vertical PES segment dividers along the track (matches customSteps count when set)
  const int segments = customSteps.size() >= 2 ? static_cast<int>(customSteps.size()) : 10;
  for (int seg = 1; seg < segments; seg++) {
    int segX = trackX + (trackW * seg) / segments;
    image->DrawRectangle(segX, trackY + 1, 1, std::max(1, trackH - 2), darkColor, 175);
  }

  // Helper value markers (factory default gold/blue tick)
  for (unsigned int i = 0; i < helperValues.size(); i++) {
    float helperVal = helperValues.at(i).value;
    int tickX = trackX + int(round(helperVal * trackW)) - 1;
    Vector3 helperCol = (i == 0) ? goldColor : helperValues.at(i).color;
    image->DrawRectangle(tickX, trackY - 2, 2, trackH + 4, helperCol, 255);
  }

  // Crisp track frame border
  image->DrawRectangle(trackX, trackY, trackW, 1, trackColor, 255);
  image->DrawRectangle(trackX, trackY + trackH - 1, trackW, 1, trackColor, 255);
  image->DrawRectangle(trackX, trackY, 1, trackH, trackColor, 255);
  image->DrawRectangle(trackX + trackW - 1, trackY, 1, trackH, trackColor, 255);

  // Metallic slider thumb
  int thumbW = std::max(5, int(round(x_ratio * 0.55f)));
  int thumbH = std::max(9, int(h * 0.28f));
  int thumbY = trackY - (thumbH - trackH) / 2;
  int thumbX = trackX + int(round(quantizedValue * trackW)) - thumbW / 2;

  Vector3 thumbCol = IsFocussed() ? goldColor : accentColor;
  image->DrawRectangle(thumbX, thumbY, thumbW, thumbH, thumbCol, 255);
  image->DrawRectangle(thumbX, thumbY, thumbW, 1, Vector3(255, 255, 255), 255);
  image->DrawRectangle(thumbX, thumbY + thumbH - 1, thumbW, 1, darkColor, 255);

  image->OnChange();
  UpdateValueText();
}

void Gui2Slider::SetValueText(const std::string& text) {
  customValueText = text;
  UpdateValueText();
}

void Gui2Slider::UpdateValueText() {
  if (!valueCaption)
    return;

  std::string text = customValueText;
  if (text.empty()) {
    text = std::to_string(static_cast<int>(std::round(quantizedValue * 100.0f))) + "%";
  }
  valueCaption->SetCaption(text);
  UpdateValuePosition();
}

void Gui2Slider::UpdateValuePosition() {
  if (!valueCaption)
    return;
  const float textWidth = valueCaption->GetTextWidthPercent();
  const float x = std::max(1.0f, width_percent - textWidth - 1.0f);
  valueCaption->SetPosition(x, height_percent * 0.39f);
}

void Gui2Slider::ProcessWindowingEvent(WindowingEvent* event) {
  Vector3 direction = event->GetDirection();

  float xoffset = 0;
  if (direction.coords[0] < -0.3f)
    xoffset = -pow(-direction.coords[0], 2.0f);
  if (direction.coords[0] > 0.3f)
    xoffset = pow(direction.coords[0], 2.0f);

  // Digital input reaches either extreme. Analog input should remain
  // proportional in both directions instead of making every left movement a
  // full quantized step.
  const bool fullStep = std::fabs(direction.coords[0]) >= 0.99f;

  if (xoffset != 0) {
    const float prevQuantized = quantizedValue;

    if (!customSteps.empty()) {
      auto nearestIdx = [&](float target) -> size_t {
        size_t best = 0;
        float bestDist = std::fabs(customSteps[0] - target);
        for (size_t k = 1; k < customSteps.size(); ++k) {
          const float d = std::fabs(customSteps[k] - target);
          if (d < bestDist) {
            bestDist = d;
            best = k;
          }
        }
        return best;
      };
      if (!fullStep) {
        value = clamp(value + xoffset * 0.01f, customSteps.front(), customSteps.back());
        quantizedValue = customSteps[nearestIdx(value)];
      } else {
        const size_t cur = nearestIdx(quantizedValue);
        const int dir = (xoffset > 0) ? 1 : -1;
        const int next = std::clamp(static_cast<int>(cur) + dir, 0,
                                    static_cast<int>(customSteps.size()) - 1);
        quantizedValue = customSteps[next];
        value = quantizedValue;
      }
    } else {
      if (!fullStep) {
        value += xoffset * 0.01f;
      } else {
        value += (xoffset > 0 ? 1.0f : -1.0f) * (1.0f / (quantizationSteps - 1.0f));
      }
      value = clamp(value, 0.0f, 1.0f);

      if (fullStep) {
        // Quantize to steps
        value = round(value * (quantizationSteps - 1.0f)) / (quantizationSteps - 1.0f);
        quantizedValue = value;
      } else {
        quantizedValue = round(value * (quantizationSteps - 1.0f)) / (quantizationSteps - 1.0f);
      }
    }

    // Play sound and trigger callbacks only if value actually changed by user input
    if (std::fabs(quantizedValue - prevQuantized) > 1e-5f) {
      windowManager->PlayClickSound();
      sig_OnChange(this);
      Redraw();
    }
  } else if (event->IsActivate() && !helperValues.empty()) {
    // Reset to first helper value (factory default) when Activate is pressed
    const float defaultValue = helperValues[0].value;
    if (std::fabs(quantizedValue - defaultValue) > 1e-5f) {
      SetValue(defaultValue);
      windowManager->PlayClickSound();
      sig_OnChange(this);
    }
  } else {
    event->Ignore();
  }
}

void Gui2Slider::OnGainFocus() {
  windowManager->PlayHoverSound();
  Redraw();
}

void Gui2Slider::OnLoseFocus() {
  fadeOut_ms = 0;
  switchHelperDescription_ms = 0;
  activeDescription = -1;
  for (unsigned int i = 0; i < helperValues.size(); i++) {
    helperValues.at(i).descriptionCaption->Hide();
  }
  titleCaption->Show();
}

void Gui2Slider::SetCustomSteps(const std::vector<float>& steps) {
  customSteps.clear();
  for (float s : steps) {
    customSteps.push_back(clamp(s, 0.0f, 1.0f));
  }
  std::sort(customSteps.begin(), customSteps.end());
  if (!customSteps.empty()) {
    SetValue(value);
  }
}

void Gui2Slider::SetValue(float newValue) {
  value = clamp(newValue, 0.0f, 1.0f);
  if (!customSteps.empty()) {
    float bestVal = customSteps[0];
    float bestDist = std::fabs(customSteps[0] - value);
    for (size_t k = 1; k < customSteps.size(); ++k) {
      const float d = std::fabs(customSteps[k] - value);
      if (d < bestDist) {
        bestDist = d;
        bestVal = customSteps[k];
      }
    }
    value = bestVal;
    quantizedValue = bestVal;
  } else {
    quantizedValue = round(value * (quantizationSteps - 1.0f)) / (quantizationSteps - 1.0f);
  }
  Redraw();
}

void Gui2Slider::SetValueFromPointer(float normalized) {
  const float prevQuantized = quantizedValue;
  SetValue(normalized);
  if (std::fabs(quantizedValue - prevQuantized) > 0.0001f) {
    if (windowManager) {
      windowManager->PlayClickSound();
    }
    sig_OnChange(this);
  }
}

int Gui2Slider::AddHelperValue(const Vector3& color, const std::string& description,
                               float initialValue) {
  Gui2Slider_HelperValue helper;
  helper.index = helperValues.empty() ? 1 : helperValues.at(helperValues.size() - 1).index + 1;
  helper.color = color;
  helper.descriptionCaption = new Gui2Caption(
      windowManager, "gui2sliderhelper_" + int_to_str(helper.index) + "_description_caption", 1.0,
      height_percent * 0.03f, width_percent - 2.0f, height_percent * 0.34f, description);
  helper.descriptionCaption->SetColor(helper.color);
  helper.descriptionCaption->SetTransparency(0.3f);
  this->AddView(helper.descriptionCaption);
  helper.descriptionCaption->Hide();
  helper.value = clamp(initialValue, 0.0f, 1.0f);
  helperValues.push_back(helper);
  return helper.index;
  // Redraw();
}

void Gui2Slider::SetHelperValue(int index, float value) {
  for (unsigned int i = 0; i < helperValues.size(); i++) {
    if (helperValues.at(i).index == index) {
      helperValues.at(i).value = clamp(value, 0.0f, 1.0f);
    }
  }
}

void Gui2Slider::DeleteHelperValue(int index) {
  auto iter = helperValues.begin();
  while (iter != helperValues.end()) {
    if ((*iter).index == index) {
      (*iter).descriptionCaption->Exit();
      delete (*iter).descriptionCaption;
      iter = helperValues.erase(iter);
      break;
    }
    iter++;
  }
}

}  // namespace blunted
