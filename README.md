# ⚽ League-Soccer — PES 2013 Edition (`v0.8.0`)

[![Deploy Playable Web Site](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml/badge.svg)](https://github.com/said19605353gemini-cell.github.io/League-Soccer-PES2013/actions/workflows/pages.yml)
[![Cross-Platform Release Builds](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml/badge.svg)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)](CMakeLists.txt)
[![CMake](https://img.shields.io/badge/CMake-3.14%2B-blue)](CMakeLists.txt)
[![License](https://img.shields.io/badge/License-Apache--2.0-blue)](LICENSE)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20D3D11%20%7C%20macOS%20Metal%20%7C%20iOS%20Metal%20%7C%20Linux%20GL3%20%7C%20Android%20GLES3%20%7C%20WebGL2-success)](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)

> ### 🌐 Siteden Hemen Oyna / Play Live in Browser
>
> | Mod / Mode | Bağlantı / Link | Açıklama / Description |
> |---|---|---|
> | **🎮 3D WebAssembly (Tarayıcıdan Oyna)** | **[▶️ Hemen Oyna / Play 3D Now](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)** | Hafifletilmiş BasisLZ `.ktx2` paket + maç anında indirilen spiker/tezahürat sesleri (`WebGL2` + `WebRTC` Cross-Play) |
> | **📦 İndirilebilir Sürümler (`v0.8.0`)** | **[GitHub Releases](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/releases)** | Windows (`x64`/`x86` `D3D11`), macOS (`arm64` `Metal`), iOS (`arm64` `.ipa`), Linux (`x64`), Android (`arm64` `.apk`), Web bundle |

---

## 🇹🇷 Türkçe Yenilikler ve Özellikler (`v0.8.0`)

**League-Soccer (PES 2013 Edition)**, [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) ve [Google Research Football](https://github.com/google-research/football) tabanı üzerine sıfırdan modernize edilmiş, **tamamen açık kaynaklı**, çapraz platform (Windows, macOS, iOS, Linux, Android, WebAssembly) 3D futbol oyunudur.

### `v0.8.0` Yenilikleri
- **🎙️ Sıfırdan 4 Dev Kulübe Özel İngilizce Spiker & Yorumcu İkilisi:** Eski spiker dosyaları tamamen kaldırıldı. **Fenerbahçe, Real Madrid, FC Barcelona ve Galatasaray** kadrolarındaki 72 oyuncunun bireysel isim seslendirmeleri, gol anonsları, kulübe özel atmosfer replikleri ve yorumcu tepkileri sıfırdan üretildi (sadece İngilizce anlatım).
- **🥅 Gerçekçi Örgülü Takım Renkli Kale Ağları:** Düz beyaz yüzey yerine `discard` derinlik kesimli gerçekçi baklava/ip örgülü 3D ağ dokusu ve ev/deplasman takım renkli şeritler.
- **🎬 Şuta Özel Ağır Çekim & Kale Odaklı Kamera (30 FPS Limiti Yok):**
  - Ağır çekim yalnızca kaleye yakın tehlikeli şutlarda ve şut kurtarışlarında tetiklenir; ara pas, geri pas veya kalecinin rahatça tuttuğu toplarda devreye girmez.
  - Ağır çekim sırasında yapay `30 FPS` kare sınırı kaldırıldı; tam akıcı render hızında çalışır.
  - Top kaleye giderken kamera **kale + kaleci + topu ekranın merkezine** alır; kale köşede kalmaz.
  - Uzun ara pas (`Long Pass`) mesafe taşması düzeltildi — top artık forvetin çok uzağına değil tam koşu yolunun bir adım önüne düşer.
  - Saha ortasındaki debug çubuk (`pilon`) tamamen kaldırıldı.
- **⚡ Yerel Grafik Motorları & Hafif Web Sürümü:**
  - Windows: Yerel **Direct3D 11 (`SOKOL_D3D11`)** (VMware / eski Intel GPU'lar için otomatik WARP desteği, GLAD yok).
  - macOS & iOS: Yerel **Apple Metal (`SOKOL_METAL`)**.
  - Linux: **OpenGL 3.3 Core** | Android & Web: **OpenGL ES 3.0 / WebGL 2**.
  - WebAssembly başlangıç boyutu **BasisLZ `.ktx2`** doku sıkıştırma + maç başında isteğe bağlı indirilen (`lazy-load`) spiker/marş/gol müzikleriyle küçültüldü.
- **📱 Çentikli / `20:9` Mobil Kontroller, Oyun Kolu Otomatik Gizleme & iOS Desteği:** Android & iOS çentik (`SafeArea`) / `20:9` ekran ölçeklemesi, Bluetooth/USB kol bağlanınca dokunmatik tuşların otomatik gizlenmesi ve iOS `.ipa` derleme desteği.

---

## 🇬🇧 English Overview (`v0.8.0`)

**League-Soccer (PES 2013 Edition)** is an open-source, cross-platform C++20 3D football engine built with SDL3, `sokol_gfx`, `miniaudio`, SQLite3, WebRTC, and Emscripten WebAssembly.

### What's New in `v0.8.0`
- **🎙️ Fresh English-Only Broadcast Commentary (4 Featured Clubs):** Built from scratch with dual voices (Play-by-Play + Match Analyst), featuring dedicated match calls and individual player/goal voiceovers for **Fenerbahçe, Real Madrid, FC Barcelona, and Galatasaray** (72 squad players).
- **🥅 Woven 3D Team-Colored Goal Nets:** Custom alpha-discard woven cord net mesh in GLSL, HLSL5, and Metal Shading Language with dynamic home/away club colors.
- **🎬 Shot-Only Slow-Motion, Centered Goal Framing & Tightened Through-Balls:**
  - Shot slow-motion triggers strictly on dangerous goal-bound shots and shot saves (never on passes or routine keeper pickups), with **no 30 FPS framerate cap**.
  - Camera smoothly frames the **goal, goalkeeper, and ball front-and-center** instead of pinning the goal into screen corners.
  - Long through-balls drop cleanly in front of attacking runs, and the center-pitch debug pole (`pilon`) is completely removed.
- **⚡ Native D3D11 & Metal Backends + Compact WebAssembly:**
  - Windows runs native **Direct3D 11 (`SOKOL_D3D11`)**; macOS and iOS run native **Metal (`SOKOL_METAL`)**; Linux runs **OpenGL 3.3 Core**; Android & Browser run **GLES 3.0 / WebGL 2**.
  - WebAssembly startup size is dramatically reduced via **BasisLZ `.ktx2` supercompression** and **on-demand HTTP lazy-loading** for match commentary, team chants, and goal music.
- **📱 Notched / `20:9` Mobile HUD + Gamepad Auto-Hide + iOS Support:** Safe-area-aware responsive touch controls that automatically hide whenever a physical Bluetooth/USB gamepad connects, plus full **iOS (`TARGET_OS_IOS` / Metal)** support and `libiconv` Android linking.

---

## 🎮 Kontroller / Controls

| Eylem / Action | Klavye / Keyboard | Gamepad (Xbox / PS) |
|---|---|---|
| Hareket / Move & Aim | Arrow Keys | Left Stick / D-Pad |
| Kısa Pas / Pres (`Short Pass / Press`) | **S** | **A** / ✕ |
| Havadan Pas, Orta / Kayma (`Cross / Slide`) | **A** | **B** / ○ |
| Ara Pas / Kaleci Çıkışı (`Through / GK Rush`) | **W** | **Y** / △ |
| Şut / Top Kapma (`Shoot / Tackle`) | **D** | **X** / □ |
| Oyuncu Değiştir (`Switch Player`) | **Q** | **LB** / L1 |
| Hızlı Koşu (`Sprint`) | **E** | **RB** / R1 |
| Plase / İnce Kontrol (`Finesse`) | **C** | **RT** / R2 |
| Plase Şut (`Finesse Shot`) | **C + D** | **RT + X** / **R2 + □** |
| Duraklat / İstatistik (`Pause / Stats`) | **Esc** / **Tab** | **Start** |

---

## 🧱 Cross-Platform Architecture (`v0.8.0`)

| Platform | `sokol_gfx` Backend | Shaders | Networking / P2P | Audio & Assets |
|---|---|---|---|---|
| **Windows (`x64`/`x86` `/MT`)** | **Direct3D 11** (`Hardware` + `WARP`) | `HLSL5` | `WinHTTP` + `libdatachannel` | `miniaudio` + `BasisU`/`Zlib` `.ktx2` |
| **macOS (`arm64`)** | **Apple Metal** (`CAMetalLayer`) | `MSL` | `NSURLSession` + `libdatachannel` | `miniaudio` + `.ktx2` |
| **iOS (`arm64`, iOS 15+)** | **Apple Metal** (`CAMetalLayer`) | `MSL` | `NSURLSession` + `libdatachannel` (`MbedTLS`) | `miniaudio` + safe-area touch + controller auto-hide |
| **Linux (`x64`)** | **OpenGL 3.3 Core** (GLAD) | `GLSL 330` | `libcurl` + `libdatachannel` | `miniaudio` + `.ktx2` |
| **Android (`arm64-v8a`, `minSdk 24+`)** | **OpenGL ES 3.0** | `GLSL 300 es` | JNI HTTPS + `libdatachannel` (`MbedTLS`) | `miniaudio` + `libiconv` + `cacert.pem` |
| **WebAssembly (Browser)** | **WebGL 2** | `GLSL 300 es` | `emscripten_fetch` + JS `RTCDataChannel` | **BasisLZ `.ktx2`** + **lazy HTTP audio** (`audio/`) |

---

## 🛠️ Derleme / Building from Source

```bash
git clone https://github.com/said19605353gemini-cell/League-Soccer-PES2013.git
cd League-Soccer-PES2013
```

### Windows (MSVC 2022 Static `/MT`, D3D11)
```powershell
cmake -S . -B build-win-mt `
  -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static `
  -DGAMEPLAYFOOTBALL_STATIC_CRT=ON `
  -DGAMEPLAYFOOTBALL_BUILD_CONFIG_TOOL=OFF `
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON `
  -DGAMEPLAYFOOTBALL_USE_WEBRTC=ON `
  -DGAMEPLAYFOOTBALL_USE_CURL=OFF
cmake --build build-win-mt --config Release --target gameplayfootball --parallel 4
```

### WebAssembly (Emscripten + Compact BasisLZ Assets)
```bash
python3 tools/stage_web_assets.py --out build-web/web_assets --lazy-audio-out build-web/web_lazy_audio
emcmake cmake -S . -B build-web -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON \
  -DGAMEPLAYFOOTBALL_WEB_ASSETS_DIR="$PWD/build-web/web_assets"
cmake --build build-web --target gameplayfootball
```

### Android (`arm64-v8a`, `minSdk 24`, NDK r27) & iOS (`arm64`, Xcode)
```bash
# Android
cd android && ./gradlew assembleDebug

# iOS (macOS + Xcode)
cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DGAMEPLAYFOOTBALL_USE_MBEDTLS=ON -DGAMEPLAYFOOTBALL_USE_CURL=OFF -DBUILD_TESTING=OFF
cmake --build build-ios --config Release --target gameplayfootball -- -sdk iphoneos CODE_SIGNING_ALLOWED=NO
```

---

## 📄 Acknowledgements & License
- **[Bastiaan Konings Schuiling](http://www.properlydecent.com/)** — Original author of GameplayFootball.
- **[Google Brain / Google Research Football](https://github.com/google-research/football)** — Upstream RL physics & engine work.
- **[awest813/League-Soccer](https://github.com/awest813/League-Soccer)** — CMake, career/league systems, and Google Test suites.
- Licensed under the **[Apache License 2.0](LICENSE)**.
