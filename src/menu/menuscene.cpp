#include "menuscene.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <miniaudio.h>

#include "../main.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "scene/objectfactory.hpp"

namespace {

unsigned long ReadWavDurationMs(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open())
    return 24000;
  char header[12];
  if (!in.read(header, 12))
    return 24000;
  uint32_t byteRate = 0;
  uint32_t dataSize = 0;
  while (in.good()) {
    char chunkId[4];
    uint32_t chunkSize = 0;
    if (!in.read(chunkId, 4) || !in.read(reinterpret_cast<char*>(&chunkSize), 4))
      break;
    if (std::string(chunkId, 4) == "fmt " && chunkSize >= 16) {
      std::vector<char> fmt(chunkSize);
      if (!in.read(fmt.data(), chunkSize))
        break;
      byteRate = static_cast<uint8_t>(fmt[8]) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(fmt[9])) << 8) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(fmt[10])) << 16) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(fmt[11])) << 24);
    } else if (std::string(chunkId, 4) == "data") {
      dataSize = chunkSize;
      break;
    } else {
      in.seekg(chunkSize, std::ios::cur);
    }
    if (chunkSize & 1)
      in.seekg(1, std::ios::cur);
  }
  if (byteRate == 0 || dataSize == 0)
    return 24000;
  return static_cast<unsigned long>((static_cast<uint64_t>(dataSize) * 1000ULL) / byteRate);
}

unsigned long ReadAudioDurationMs(const std::string& path) {
  ma_decoder_config cfg = ma_decoder_config_init(ma_format_s16, 0, 0);
  ma_decoder dec{};
  if (ma_decoder_init_file(path.c_str(), &cfg, &dec) == MA_SUCCESS) {
    ma_uint64 frames = 0;
    const ma_uint32 rate = dec.outputSampleRate;
    const ma_result lr = ma_decoder_get_length_in_pcm_frames(&dec, &frames);
    ma_decoder_uninit(&dec);
    if (lr == MA_SUCCESS && frames > 0 && rate > 0) {
      return std::max(3000UL, static_cast<unsigned long>((frames * 1000ULL) / rate));
    }
  }
  return ReadWavDurationMs(path);
}

std::string PrettyTrackTitle(const std::filesystem::path& p) {
  std::string stem = p.stem().string();
  std::replace(stem.begin(), stem.end(), '_', ' ');
  std::replace(stem.begin(), stem.end(), '-', ' ');
  return stem.empty() ? "Stadium Mix" : stem;
}

}  // namespace

