#include "web_audio_lazy.hpp"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/threading.h>
#endif

namespace blunted {

namespace {
std::atomic<unsigned long> g_webAudioGen{0};
std::mutex g_requestedMutex;
std::unordered_set<std::string> g_requestedPaths;
bool g_manifestLoaded = false;
std::unordered_set<std::string> g_manifestPaths;

std::string NormalizeRelPath(const std::string& raw) {
  std::string out = raw;
  for (char& c : out) {
    if (c == '\\') {
      c = '/';
    }
  }
  while (!out.empty() && out.front() == '/') {
    out.erase(out.begin());
  }
  return out;
}

void EnsureManifestLoadedLocked() {
  if (g_manifestLoaded) {
    return;
  }
  g_manifestLoaded = true;
  const char* candidates[] = {"media/sounds/web_audio_manifest.txt",
                              "data/media/sounds/web_audio_manifest.txt"};
  for (const char* p : candidates) {
    std::ifstream in(p);
    if (!in.is_open()) {
      continue;
    }
    std::string line;
    while (std::getline(in, line)) {
      while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
        line.pop_back();
      }
      const std::string norm = NormalizeRelPath(line);
      if (!norm.empty()) {
        g_manifestPaths.insert(norm);
      }
    }
    if (!g_manifestPaths.empty()) {
      break;
    }
  }
}
}  // namespace

#ifdef __EMSCRIPTEN__
extern "C" {
EMSCRIPTEN_KEEPALIVE void gf_on_web_audio_fetched() {
  g_webAudioGen.fetch_add(1, std::memory_order_release);
}
}
#endif

void PrefetchWebAudioPaths(const std::vector<std::string>& relPaths) {
#ifdef __EMSCRIPTEN__
  std::vector<std::string> toFetch;
  {
    std::lock_guard<std::mutex> lock(g_requestedMutex);
    EnsureManifestLoadedLocked();
    for (const auto& raw : relPaths) {
      const std::string norm = NormalizeRelPath(raw);
      if (norm.empty())
        continue;
      if (!g_manifestPaths.empty() && g_manifestPaths.count(norm) == 0) {
        g_requestedPaths.insert(norm);
        continue;
      }
      if (g_requestedPaths.count(norm))
        continue;
      std::error_code ec;
      if (std::filesystem::exists(norm, ec)) {
        g_requestedPaths.insert(norm);
        continue;
      }
      g_requestedPaths.insert(norm);
      toFetch.push_back(norm);
    }
  }
  for (const auto& rel : toFetch) {
    char* heapPath = static_cast<char*>(std::malloc(rel.size() + 1));
    if (!heapPath) {
      continue;
    }
    std::memcpy(heapPath, rel.c_str(), rel.size() + 1);
    // Dispatch on the browser main thread with a heap copy freed on JS receipt
    // so the C++ std::string cannot be destroyed before the async call executes.
    MAIN_THREAD_ASYNC_EM_ASM(
        {
          var rel = UTF8ToString($0);
          _free($0);
          var url = "audio/" + rel;
          fetch(url)
              .then(function(resp) {
                if (!resp.ok)
                  throw new Error("HTTP " + resp.status);
                return resp.arrayBuffer();
              })
              .then(function(buf) {
                var slash = rel.lastIndexOf("/");
                if (slash > 0) {
                  FS.mkdirTree("/" + rel.substring(0, slash));
                }
                FS.writeFile("/" + rel, new Uint8Array(buf));
                if (typeof Module !== "undefined" && Module._gf_on_web_audio_fetched) {
                  Module._gf_on_web_audio_fetched();
                }
              })
              .catch(function(_) {
                // Optional per-player/club clip absent on server; ignore cleanly.
              });
        },
        heapPath);
  }
#else
  (void)relPaths;
#endif
}

unsigned long GetWebAudioReadyGeneration() {
  return g_webAudioGen.load(std::memory_order_acquire);
}

}  // namespace blunted
