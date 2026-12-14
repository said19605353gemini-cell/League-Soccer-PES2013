#include "wavloader.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#include <SDL3/SDL.h>
#include <miniaudio.h>

#include "base/log.hpp"

namespace blunted {

namespace {

bool EndsWithCaseInsensitive(const std::string& s, const char* suffix) {
  const size_t sl = s.size();
  const size_t sufl = std::strlen(suffix);
  if (sl < sufl)
    return false;
  for (size_t i = 0; i < sufl; ++i) {
    if (std::tolower(static_cast<unsigned char>(s[sl - sufl + i])) !=
        std::tolower(static_cast<unsigned char>(suffix[i]))) {
      return false;
    }
  }
  return true;
}

bool DecodeWithMiniaudio(const std::string& filename, WavData& out) {
  ma_decoder_config probeCfg = ma_decoder_config_init(ma_format_s16, 0, 0);
  ma_decoder decoder{};
  if (ma_decoder_init_file(filename.c_str(), &probeCfg, &decoder) != MA_SUCCESS) {
    return false;
  }

  ma_uint32 outCh = decoder.outputChannels;
  const ma_uint32 outRate = decoder.outputSampleRate;
  ma_decoder_uninit(&decoder);

  if (outCh == 0 || outRate == 0)
    return false;
  if (outCh > 2)
    outCh = 2;

  ma_decoder_config decCfg = ma_decoder_config_init(ma_format_s16, outCh, outRate);
  if (ma_decoder_init_file(filename.c_str(), &decCfg, &decoder) != MA_SUCCESS) {
    return false;
  }

  std::vector<int16_t> pcm;
  constexpr ma_uint64 kChunkFrames = 4096;
  std::vector<int16_t> chunk(static_cast<size_t>(kChunkFrames * outCh));
  while (true) {
    ma_uint64 framesRead = 0;
    const ma_result r =
        ma_decoder_read_pcm_frames(&decoder, chunk.data(), kChunkFrames, &framesRead);
    if (framesRead > 0) {
      pcm.insert(pcm.end(), chunk.begin(), chunk.begin() + static_cast<size_t>(framesRead * outCh));
    }
    if (r != MA_SUCCESS || framesRead == 0)
      break;
  }
  ma_decoder_uninit(&decoder);

  const size_t byteCount = pcm.size() * sizeof(int16_t);
  if (byteCount == 0 || byteCount > static_cast<size_t>((std::numeric_limits<int>::max)())) {
    return false;
  }

  out.data = new unsigned char[byteCount];
  std::memcpy(out.data, pcm.data(), byteCount);
  out.size = static_cast<int>(byteCount);
  out.channels = static_cast<int>(outCh);
  out.bits = 16;
  out.frequency = static_cast<int>(outRate);
  return true;
}

}  // namespace

WAVLoader::WAVLoader() : Loader<SoundBuffer>() {}
WAVLoader::~WAVLoader() {}

void WAVLoader::Load(const std::string& filename,
                     boost::intrusive_ptr<Resource<SoundBuffer>> resource) {
  if (EndsWithCaseInsensitive(filename, ".wav")) {
    SDL_AudioSpec spec{};
    Uint8* samples = nullptr;
    Uint32 byteCount = 0;
    if (SDL_LoadWAV(filename.c_str(), &spec, &samples, &byteCount)) {
      std::unique_ptr<Uint8, void (*)(void*)> ownedSamples(samples, SDL_free);
      const int bits = SDL_AUDIO_BITSIZE(spec.format);
      if ((spec.format == SDL_AUDIO_U8 || spec.format == SDL_AUDIO_S16LE) &&
          (spec.channels == 1 || spec.channels == 2) && spec.freq > 0 && byteCount > 0 &&
          byteCount <= static_cast<Uint32>((std::numeric_limits<int>::max)()) &&
          byteCount % (spec.channels * (bits / 8)) == 0) {
        auto data = std::make_unique<WavData>();
        data->data = new unsigned char[byteCount];
        std::memcpy(data->data, samples, byteCount);
        data->size = static_cast<int>(byteCount);
        data->channels = spec.channels;
        data->bits = bits;
        data->frequency = spec.freq;
        resource->GetResource()->SetData(data.release());
        return;
      }
    }
  }

  // Decode .mp3, .ogg, .flac, or float/non-PCM .wav via miniaudio
  auto data = std::make_unique<WavData>();
  if (!DecodeWithMiniaudio(filename, *data)) {
    Log(e_FatalError, "WAVLoader", "Load", "Could not decode audio file: " + filename);
    return;
  }
  resource->GetResource()->SetData(data.release());
}

}  // namespace blunted