MenuScene::MenuScene() {
  Log(e_Notice, "MenuScene", "MenuScene", "Starting MenuScene");

  seamless = false;

  containerNode = boost::intrusive_ptr<Node>(new Node("menuSceneNode"));
  GetScene3D()->AddNode(containerNode);

  currentPosition = Vector3(0.0f, 0.0f, 1.0f);
  currentOrientation = Quaternion(QUATERNION_IDENTITY);
  SetTargetLocation(currentPosition, currentOrientation);

  // Sounds
  try {
    boost::intrusive_ptr<Resource<SoundBuffer>> clickRes =
        ResourceManagerPool::GetInstance()
            .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
            ->Fetch("media/sounds/click.wav", true, true);
    clickSound = boost::static_pointer_cast<Sound>(
        ObjectFactory::GetInstance().CreateObject("menuclick", e_ObjectType_Sound));
    GetScene3D()->CreateSystemObjects(clickSound);
    clickSound->SetSoundBuffer(clickRes);
    clickSound->SetRadius(5000.0f);
    clickSound->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
    clickSound->SetGain(0.75f * GetConfiguration()->GetReal("audio_volume", 0.5f));
    clickSound->SetLoop(false);
    GetScene3D()->AddObject(clickSound);

    boost::intrusive_ptr<Resource<SoundBuffer>> hoverRes =
        ResourceManagerPool::GetInstance()
            .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
            ->Fetch("media/sounds/hover.wav", true, true);
    hoverSound = boost::static_pointer_cast<Sound>(
        ObjectFactory::GetInstance().CreateObject("menuhover", e_ObjectType_Sound));
    GetScene3D()->CreateSystemObjects(hoverSound);
    hoverSound->SetSoundBuffer(hoverRes);
    hoverSound->SetRadius(5000.0f);
    hoverSound->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
    hoverSound->SetGain(0.55f * GetConfiguration()->GetReal("audio_volume", 0.5f));
    hoverSound->SetLoop(false);
    GetScene3D()->AddObject(hoverSound);

#ifndef GF_ANDROID_LITE
    // Scan media/sounds/menu/ for custom or packaged .mp3/.wav tracks in order
    const std::filesystem::path customMenuDir("media/sounds/menu");
    if (std::filesystem::exists(customMenuDir) && std::filesystem::is_directory(customMenuDir)) {
      std::vector<std::filesystem::path> found;
      for (const auto& entry : std::filesystem::directory_iterator(customMenuDir)) {
        if (!entry.is_regular_file())
          continue;
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac") {
          found.push_back(entry.path());
        }
      }
      std::sort(found.begin(), found.end());
      for (const auto& p : found) {
        MenuTrackEntry e;
        e.path = p.generic_string();
        e.title = PrettyTrackTitle(p);
        e.duration_ms = ReadAudioDurationMs(e.path);
        playlist.push_back(e);
      }
    }

    const MenuTrackEntry candidates[] = {
        {"media/sounds/menu_track_1.mp3", "Rio Stadium Groove", 0},
        {"media/sounds/menu_track_1.wav", "Rio Stadium Groove", 0},
        {"media/sounds/menu_track_2.mp3", "Champions Lights", 0},
        {"media/sounds/menu_track_2.wav", "Champions Lights", 0},
        {"media/sounds/menu_track_3.mp3", "Arena Anthem", 0},
        {"media/sounds/menu_track_3.wav", "Arena Anthem", 0},
        {"media/sounds/menu_track_4.mp3", "Istanbul Derby Pulse", 0},
        {"media/sounds/menu_track_4.wav", "Istanbul Derby Pulse", 0},
    };
    for (int base = 0; base < 8; base += 2) {
      for (int off = 0; off < 2; ++off) {
        const auto& cand = candidates[base + off];
        if (std::filesystem::exists(cand.path)) {
          MenuTrackEntry e = cand;
          e.duration_ms = ReadAudioDurationMs(e.path);
          playlist.push_back(e);
          break;
        }
      }
    }
    if (playlist.empty()) {
      for (const char* fallback : {"media/sounds/menu_bgm.mp3", "media/sounds/menu_bgm.wav"}) {
        if (std::filesystem::exists(fallback)) {
          MenuTrackEntry e{fallback, "PES 2013 Menu Mix", 0};
          e.duration_ms = ReadAudioDurationMs(e.path);
          playlist.push_back(e);
          break;
        }
      }
    }
#endif
  } catch (const std::exception&) {
    Log(e_Error, "MenuScene", "MenuScene", "Failed to load menu sounds");
  }

  // camera

  Log(e_Notice, "MenuScene", "MenuScene", "Creating camera object");

  camera = boost::static_pointer_cast<Camera>(
      ObjectFactory::GetInstance().CreateObject("camera_MenuScene", e_ObjectType_Camera));
  GetScene3D()->CreateSystemObjects(camera);
  camera->Init();
  camera->SetFOV(90);

  camera->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
  camera->SetCapping(0.5f, 2.0f);
  Quaternion orientation(QUATERNION_IDENTITY);
  camera->SetRotation(orientation);
  containerNode->AddObject(camera);

  audioReceiver = boost::static_pointer_cast<AudioReceiver>(
      ObjectFactory::GetInstance().CreateObject("menu_audioreceiver", e_ObjectType_AudioReceiver));
  GetScene3D()->CreateSystemObjects(audioReceiver);
  audioReceiver->Init();
  audioReceiver->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
  containerNode->AddObject(audioReceiver);

  // light

  Log(e_Notice, "MenuScene", "MenuScene", "Creating light object");

  float mainLightBrightness = 0.0f;
  float hoverLightBrightness = 2.0f;

  for (int i = 0; i < 3; i++) {
    hoverLights[i] = boost::static_pointer_cast<Light>(ObjectFactory::GetInstance().CreateObject(
        "light_MenuScene_hover" + int_to_str(i), e_ObjectType_Light));
    GetScene3D()->CreateSystemObjects(hoverLights[i]);
    hoverLights[i]->SetShadow(false);
    hoverLights[i]->SetType(e_LightType_Point);
    hoverLights[i]->SetRadius(2.0f);
    containerNode->AddObject(hoverLights[i]);
  }

  hoverLights[0]->SetColor(Vector3(1.0f, 0.3f, 0.3f) * hoverLightBrightness);
  hoverLights[1]->SetColor(Vector3(0.3f, 1.0f, 0.3f) * hoverLightBrightness);
  hoverLights[2]->SetColor(Vector3(0.3f, 0.3f, 1.0f) * hoverLightBrightness);

  // geometry

  Log(e_Notice, "MenuScene", "MenuScene", "Creating geometry");

  boost::intrusive_ptr<Resource<GeometryData>> geometryData =
      ResourceManagerPool::GetInstance()
          .GetManager<GeometryData>(e_ResourceType_GeometryData)
          ->Fetch("media/objects/menu/background01.glb", true);
  geom = boost::static_pointer_cast<Geometry>(
      ObjectFactory::GetInstance().CreateObject("geometry_menuscene", e_ObjectType_Geometry));
  GetScene3D()->CreateSystemObjects(geom);
  geom->SetGeometryData(geometryData);
  geom->SetPosition(Vector3(0.0f, 0.0f, 0.0f));
  containerNode->AddObject(geom);

  // for usage in destructor
  scene3D = GetScene3D();
  if (!playlist.empty()) {
    StartTrack(0);
  }
}

