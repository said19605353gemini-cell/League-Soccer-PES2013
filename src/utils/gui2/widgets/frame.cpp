#include "frame.hpp"

#include <algorithm>

#include "../windowmanager.hpp"

namespace blunted {

Gui2Frame::Gui2Frame(Gui2WindowManager* windowManager, const std::string& name, float x_percent,
                     float y_percent, float width_percent, float height_percent, bool background)
    : Gui2View(windowManager, name, x_percent, y_percent, width_percent, height_percent) {
  if (background) {
    this->background =
        new Gui2Image(windowManager, name + "_frame", 0, 0, width_percent, height_percent);
    this->AddView(this->background);
    DrawBackground();
    this->background->Show();
  }
}

Gui2Frame::~Gui2Frame() {}

void Gui2Frame::DrawBackground() {
  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);

  // PES 2013 glossy dark-navy gradient panel with electric cyan top bar
  Vector3 accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  Vector3 borderColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark2);
  Vector3 topColor(18, 32, 58);
  Vector3 bottomColor(8, 14, 26);

  if (h > 0 && w > 0) {
    for (int row = 0; row < h; row++) {
      float t = (h > 1) ? static_cast<float>(row) / static_cast<float>(h - 1) : 0.0f;
      Vector3 rowColor = topColor * (1.0f - t) + bottomColor * t;
      background->GetImage2D()->DrawRectangle(0, row, w, 1, rowColor, 228);
    }
    background->GetImage2D()->DrawRectangle(0, 0, w, std::min(3, h), accentColor, 255);
    background->GetImage2D()->DrawRectangle(0, h - 1, w, 1, borderColor, 220);
    background->GetImage2D()->DrawRectangle(0, 0, 1, h, borderColor, 220);
    background->GetImage2D()->DrawRectangle(w - 1, 0, 1, h, borderColor, 220);
  }
  background->GetImage2D()->OnChange();
}

void Gui2Frame::SetSize(float new_width_percent, float new_height_percent) {
  Gui2View::SetSize(new_width_percent, new_height_percent);
  if (background) {
    background->SetSize(new_width_percent, new_height_percent);
    DrawBackground();
  }
}

}  // namespace blunted
