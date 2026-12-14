#ifndef _HPP_AUDIO_MINIAUDIO
#define _HPP_AUDIO_MINIAUDIO

#include <map>
#include <memory>

#include "interface_audiorenderer.hpp"

struct ma_engine;

namespace blunted {

class MiniaudioRenderer : public AudioRenderer {
public:
  MiniaudioRenderer();
  virtual ~MiniaudioRenderer();

  virtual bool CreateContext();
  virtual void Exit();

  virtual int CreateAudioSoundBuffer(const WavData* wavData);
  virtual void DeleteAudioSoundBuffer(int audioSoundBufferID);
  virtual void PlayAudioSoundBuffer(int audioSoundBufferID);
  virtual void StopAudioSoundBuffer(int audioSoundBufferID);

  virtual void SetListenerParameters(const Vector3& position, const Vector3& velocity,
                                     const Quaternion& orientation);

  virtual void SetSourceParameter(int audioSoundBufferID, e_AudioRenderer_SourceParameter parameter,
                                  float value);
  virtual void SetSourcePosition(int audioSoundBufferID, const Vector3& position);

  void operator()();

protected:
  struct SoundEntry;
  std::unique_ptr<ma_engine> engine;
  bool engineInitialized = false;
  int nextBufferId = 1;
  std::map<int, std::unique_ptr<SoundEntry>> soundMap;
};

}  // namespace blunted

#endif
