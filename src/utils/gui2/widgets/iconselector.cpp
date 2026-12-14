#include "iconselector.hpp"

#include <algorithm>
#include <cmath>

#include "../../localization.hpp"
#include "../windowmanager.hpp"
#include "base/sdl_surface.hpp"

namespace blunted {

Gui2IconSelector::Gui2IconSelector(Gui2WindowManager* windowManager, const std::string& name,
                                   float x_percent, float y_percent, float width_percent,
                                   float height_percent, const std::string& caption)
    : Gui2View(windowManager, name, x_percent, y_percent, width_percent, height_percent),
      caption(caption) {
  isSelectable = true;
  iconHeightPercent = 10.0f;
  iconWidthPercent = windowManager->GetWidthPercentForHeight(iconHeightPercent, 1.0f);

  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  image = windowManager->CreateImage2D(name + "bg", w, h, true);

  titleCaption = new Gui2Caption(windowManager, name + "caption", 1.0f, 0.4f,
                                 std::max(1.0f, width_percent - 2.0f), 2.4f, caption);
  titleCaption->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  this->AddView(titleCaption);
  titleCaption->Show();
  selectedCaption =
      new Gui2Caption(windowManager, name + "selectedcaption", 1.0f, height_percent * 0.83f,
                      std::max(1.0f, width_percent - 2.0f), 2.4f, "empty");
  selectedCaption->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Toggled));
  this->AddView(selectedCaption);
  selectedCaption->Show();

  selectedEntry = 0;
  visibleSelectedEntry = 0.0;

  fadeOutTime_ms = 200;
  fadeOut_ms = fadeOutTime_ms;

  Redraw();
}

Gui2IconSelector::~Gui2IconSelector() {}

void Gui2IconSelector::GetImages(std::vector<boost::intrusive_ptr<Image2D>>& target) {
  target.push_back(image);
  Gui2View::GetImages(target);
}

void Gui2IconSelector::Process() {
  // printf("processing %s\n", GetName().c_str());

  float scrollSpeedFactor = 0.5f;

  bool redraw = false;

  if (fadeOut_ms <= fadeOutTime_ms) {
    fadeOut_ms += windowManager->GetTimeStep_ms();
    if (!IsFocussed()) {  // && fadeOut_ms <= fadeOutTime_ms) { // cool fadeout effect!
      redraw = true;
    }
  }

  if (visibleSelectedEntry != (float)selectedEntry)
    redraw = true;
  if (fabs(visibleSelectedEntry - (float)selectedEntry) <= 0.08f * scrollSpeedFactor) {
    visibleSelectedEntry = (float)selectedEntry;
  } else {
    if (visibleSelectedEntry > (float)selectedEntry)
      visibleSelectedEntry -= 0.08f * scrollSpeedFactor;
    else if (visibleSelectedEntry < (float)selectedEntry)
      visibleSelectedEntry += 0.08f * scrollSpeedFactor;
  }

  if (redraw)
    Redraw();

  Gui2View::Process();
}

