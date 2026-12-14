# ⚽ League-Soccer — PES 2013 Edition (`v0.7.0`)

[![Deploy Playable Web Site](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml/badge.svg)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)](CMakeLists.txt)
[![CMake](https://img.shields.io/badge/CMake-3.14%2B-blue)](CMakeLists.txt)
[![License](https://img.shields.io/badge/License-Apache--2.0-blue)](LICENSE)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20Android%20%7C%20WebAssembly-success)](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)

> ### 🌐 Siteden Hemen Oyna / Play Directly in Browser
>
> | Mod / Mode | Bağlantı / Link | Açıklama / Description |
> |---|---|---|
> | **🎮 3D WebAssembly (Tam Oyun)** | **[▶️ Tarayıcıdan Oyna / Play 3D Now](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)** | Gerçek C++20 / SDL3 / sokol_gfx WebGL2 3D maç motoru, 280 takım, 18 stadyum ve Cross-Play online odalar |
> | **⚡ 2D Hızlı Web Modu** | **[2D Classic Mode](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/classic/)** | Düşük donanımlar ve mobil tarayıcılar için anında açılan hafif 2D HTML5 futbol modu |
> | **📦 Masaüstü & Mobil Sürümler** | **[GitHub Releases](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/releases)** | Windows (`x64`/`x86` `/MT`), Linux, macOS ve Android (`.apk`) derlemeleri |

---

## 🇹🇷 Türkçe Tanıtım

**League-Soccer (PES 2013 Edition)**, [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) ve [Google Research Football](https://github.com/google-research/football) tabanı üzerine sıfırdan modernize edilmiş, **tamamen açık kaynaklı**, çapraz platform (PC, macOS, Linux, Android, WebAssembly) 3D futbol oyunudur.

### Öne Çıkan Özellikler
- **🏆 Dev Kadro & Gerçek Logolar (`v0.7.0`):** 15 lig, **280 kulüp & milli takım** ve **5.040 oyuncu** — **280/280 gerçek kulüp/milli takım amblemi**, formalar üzerinde kulüp armaları ve güncel **FC 27 reyting kalibrasyonu**.
- **🏟️ 18 İkonik Stadyum:** Atatürk Olimpiyat, Ülker Stadyumu, RAMS Park, Tüpraş Stadyumu, Papara Park, Santiago Bernabéu, Spotify Camp Nou, Metropolitano, Old Trafford, Anfield, Etihad, Emirates, Allianz Arena, Signal Iduna Park, San Siro, Parc des Princes, Champions Arena ve Antrenman Sahası (ev sahibi takıma göre otomatik stadyum seçimi + gece/gündüz/gün batımı ve hava durumu).
- **🎬 Sinematik PES 2013 Oynanışı:** Kale içine yönelen sert şutlarda anlık kamera takibi ve kaleci kurtarışına uzanan film tadında ağır çekim (`slow-motion`), `C` / `R2` ile plase şut, gerçekçi kale ağı fiziği, canlı taraftar tezahüratları ve İngilizce maç spikeri.
- **🌐 Cross-Platform Online Maç (PC / Android / Web):** Firebase RTDB üyelik, misafir girişi, `LS-XXXXXX` oda kodu/şifre paylaşımı ve **WebRTC DataChannel** (`libdatachannel` ↔ tarayıcı `RTCDataChannel`) ile platformlar arası 1v1 eş zamanlı maç.
- **🗣️ 6 Dil + İlk Açılış Seçimi:** Türkçe, İngilizce, Almanca, İspanyolca, Fransızca ve Portekizce (`data/locale/*.ini` üzerinde 1.348 tam anahtar). İlk açılışta bir kez dil sorar ve kaydeder.
- **⚙️ Modern Çapraz Platform Motoru (C++20):** Boost yerine standart C++20 (`std::`), SDL3, **sokol_gfx** (`GLCore 3.3` / `GLES 3.0` / `WebGL2`, çoklu backend `sokol_shaders.h`), **miniaudio**, saf tek dosya **SQLite3** amalgamasyonu, sıfır harici `zlib` (**miniz 3.1.2**), **basisu_transcoder + zstd** KTX2 mipmap dokular, gömülü `data/certs/cacert.pem` ile Android TLS ve `minSdk 24` (Android 7.0+) uyumluluğu. Eski OpenAL, OpenGL3D, EOS SDK ve global `<windows.h>` bağımlılıkları tamamen temizlendi.

---

## 🇬🇧 English Overview

**League-Soccer (PES 2013 Edition)** is an open-source, cross-platform 3D football (soccer) game rebuilt from the archaeology of [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) and [Google Research Football](https://github.com/google-research/football), modernized to C++20 + SDL3 + `sokol_gfx` + `miniaudio` + WebRTC + Emscripten WebAssembly.

### Highlights
- **🌐 Playable Directly on the Web:** Runs natively in your browser via Emscripten (`pthreads` + WebGL2 + WebAssembly) with a built-in `coi-serviceworker.js` and an instant 2D HTML5 fallback (`classic/`).
- **⚽ 280 Clubs & National Teams / FC 27 Ratings:** 15 leagues, 5,040 players calibrated to authentic FC 27 ratings, 280/280 official crests & competition logos (`.ktx2` mipmap chains), plus club crests rendered onto kits.
- **🏟️ 18 Iconic Club Stadiums:** Automatic home-club stadium pre-selection across Turkish Süper Lig & European giants, dynamic day/sunset/night lighting, wet pitch reflections, and colored goal nets.
- **🎬 PES 2013 Match Feel & AI:** Cinematic shot & goalkeeper-save slow-motion camera, finesse shots (`C` / `RT` / `R2`), zone pressure & counter-attack tactics, 8 selectable PES 2013 camera angles, and English commentary.
- **🤝 True Cross-Play (PC / Android / Browser):** Firebase Signaling + WebRTC `RTCDataChannel` P2P rooms (`LS-XXXXXX` room keys, password protection, guest & registered accounts) across native (`libdatachannel` + `libcurl`) and WebAssembly (`emscripten_fetch` + browser `RTCPeerConnection`).
- **🌍 6 Languages:** English, Turkish, German, Spanish, French, and Portuguese — prompted once on first launch and persisted to `football.config`.

---

## 🎮 Kontroller / Controls

| Eylem (Hücum / Savunma) / Action | Klavye / Keyboard | Gamepad (Xbox / PS) |
|---|---|---|
| Hareket / Move & Aim | Yön Tuşları (Arrow Keys) | Left Stick / D-Pad |
| Kısa Pas / Pres (`Short Pass / Press`) | **S** | **A** / ✕ |
| Havadan Pas, Orta / Kayma (`Cross / Slide Tackle`) | **A** | **B** / ○ |
| Ara Pas / Kaleci Çıkışı (`Through Pass / GK Rush`) | **W** | **Y** / △ |
| Şut / Top Kapma (`Shoot / Tackle`) | **D** | **X** / □ |
| Oyuncu Değiştir (`Switch Player`) | **Q** | **LB** / L1 |
| Hızlı Koşu (`Sprint`) | **E** | **RB** / R1 |
| Plase / İnce Kontrol (`Finesse / Close Control`) | **C** | **RT** / R2 |
| Plase Şut (`Finesse Shot`) | **C + D** | **RT + X** / **R2 + □** |
| Duraklat / Geri (`Pause / Back`) | **Escape** | **Start** |
| Maç İstatistikleri (`Stats Overlay`) | **Tab** | — |

> Klavye ve kol tuşları **Ayarlar > Kontrolcüler** menüsünden veya `config.exe` üzerinden özelleştirilebilir (`PES` ve `FIFA` düzeni desteklenir).

---

## 🧱 Cross-Platform Architecture Notes

| Platform | Renderer Backend | Audio | Networking / HTTP / P2P | SSL / Persistence |
|---|---|---|---|---|
| **Windows (`x64`/`x86` `/MT`)** | `sokol_gfx` (`SOKOL_GLCORE33` via GLAD) | `miniaudio` | `WinHTTP` + `libdatachannel` (`rtc::WebSocket`) | Native Windows TLS |
| **macOS (`arm64`)** | `sokol_gfx` (`SOKOL_GLCORE33` via GLAD) | `miniaudio` | `NSURLSession` + `libdatachannel` | Native Apple TLS |
| **Linux (`x64`)** | `sokol_gfx` (`SOKOL_GLCORE33` via GLAD) | `miniaudio` | `libcurl` + `libdatachannel` | System CA bundle |
| **Android (`arm64-v8a`, `minSdk 24+`)** | `sokol_gfx` (`SOKOL_GLES3` via GLESv3) | `miniaudio` (AAudio/OpenSL) | Android JNI `HttpURLConnection` + `libdatachannel` (**MbedTLS**) | Android System TLS + bundled `cacert.pem` |
| **WebAssembly (Browser)** | `sokol_gfx` (`SOKOL_GLES3` / WebGL2) | `miniaudio` (WebAudio) | `emscripten_fetch` + JS `RTCDataChannel` + JS `WebSocket` ([`cloudflare-worker/`](cloudflare-worker/)) | Browser TLS + `IDBFS` / `localStorage` |

> **Developer Notes:**
> - **Cloudflare Workers WebSocket Signaling & Mobile TURN:** [`cloudflare-worker/`](cloudflare-worker/) + [`WsSignalingClient`](src/online/ws_signaling.hpp) provide low-latency WebSocket room signaling (`LobbyDirectory` + `MatchRoom` Durable Objects) and Cloudflare Realtime TURN relays on 4G/5G CGNAT networks.
> - **Vendored SDKs & BasisU KTX2:** Pure single-file `sqlite3`, `miniz` (`3.1.2`, zero external `zlib`), `stb_*`, `miniaudio`, `sokol_gfx`, and `basisu_transcoder` + `zstd` live directly under `third_party/`, so [`vcpkg.json`](vcpkg.json) only pulls platform-native dependencies (`!wasm32` / `curl` on Linux only). Legacy OpenAL, legacy `OpenGLRenderer3D`, Windows-only EOS SDK headers, and global `<windows.h>` includes are completely removed. [`src/loaders/ktx2loader.cpp`](src/loaders/ktx2loader.cpp) decodes both `miniz`/zlib RGB/RGBA `.ktx2` mip chains and BasisU ETC1S/UASTC/Zstd `.ktx2` textures.
> - **Multi-Backend `sokol-shdc` Shaders:** Unified `@vs`/`@fs`/`@program` shader source in [`shaders/sokol_shaders.glsl`](shaders/sokol_shaders.glsl) compiles cleanly via `sokol-shdc` to [`sokol_shaders.h`](src/systems/graphics/rendering/sokol_shaders.h) (`glsl410`, `glsl300es`, `hlsl5` D3D11, and `metal_macos` Metal).

---

## 🛠️ Derleme / Building from Source

```bash
git clone https://github.com/said19605353gemini-cell/League-Soccer-PES2013.git
cd League-Soccer-PES2013
```

### Windows (MSVC 2022 Static `/MT`)
```powershell
cmake -S . -B build-win-mt `
  -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static `
  -DGAMEPLAYFOOTBALL_STATIC_CRT=ON `
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON `
  -DGAMEPLAYFOOTBALL_USE_WEBRTC=ON `
  -DGAMEPLAYFOOTBALL_USE_CURL=OFF
cmake --build build-win-mt --config Release --parallel 4
```

### WebAssembly (Emscripten)
```bash
python3 tools/stage_web_assets.py --out build-web/staged_assets
emcmake cmake -S . -B build-web -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON \
  -DGAMEPLAYFOOTBALL_WEB_ASSETS_DIR="$PWD/build-web/staged_assets"
cmake --build build-web --target gameplayfootball
```

### Android (`arm64-v8a`, `minSdk 24`, NDK r27)
```bash
cd android
./gradlew assembleRelease
```

### Linux / macOS
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

---

## 🧪 Testler / Testing

362 birim ve entegrasyon testi (matematik, top fiziği, veritabanı bütünlüğü, çeviri anahtarları, KTX2/BasisU yükleyici, online paket/WebRTC/WebSocket döngüsü, maç simülasyonu):

```powershell
ctest --test-dir build-win-mt -C Release -E UserDataTest --output-on-failure
```

---

## 📄 Acknowledgements & License

- **[Bastiaan Konings Schuiling](http://www.properlydecent.com/)** — Original author of GameplayFootball.
- **[Google Brain / Google Research Football](https://github.com/google-research/football)** — Upstream library & RL physics modernizations.
- **[awest813/League-Soccer](https://github.com/awest813/League-Soccer)** — CMake, career/league systems, and Google Test suites.
- Licensed under the **[Apache License 2.0](LICENSE)**.