MenuScene::~MenuScene() {
  if (menuMusic) {
    menuMusic->SetLoop(false);
    menuMusic->SetGain(0.0f);
    scene3D->DeleteObject(menuMusic);
    menuMusic.reset();
  }
  if (clickSound) {
    scene3D->DeleteObject(clickSound);
    clickSound.reset();
  }
  if (hoverSound) {
    scene3D->DeleteObject(hoverSound);
    hoverSound.reset();
  }
  audioReceiver.reset();
  scene3D->DeleteNode(containerNode);
}

void MenuScene::StartTrack(int index) {
  if (playlist.empty() || !scene3D)
    return;
  currentTrackIndex = ((index % static_cast<int>(playlist.size())) + static_cast<int>(playlist.size())) %
                      static_cast<int>(playlist.size());
  if (menuMusic) {
    menuMusic->SetLoop(false);
    menuMusic->SetGain(0.0f);
    scene3D->DeleteObject(menuMusic);
    menuMusic.reset();
  }
  const auto& entry = playlist[currentTrackIndex];
  if (!std::filesystem::exists(entry.path))
    return;
  try {
    boost::intrusive_ptr<Resource<SoundBuffer>> bgmRes =
        ResourceManagerPool::GetInstance()
            .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
            ->Fetch(entry.path, true, true);
    menuMusic = boost::static_pointer_cast<Sound>(
        ObjectFactory::GetInstance().CreateObject("menubgm_" + int_to_str(currentTrackIndex),
                                                  e_ObjectType_Sound));
    scene3D->CreateSystemObjects(menuMusic);
    menuMusic->SetSoundBuffer(bgmRes);
    menuMusic->SetRadius(5000.0f);
    menuMusic->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
    menuMusic->SetLoop(playlist.size() <= 1);
    menuMusic->SetGain(menuMusicGain);
    menuMusic->Poke(e_SystemType_Audio);
    scene3D->AddObject(menuMusic);
    trackStarted_ms = EnvironmentManager::GetInstance().GetTime_ms();
  } catch (const std::exception&) {
    Log(e_Error, "MenuScene", "StartTrack", "Failed to load track: " + entry.path);
  }
}

void MenuScene::NextTrack() {
  if (playlist.size() <= 1)
    return;
  StartTrack(currentTrackIndex + 1);
}

std::string MenuScene::GetCurrentTrackTitle() const {
  if (playlist.empty() || currentTrackIndex < 0 ||
      currentTrackIndex >= static_cast<int>(playlist.size()))
    return "Stadium Mix";
  return playlist[currentTrackIndex].title;
}

unsigned long MenuScene::GetTrackElapsedMs() const {
  const unsigned long now = EnvironmentManager::GetInstance().GetTime_ms();
  return (now >= trackStarted_ms) ? (now - trackStarted_ms) : 0;
}

void MenuScene::PlayClickSound() {
  if (clickSound) {
    clickSound->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
    clickSound->SetGain(0.75f *
                        clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f));
    clickSound->SetPitch(1.0f);
    clickSound->Poke(e_SystemType_Audio);
  }
}

void MenuScene::PlayHoverSound() {
  if (hoverSound) {
    hoverSound->SetPosition(Vector3(0.0f, 0.0f, 1.0f));
    hoverSound->SetGain(0.55f *
                        clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f));
    hoverSound->SetPitch(1.0f);
    hoverSound->Poke(e_SystemType_Audio);
  }
}

void MenuScene::Get() {}

