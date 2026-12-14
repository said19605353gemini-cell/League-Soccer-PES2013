#ifndef _HPP_MENU_INGAME_CAMERA
#define _HPP_MENU_INGAME_CAMERA

#include <vector>

#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class CameraPage : public Gui2Page {
public:
  CameraPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~CameraPage();

  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

  void OnClose();
  void UpdateCamera();
  void ApplyPreset(float zoom, float height, float fov, float angleFactor);

protected:
  struct RowHit {
    float x, y, w, h;
    int rowIdx = 0;
  };

  void RenderCanvas();
  void AdjustRow(int delta);
  void ActivateRow();

  Gui2Image* canvas = nullptr;
  std::vector<RowHit> rowHits;
  int selectedRow = 0;
  int hoveredRow = -1;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  bool needsRedraw = true;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};

  int cameraType = 0;    // 0..7 PES 2013 cameras
  int cameraFollow = 0;  // 0 = Ball, 1 = Player
  float camZoom = 0.5f;
  float camHeight = 0.3f;
  float camFov = 0.4f;
  float camAngle = 0.0f;
};

#endif
