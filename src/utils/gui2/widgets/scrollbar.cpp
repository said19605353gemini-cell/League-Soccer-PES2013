#include "scrollbar.hpp"

#include <algorithm>

#include "../windowmanager.hpp"

namespace blunted {

Gui2Scrollbar::Gui2Scrollbar(Gui2WindowManager* windowManager, const std::string& name,
                             float x_percent, float y_percent, float width_percent,
                             float height_percent)
    : Gui2View(windowManager, name, x_percent, y_percent, width_percent, height_percent) {
  mode = e_Gui2ScrollbarMode_Vertical;

  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  image = windowManager->CreateImage2D(name, w, h, true);

  Redraw();
}

Gui2Scrollbar::~Gui2Scrollbar() {}

void Gui2Scrollbar::GetImages(std::vector<boost::intrusive_ptr<Image2D>>& target) {
  target.push_back(image);
  Gui2View::GetImages(target);
}

void Gui2Scrollbar::Process() {
  Gui2View::Process();
}

void Gui2Scrollbar::Redraw() {
  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);

  Vector3 darkColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark1);
  Vector3 borderColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark2);
  Vector3 accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);

  // PES 2013 recessed track
  image->DrawRectangle(0, 0, w, h, darkColor, 235);
  image->DrawRectangle(0, 0, w, 1, borderColor, 200);
  image->DrawRectangle(0, std::max(0, h - 1), w, 1, borderColor, 200);

  // Cyan metallic thumb bar
  if (mode == e_Gui2ScrollbarMode_Vertical) {
    int barSize = std::max(4, int(size_percent * 0.01f * h));
    int barStart = int(progress_percent * 0.01f * h - barSize * progress_percent * 0.01f);
    barStart = std::clamp(barStart, 0, std::max(0, h - barSize));
    image->DrawRectangle(1, barStart, std::max(1, w - 2), barSize, accentColor, 255);
  } else {
    int barSize = std::max(4, int(size_percent * 0.01f * w));
    int barStart = int(progress_percent * 0.01f * w - barSize * progress_percent * 0.01f);
    barStart = std::clamp(barStart, 0, std::max(0, w - barSize));
    image->DrawRectangle(barStart, 1, barSize, std::max(1, h - 2), accentColor, 255);
  }

  image->OnChange();
}

}  // namespace blunted
