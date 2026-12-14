#ifndef _HPP_SYSTEMS_AUDIO_WEB_LAZY
#define _HPP_SYSTEMS_AUDIO_WEB_LAZY

#include <string>
#include <vector>

namespace blunted {

// Requests async HTTP download of audio assets into Emscripten MEMFS when running on Web.
// No-op on native platforms.
void PrefetchWebAudioPaths(const std::vector<std::string>& relPaths);

// Returns how many Web audio assets have finished downloading into MEMFS.
unsigned long GetWebAudioReadyGeneration();

}  // namespace blunted

#endif