void MenuScene::Process() {
  unsigned long time_ms = EnvironmentManager::GetInstance().GetTime_ms();

  if (menuMusic) {
    const bool enabled = GetConfiguration()->GetBool("audio_menu_music", true);
    const float masterVol = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
    const float targetGain = enabled ? (0.42f * masterVol) : 0.0f;
    menuMusicGain += (targetGain - menuMusicGain) * 0.05f;
    if (fabs(menuMusic->GetGain() - menuMusicGain) >= 0.002f) {
      menuMusic->SetGain(menuMusicGain);
    }
    if (playlist.size() > 1 && currentTrackIndex < static_cast<int>(playlist.size())) {
      const unsigned long dur = playlist[currentTrackIndex].duration_ms;
      if (time_ms >= trackStarted_ms + dur + 250) {
        StartTrack(currentTrackIndex + 1);
      }
    }
  }

  if (targetLocation.timeStamp_ms >= time_ms) {
    float bias = (time_ms - sourceLocation.timeStamp_ms) /
                 (float)(targetLocation.timeStamp_ms - sourceLocation.timeStamp_ms);
    bias = pow(bias, 0.8f);
    bias = curve(bias, 1.0f);

    currentPosition = sourceLocation.position * (1.0f - bias) + targetLocation.position * bias;
    currentOrientation = sourceLocation.orientation.GetLerped(bias, targetLocation.orientation);
  }

  // make sure we stay in the 'main quad'
  if (seamless) {
    Vector3 offset;
    if (currentPosition.coords[0] > 5.0f) {
      offset.coords[0] = -10.0f;
    } else if (currentPosition.coords[0] < -5.0f) {
      offset.coords[0] = 10.0f;
    }
    if (currentPosition.coords[1] > 5.0f) {
      offset.coords[1] = -10.0f;
    } else if (currentPosition.coords[1] < -5.0f) {
      offset.coords[1] = 10.0f;
    }
    currentPosition += offset;
    sourceLocation.position += offset;
    targetLocation.position += offset;
  }

  // move around a little
  float randomPositionIntensity = 0.3f;
  Vector3 randomPositionNoise;
  randomPositionNoise.coords[0] = sin(time_ms / 7420.0f) * 0.5f + cos(time_ms / 3150.0f) * 0.3f;
  randomPositionNoise.coords[1] = cos(time_ms / 8250.0f) * 0.5f + sin(time_ms / 2420.0f) * 0.3f;

  camera->SetPosition(currentPosition + randomPositionNoise * randomPositionIntensity);
  camera->SetRotation(currentOrientation);

  hoverLightPosition = currentPosition.Get2D() + Vector3(0.0f, 0.0f, 0.5f);
  for (int i = 0; i < 3; i++) {
    float separationFactor = 0.7f;
    Vector3 lightOffset = Vector3(0.0f, -1.0f, 0.0f) * separationFactor;
    float timeOffset = sin(time_ms / 4000.0f) * 5.0f;
    lightOffset.Rotate2D(2.0f * pi * (i / 3.0f) + timeOffset);
    hoverLights[i]->SetPosition(hoverLightPosition + lightOffset);
  }
}

void MenuScene::Put() {}

void MenuScene::RandomizeTargetLocation() {
  Vector3 dir = Vector3(0.0f, -1.0f, 0.0f).GetRotated2D(random(-1.0f * pi, 1.0f * pi));
  dir *= 0.5f;

  Vector3 targetPos;
  if (seamless) {
    targetPos = currentPosition + dir;
  } else {
    // always aim for the middle, don't stray
    Vector3 targetPos1 = currentPosition + dir;
    Vector3 targetPos2 = currentPosition - dir;
    targetPos = targetPos1;
    if (targetPos1.GetLength() > targetPos2.GetLength())
      targetPos = targetPos2;
  }

  radian angle = random(-0.1f * pi, 0.1f * pi);

  SetTargetLocation(targetPos, angle);
}

void MenuScene::SetTargetLocation(const Vector3& position, radian angle) {
  Quaternion orientation;
  orientation.SetAngleAxis(
      angle, Vector3(random(-0.2f, 0.2f), random(-0.2f, 0.2f), -1.0f).GetNormalized());
  SetTargetLocation(position, orientation);
}

void MenuScene::SetTargetLocation(const Vector3& position, const Quaternion& orientation) {
  sourceLocation.timeStamp_ms = EnvironmentManager::GetInstance().GetTime_ms();
  sourceLocation.position = currentPosition;
  sourceLocation.orientation = currentOrientation;

  targetLocation.timeStamp_ms = sourceLocation.timeStamp_ms + 1000;
  targetLocation.position = position;
  targetLocation.orientation = orientation;
}
