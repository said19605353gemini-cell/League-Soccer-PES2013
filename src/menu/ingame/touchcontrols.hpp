#ifndef _HPP_GUI2_VIEW_TOUCHCONTROLS
#define _HPP_GUI2_VIEW_TOUCHCONTROLS

#include "utils/gui2/view.hpp"
#include "utils/gui2/widgets/caption.hpp"
#include "utils/gui2/widgets/image.hpp"

using namespace blunted;

class Gui2TouchControls : public Gui2View {
public:
  Gui2TouchControls(Gui2WindowManager* windowManager);
  virtual ~Gui2TouchControls();

  void UpdateVisuals(bool isAcademyMode);
  void Hide() override;

private:
  void ApplyResponsiveLayout();
  void RepaintAllControls();
  void PaintJoystickBaseImage(Gui2Image* img);
  void PaintCircleImage(Gui2Image* img, unsigned char r, unsigned char g, unsigned char b,
                        unsigned char fillAlpha, unsigned char borderR, unsigned char borderG,
                        unsigned char borderB, unsigned char borderAlpha);
  void PaintPillImage(Gui2Image* img, unsigned char r, unsigned char g, unsigned char b,
                      unsigned char fillAlpha, unsigned char borderR, unsigned char borderG,
                      unsigned char borderB, unsigned char borderAlpha);

  Gui2Image* stickBaseImg = nullptr;
  Gui2Image* stickKnobImg = nullptr;
  Gui2Image* btnImgs[7] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  Gui2Caption* btnCaps[7] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  Gui2Image* pauseBg = nullptr;
  Gui2Caption* pauseCap = nullptr;
  Gui2Image* academyGkBg = nullptr;
  Gui2Caption* academyGkCap = nullptr;

  bool prevBtnState[7] = {false, false, false, false, false, false, false};
  float prevStickX = -99.0f;
  float prevStickY = -99.0f;
  float prevLayoutSignature = -1.0f;
  bool prevAcademyVisible = false;
};

#endif
