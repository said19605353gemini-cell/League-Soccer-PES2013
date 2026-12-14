#ifndef _HPP_MENUSCENE
#define _HPP_MENUSCENE

#include <string>
#include <vector>

#include "managers/environmentmanager.hpp"
#include "scene/objects/audioreceiver.hpp"
#include "scene/objects/camera.hpp"
#include "scene/objects/geometry.hpp"
#include "scene/objects/light.hpp"
#include "scene/objects/sound.hpp"
#include "scene/scene3d/node.hpp"

using namespace blunted;

struct MenuSceneLocation {
  MenuSceneLocation() {
    position = Vector3(0.0f, 0.0f, 1.0f);
    orientation = Quaternion(QUATERNION_IDENTITY);
    timeStamp_ms = EnvironmentManager::GetInstance().GetTime_ms();
  }
  Vector3 position;
  Quaternion orientation;
  unsigned long timeStamp_ms;
};

class MenuScene {
public:
  MenuScene();
  virtual ~MenuScene();

  void Get();
  void Process();
  void Put();

  void RandomizeTargetLocation();
  void SetTargetLocation(const Vector3& position, radian angle);
  void SetTargetLocation(const Vector3& position, const Quaternion& orientation);

  void PlayClickSound();
  void PlayHoverSound();

  void NextTrack();
  std::string GetCurrentTrackTitle() const;
  int GetCurrentTrackIndex() const { return currentTrackIndex; }
  int GetTrackCount() const { return static_cast<int>(playlist.size()); }
  unsigned long GetTrackElapsedMs() const;

protected:
  struct MenuTrackEntry {
    std::string path;
    std::string title;
    unsigned long duration_ms = 24000;
  };

  void StartTrack(int index);

  boost::intrusive_ptr<Node> containerNode;
  boost::intrusive_ptr<Camera> camera;
  boost::intrusive_ptr<Light> mainLight;
  boost::intrusive_ptr<Geometry> geom;

  boost::intrusive_ptr<AudioReceiver> audioReceiver;
  boost::intrusive_ptr<Sound> clickSound;
  boost::intrusive_ptr<Sound> hoverSound;
  boost::intrusive_ptr<Sound> menuMusic;
  float menuMusicGain = 0.0f;
  std::vector<MenuTrackEntry> playlist;
  int currentTrackIndex = 0;
  unsigned long trackStarted_ms = 0;

  boost::intrusive_ptr<Light> hoverLights[3];
  Vector3 hoverLightPosition;

  std::shared_ptr<Scene3D> scene3D;

  MenuSceneLocation sourceLocation;
  MenuSceneLocation targetLocation;

  Vector3 currentPosition;
  Quaternion currentOrientation;

  bool seamless;
};

#endif
