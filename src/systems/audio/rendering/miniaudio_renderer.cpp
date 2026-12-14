#ifdef WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#include <miniaudio.h>

#include "miniaudio_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#ifdef __EMSCRIPTEN__
#include <emscripten/threading.h>
#endif

#include "../resources/audio_soundbuffer.hpp"
#include "base/log.hpp"
#include "types/command.hpp"

namespace blunted {

struct MiniaudioRenderer::SoundEntry {
  std::vector<uint8_t> pcmCopy;
  ma_audio_buffer audioBuffer{};
  ma_sound sound{};
  bool bufferInit = false;
  bool soundInit = false;

  ~SoundEntry() {
    if (soundInit) {
      ma_sound_stop(&sound);
      ma_sound_uninit(&sound);
      soundInit = false;
    }
    if (bufferInit) {
      ma_audio_buffer_uninit(&audioBuffer);
      bufferInit = false;
    }
  }
};

MiniaudioRenderer::MiniaudioRenderer() : engine(std::make_unique<ma_engine>()) {}

MiniaudioRenderer::~MiniaudioRenderer() {
  Exit();
}

#ifdef __EMSCRIPTEN__
static void InitMaEngineOnMain(ma_engine_config* cfg, ma_engine* eng, ma_result* outRc) {
  *outRc = ma_engine_init(cfg, eng);
}
static void UninitMaEngineOnMain(ma_engine* eng) {
  ma_engine_uninit(eng);
}
#endif

bool MiniaudioRenderer::CreateContext() {
  if (engineInitialized) {
    return true;
  }
  ma_engine_config cfg = ma_engine_config_init();
  cfg.listenerCount = 1;
#ifdef __EMSCRIPTEN__
  ma_result rc = MA_ERROR;
  emscripten_sync_run_in_main_runtime_thread(EM_FUNC_SIG_VIII, &InitMaEngineOnMain, &cfg,
                                             engine.get(), &rc);
#else
  const ma_result rc = ma_engine_init(&cfg, engine.get());
#endif
  if (rc != MA_SUCCESS) {
    Log(e_Warning, "MiniaudioRenderer", "CreateContext",
        "ma_engine_init failed with code " + int_to_str(static_cast<int>(rc)));
    return false;
  }
  engineInitialized = true;
  SetListenerParameters(Vector3(0), Vector3(0), Quaternion(QUATERNION_IDENTITY));
  return true;
}

void MiniaudioRenderer::Exit() {
  soundMap.clear();
  if (engineInitialized && engine) {
#ifdef __EMSCRIPTEN__
    emscripten_sync_run_in_main_runtime_thread(EM_FUNC_SIG_VI, &UninitMaEngineOnMain, engine.get());
#else
    ma_engine_uninit(engine.get());
#endif
    engineInitialized = false;
  }
}

int MiniaudioRenderer::CreateAudioSoundBuffer(const WavData* wavData) {
  if (!engineInitialized || !wavData || !wavData->data || wavData->size == 0 ||
      wavData->channels <= 0 || wavData->frequency <= 0) {
    return -1;
  }

  ma_format fmt = ma_format_unknown;
  if (wavData->bits == 8) {
    fmt = ma_format_u8;
  } else if (wavData->bits == 16) {
    fmt = ma_format_s16;
  } else {
    Log(e_FatalError, "MiniaudioRenderer", "CreateAudioSoundBuffer", "Incompatible PCM bit depth");
    return -1;
  }

  const ma_uint32 bytesPerFrame =
      static_cast<ma_uint32>(wavData->channels) * static_cast<ma_uint32>(wavData->bits / 8);
  if (bytesPerFrame == 0) {
    return -1;
  }
  const ma_uint64 frameCount = static_cast<ma_uint64>(wavData->size) / bytesPerFrame;

  auto entry = std::make_unique<SoundEntry>();
  entry->pcmCopy.resize(wavData->size);
  std::memcpy(entry->pcmCopy.data(), wavData->data, wavData->size);

  ma_audio_buffer_config bufCfg = ma_audio_buffer_config_init(
      fmt, static_cast<ma_uint32>(wavData->channels), frameCount, entry->pcmCopy.data(), nullptr);
  bufCfg.sampleRate = static_cast<ma_uint32>(wavData->frequency);

  if (ma_audio_buffer_init(&bufCfg, &entry->audioBuffer) != MA_SUCCESS) {
    return -1;
  }
  entry->bufferInit = true;

  if (ma_sound_init_from_data_source(engine.get(), &entry->audioBuffer, 0, nullptr, &entry->sound) !=
      MA_SUCCESS) {
    return -1;
  }
  entry->soundInit = true;

  ma_sound_set_volume(&entry->sound, 0.1f);
  ma_sound_set_pitch(&entry->sound, 1.0f);
  ma_sound_set_looping(&entry->sound, MA_FALSE);
  ma_sound_set_position(&entry->sound, 0.0f, 0.0f, 0.0f);

  const int id = nextBufferId++;
  soundMap.emplace(id, std::move(entry));
  return id;
}

void MiniaudioRenderer::DeleteAudioSoundBuffer(int audioSoundBufferID) {
  auto iter = soundMap.find(audioSoundBufferID);
  if (iter == soundMap.end()) {
    Log(e_Warning, "MiniaudioRenderer", "DeleteAudioSoundBuffer", "Sound not found for buffer");
    return;
  }
  soundMap.erase(iter);
}

void MiniaudioRenderer::PlayAudioSoundBuffer(int audioSoundBufferID) {
  auto iter = soundMap.find(audioSoundBufferID);
  if (iter != soundMap.end() && iter->second->soundInit) {
    ma_sound_seek_to_pcm_frame(&iter->second->sound, 0);
    ma_sound_start(&iter->second->sound);
  }
}

void MiniaudioRenderer::StopAudioSoundBuffer(int audioSoundBufferID) {
  auto iter = soundMap.find(audioSoundBufferID);
  if (iter != soundMap.end() && iter->second->soundInit) {
    ma_sound_set_looping(&iter->second->sound, MA_FALSE);
    ma_sound_set_volume(&iter->second->sound, 0.0f);
    ma_sound_stop(&iter->second->sound);
  }
}

void MiniaudioRenderer::SetListenerParameters(const Vector3& position, const Vector3& velocity,
                                              const Quaternion& orientation) {
  if (!engineInitialized) {
    return;
  }
  const Vector3 at = orientation * Vector3(0, 0, -1);
  const Vector3 up = orientation * Vector3(0, 1, 0);
  ma_engine_listener_set_position(engine.get(), 0, position.coords[0], position.coords[1],
                                  position.coords[2]);
  ma_engine_listener_set_velocity(engine.get(), 0, velocity.coords[0], velocity.coords[1],
                                  velocity.coords[2]);
  ma_engine_listener_set_direction(engine.get(), 0, at.coords[0], at.coords[1], at.coords[2]);
  ma_engine_listener_set_world_up(engine.get(), 0, up.coords[0], up.coords[1], up.coords[2]);
}

void MiniaudioRenderer::SetSourceParameter(int audioSoundBufferID,
                                           e_AudioRenderer_SourceParameter parameter, float value) {
  auto iter = soundMap.find(audioSoundBufferID);
  if (iter == soundMap.end() || !iter->second->soundInit) {
    return;
  }
  ma_sound* snd = &iter->second->sound;
  switch (parameter) {
    case e_AudioRenderer_SourceParameter_Loop:
      ma_sound_set_looping(snd, std::lround(value) != 0 ? MA_TRUE : MA_FALSE);
      break;
    case e_AudioRenderer_SourceParameter_Gain:
      ma_sound_set_volume(snd, std::max(0.0f, value));
      break;
    case e_AudioRenderer_SourceParameter_Pitch:
      ma_sound_set_pitch(snd, std::max(0.05f, value));
      break;
    default:
      break;
  }
}

void MiniaudioRenderer::SetSourcePosition(int audioSoundBufferID, const Vector3& position) {
  auto iter = soundMap.find(audioSoundBufferID);
  if (iter != soundMap.end() && iter->second->soundInit) {
    ma_sound_set_position(&iter->second->sound, position.coords[0], position.coords[1],
                          position.coords[2]);
  }
}

void MiniaudioRenderer::operator()() {
  Log(e_Notice, "MiniaudioRenderer", "operator()()", "Starting MiniaudioRenderer thread");

  bool quit = false;
  while (!quit) {
    boost::intrusive_ptr<Command> message = messageQueue.WaitForMessage();
    if (!message->Handle(this)) {
      quit = true;
    }
    message.reset();
  }

  Exit();

  Log(e_Notice, "MiniaudioRenderer", "operator()()", "Shutting down MiniaudioRenderer thread");

  if (messageQueue.GetPending() > 0) {
    Log(e_Error, "MiniaudioRenderer", "operator()()",
        int_to_str(messageQueue.GetPending()) + " messages left on quit!");
  }
}

}  // namespace blunted
