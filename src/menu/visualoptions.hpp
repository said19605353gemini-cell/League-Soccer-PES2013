#ifndef _HPP_MENU_INGAME_VISUALOPTIONS
#define _HPP_MENU_INGAME_VISUALOPTIONS

#include "pes13_ui.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/button.hpp"
#include "utils/gui2/widgets/grid.hpp"
#include "utils/gui2/widgets/pulldown.hpp"
#include "utils/gui2/widgets/root.hpp"
#include "utils/gui2/widgets/slider.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class VisualOptionsPage : public Gui2Page {
public:
  VisualOptionsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~VisualOptionsPage();
  virtual void Process() override;

protected:
  void OnRandomizeSun();
  void OnCycleTimeOfDay();
  void OnCycleWeather();
  void OnChangeKit(Gui2Pulldown* pulldown);
  void RefreshEnvironmentButtons();

  Gui2Pulldown* kitSelectionPulldown[2];
  Gui2Button* timeOfDayButton = nullptr;
  Gui2Button* weatherButton = nullptr;
  pes13::ButtonMouseState buttonMouse;
};

#endif