void Gui2IconSelector::Redraw() {
  float bias = IsFocussed() ? 0.0f : std::clamp(fadeOut_ms / (float)fadeOutTime_ms, 0.0f, 1.0f);

  int x, y, w, h;
  windowManager->GetCoordinates(x_percent, y_percent, width_percent, height_percent, x, y, w, h);
  Vector3 accentColor = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  Vector3 borderColor = windowManager->GetStyle()->GetColor(e_DecorationType_Dark2);
  Vector3 goldColor = windowManager->GetStyle()->GetColor(e_DecorationType_Toggled);

  if (w > 0 && h > 0) {
    Vector3 activeTop = accentColor * 0.34f + Vector3(14, 24, 48) * 0.66f;
    Vector3 activeBottom = Vector3(8, 16, 34);
    Vector3 idleTop(16, 28, 52);
    Vector3 idleBottom(8, 14, 28);
    int alpha = 212 + int(43.0f * (1.0f - bias));

    for (int row = 0; row < h; row++) {
      float t = (h > 1) ? static_cast<float>(row) / static_cast<float>(h - 1) : 0.0f;
      Vector3 rowActive = activeTop * (1.0f - t) + activeBottom * t;
      Vector3 rowIdle = idleTop * (1.0f - t) + idleBottom * t;
      Vector3 rowColor = rowActive * (1.0f - bias) + rowIdle * bias;
      image->DrawRectangle(0, row, w, 1, rowColor, alpha);
    }

    // Dark bottom title plate behind selectedCaption
    int stripY = int(h * 0.78f);
    image->DrawRectangle(0, stripY, w, h - stripY, Vector3(6, 12, 24), 220);

    // Top accent & steel/cyan perimeter
    Vector3 topCol = IsFocussed() ? accentColor : borderColor;
    image->DrawRectangle(0, 0, w, std::min(3, h), topCol, 255);
    image->DrawRectangle(0, h - 1, w, 1, topCol, 230);
    image->DrawRectangle(0, 0, 1, h, topCol, 220);
    image->DrawRectangle(w - 1, 0, 1, h, topCol, 220);

    // Focus side chevrons/bars
    if (IsFocussed() && h > 16) {
      int barH = std::max(6, h / 5);
      int barY = (h - barH) / 2;
      image->DrawRectangle(2, barY, std::min(4, w), barH, goldColor, 255);
      image->DrawRectangle(std::max(0, w - 6), barY, std::min(4, w), barH, goldColor, 255);
    }
  }
  image->OnChange();

  // calculate sizes and positions for each entry
  for (int i = 0; i < (signed int)entries.size(); i++) {
    float position = i - visibleSelectedEntry;
    float xpos = width_percent * 0.5;
    if (position > 0.5 * -pi && position < 0.5 * pi) {
      float size = fabs(cos(position));
      xpos += sin(position) * width_percent * 0.4;
      // only resize internals, for speed (no texture recreate)
      entries.at(i).icon->SetPosition(xpos - iconWidthPercent * 0.5f,
                                      height_percent * 0.5f - iconHeightPercent * 0.5f);
      entries.at(i).icon->SetZoom(size, size);
    } else {
      entries.at(i).icon->SetPosition(100, 100);
    }
  }

  if (entries.size() != 0) {
    if (selectedCaption->GetCaption() != entries.at(selectedEntry).caption) {
      selectedCaption->SetCaption(entries.at(selectedEntry).caption);
    }
  } else
    selectedCaption->SetCaption(TR("widget_none_selected"));
}

void Gui2IconSelector::ClearEntries() {
  for (int i = 0; i < (signed int)entries.size(); i++) {
    entries.at(i).icon->Exit();
    delete entries.at(i).icon;
  }

  entries.clear();

  selectedEntry = 0;
  visibleSelectedEntry = 0.0;

  Redraw();
}

void Gui2IconSelector::AddEntry(const std::string& id, const std::string& caption,
                                const std::string& imageFile) {
  Gui2IconSelectorEntry entry;
  entry.caption = caption;
  entry.id = id;
  entry.icon = new Gui2Image(windowManager, name + "_entry_" + id, 0, 0, iconWidthPercent,
                             iconHeightPercent);
  entry.icon->LoadImage(imageFile);
  AddView(entry.icon);
  entry.icon->Show();
  entries.push_back(entry);

  Redraw();
}

bool Gui2IconSelector::SetSelectedEntryIndex(int entryIndex) {
  if (entryIndex < 0 || entryIndex >= static_cast<int>(entries.size()))
    return false;

  if (selectedEntry != entryIndex) {
    selectedEntry = entryIndex;
    visibleSelectedEntry = static_cast<float>(entryIndex);
    Redraw();
    sig_OnChange();
  }
  return true;
}

void Gui2IconSelector::ProcessWindowingEvent(WindowingEvent* event) {
  event->Ignore();

  if (visibleSelectedEntry == (float)selectedEntry) {
    Vector3 direction = event->GetDirection();
    int xoffset = 0;
    if (direction.coords[0] < -0.75)
      xoffset = -1;
    if (direction.coords[0] > 0.75)
      xoffset = 1;
    if (xoffset != 0)
      event->Accept();

    int prevSelectedEntry = selectedEntry;
    selectedEntry += xoffset;
    if (selectedEntry > (signed int)entries.size() - 1)
      selectedEntry = (signed int)entries.size() - 1;
    if (selectedEntry < 0)
      selectedEntry = 0;
    if (selectedEntry != prevSelectedEntry) {
      windowManager->PlayHoverSound();
      sig_OnChange();
    }
  }

  if (event->IsActivate()) {
    windowManager->PlayClickSound();
    sig_OnClick();
    event->Accept();
  }
}

void Gui2IconSelector::OnGainFocus() {
  windowManager->PlayHoverSound();
  Redraw();
}

void Gui2IconSelector::OnLoseFocus() {
  fadeOut_ms = 0;
}

}  // namespace blunted
