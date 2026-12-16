#include "graphics_system.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include <cmath>

#include "base/log.hpp"
#include "base/utils.hpp"
#include "graphics_scene.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "rendering/r3d_messages.hpp"

namespace blunted {

#ifdef __EMSCRIPTEN__
void RegisterEmscriptenRenderer(SokolRenderer3D* renderer);
#endif

GraphicsSystem::GraphicsSystem() : systemType(e_SystemType_Graphics) {
  renderer3DTask = nullptr;
  task = nullptr;
}

GraphicsSystem::~GraphicsSystem() {}

void GraphicsSystem::Initialize(const Properties& config) {
  textureResourceManager =
      std::shared_ptr<ResourceManager<Texture>>(new ResourceManager<Texture>("texture"));
  vertexBufferResourceManager = std::shared_ptr<ResourceManager<VertexBuffer>>(
      new ResourceManager<VertexBuffer>("vertexbuffer"));
  ResourceManagerPool::GetInstance().RegisterManager(e_ResourceType_Texture,
                                                     textureResourceManager);
  ResourceManagerPool::GetInstance().RegisterManager(e_ResourceType_VertexBuffer,
                                                     vertexBufferResourceManager);

  // start thread for renderer
  renderer3DTask = new SokolRenderer3D();
  width = config.GetInt("context_x", 0);
  height = config.GetInt("context_y", 0);
  if (width <= 0 || height <= 0) {
    int nativeW = 1920;
    int nativeH = 1080;
#ifdef __EMSCRIPTEN__
    const int webW = MAIN_THREAD_EM_ASM_INT({
      var c = document.getElementById('canvas');
      var dpr = window.devicePixelRatio || 1;
      if (c && c.clientWidth > 0 && c.clientHeight > 0) {
        return Math.round(c.clientWidth * dpr);
      }
      return Math.round((window.innerWidth || 1280) * dpr);
    });
    const int webH = MAIN_THREAD_EM_ASM_INT({
      var c = document.getElementById('canvas');
      var dpr = window.devicePixelRatio || 1;
      if (c && c.clientWidth > 0 && c.clientHeight > 0) {
        return Math.round(c.clientHeight * dpr);
      }
      return Math.round((window.innerHeight || 720) * dpr);
    });
    if (webW >= 640 && webH >= 360) {
      nativeW = webW;
      nativeH = webH;
    } else {
      nativeW = 1280;
      nativeH = 720;
    }
#else
    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) {
      SDL_InitSubSystem(SDL_INIT_VIDEO);
    }
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* dm = primary ? SDL_GetDesktopDisplayMode(primary) : nullptr;
    if (dm && dm->w > 0 && dm->h > 0) {
      const float density = (dm->pixel_density > 0.0f) ? dm->pixel_density : 1.0f;
      nativeW = std::max(640, static_cast<int>(std::lround(dm->w * density)));
      nativeH = std::max(360, static_cast<int>(std::lround(dm->h * density)));
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
      if (nativeW < nativeH) {
        std::swap(nativeW, nativeH);
      }
#else
      int modeCount = 0;
      if (SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(primary, &modeCount)) {
        long bestArea = static_cast<long>(nativeW) * static_cast<long>(nativeH);
        for (int i = 0; i < modeCount; ++i) {
          if (!modes[i] || modes[i]->w <= 0 || modes[i]->h <= 0)
            continue;
          const float mDens = (modes[i]->pixel_density > 0.0f) ? modes[i]->pixel_density : 1.0f;
          const int mw = static_cast<int>(std::lround(modes[i]->w * mDens));
          const int mh = static_cast<int>(std::lround(modes[i]->h * mDens));
          const long area = static_cast<long>(mw) * static_cast<long>(mh);
          if (area > bestArea && mw >= mh) {
            bestArea = area;
            nativeW = mw;
            nativeH = mh;
          }
        }
        SDL_free(modes);
      }
#endif
    }
#endif
    width = (width > 0) ? width : nativeW;
    height = (height > 0) ? height : nativeH;
  }
  bpp = config.GetInt("context_bpp", 32);
#ifdef __EMSCRIPTEN__
  bool fullscreen = config.GetBool("context_fullscreen", false);
#else
  bool fullscreen = config.GetBool("context_fullscreen", true);
#endif
  bool vsync = config.GetBool("graphics_vsync", true);
  int textureFiltering = config.GetInt("graphics_texture_filtering", 2);
  float maxAnisotropy = static_cast<float>(config.GetReal("graphics_anisotropy", 8.0f));
#ifdef __EMSCRIPTEN__
  RegisterEmscriptenRenderer(static_cast<SokolRenderer3D*>(renderer3DTask));
#else
  renderer3DTask->Run();
#endif

  boost::intrusive_ptr<Renderer3DMessage_CreateContext> createContext(
      new Renderer3DMessage_CreateContext(width, height, bpp, fullscreen, vsync, textureFiltering,
                                          maxAnisotropy));
  renderer3DTask->messageQueue.PushMessage(createContext);
  createContext->Wait();

  if (!createContext->success) {
    Log(e_FatalError, "GraphicsSystem", "Initialize", "Could not create context");
  } else {
    renderer3DTask->GetContextSize(this->width, this->height, this->bpp);
    Log(e_Notice, "GraphicsSystem", "Initialize",
        "Created context, resolution " + int_to_str(width) + " * " + int_to_str(height) + " @ " +
            int_to_str(bpp) + " bpp");
  }

  task = new GraphicsTask(this);
  task->Run();
}

void GraphicsSystem::Exit() {
  // shutdown system task
  boost::intrusive_ptr<Message_Shutdown> shutdown(new Message_Shutdown());
  task->messageQueue.PushMessage(shutdown);
  shutdown->Wait();

  task->Join();
  delete task;
  task = nullptr;

  textureResourceManager.reset();
  vertexBufferResourceManager.reset();

  // shutdown renderer thread
  boost::intrusive_ptr<Message_Shutdown> R3Dshutdown(new Message_Shutdown());
  renderer3DTask->messageQueue.PushMessage(R3Dshutdown);
  R3Dshutdown->Wait();

#ifdef __EMSCRIPTEN__
  RegisterEmscriptenRenderer(nullptr);
#else
  renderer3DTask->Join();
#endif
  delete renderer3DTask;
  renderer3DTask = nullptr;
}

e_SystemType GraphicsSystem::GetSystemType() const {
  return systemType;
}

ISystemScene* GraphicsSystem::CreateSystemScene(std::shared_ptr<IScene> scene) {
  if (scene->GetSceneType() == e_SceneType_Scene2D) {
    GraphicsScene* graphicsScene = new GraphicsScene(this);
    scene->Attach(graphicsScene->GetInterpreter(e_SceneType_Scene2D));
    return graphicsScene;
  }
  if (scene->GetSceneType() == e_SceneType_Scene3D) {
    GraphicsScene* graphicsScene = new GraphicsScene(this);
    scene->Attach(graphicsScene->GetInterpreter(e_SceneType_Scene3D));
    return graphicsScene;
  }
  return nullptr;
}

ISystemTask* GraphicsSystem::GetTask() {
  return task;
}

Renderer3D* GraphicsSystem::GetRenderer3D() {
  return renderer3DTask;
}

MessageQueue<Overlay2DQueueEntry>& GraphicsSystem::GetOverlay2DQueue() {
  return overlay2DQueue;
}

}  // namespace blunted
