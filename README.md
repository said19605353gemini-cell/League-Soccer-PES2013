<img width="1015" height="59" alt="Screenshot_2026-12-20_11-52-51" src="https://github.com/user-attachments/assets/b0f57303-c5b2-40a2-98a6-d85bcb0322c9" />


https://www.youtube.com/watch?v=L2cCc1NgtzM

https://www.youtube.com/watch?v=Dr0LCDbuV90

# ⚽ League-Soccer — PES 2013 Edition (`v0.8.47`)

[![Deploy Playable Web Site](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml/badge.svg)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml)
[![Cross-Platform Release Builds](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml/badge.svg)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)](CMakeLists.txt)
[![CMake](https://img.shields.io/badge/CMake-3.14%2B-blue)](CMakeLists.txt)
[![License](https://img.shields.io/badge/License-Apache--2.0-blue)](LICENSE)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20Android%20%26%20Lite%20%7C%20Android%20TV%20%7C%20WebGL2-success)](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)

> ### 🌐 Siteden Hemen Oyna / Play Live in Browser
>
> | Mod / Mode | Bağlantı / Link | Açıklama / Description |
> |---|---|---|
> | **🎮 3D WebAssembly (Tarayıcıdan Oyna)** | **[▶️ Hemen Oyna / Play 3D Now](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)** | Tarayıcıda doğrudan oynanabilen BasisLZ `.ktx2` + tembel HTTP ses paketli `WebGL2` & `WebRTC` Cross-Play sürümü (`52.5 MB` zip) |
> | **📦 İndirilebilir Sürümler (`v0.8.47`)** | **[GitHub Releases (`v0.8.47`)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/releases/tag/v0.8.47)** | **Windows (`x64` / `x86` `/MT`)**, **Linux (`x64`)**, **macOS (`arm64`)**, **Android Full (`arm64` / `armv7`)**, **Android Lite (`arm64` / `armv7`)**, **Android TV / Google TV**, **WebAssembly (`zip`)** |

---

## 🇹🇷 Türkçe — Özellikler ve Yenilikler (`v0.8.47`)

**League-Soccer (PES 2013 Edition)**, [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) ve [Google Research Football](https://github.com/google-research/football) tabanı üzerine modern **C++20, SDL3, `sokol_gfx`, RmlUi 6.1, `miniaudio`, SQLite3, WebRTC ve Emscripten WebAssembly** ile baştan geliştirilmiş, **PC, Mobil, TV ve Web arasında eş zamanlı Online Cross-Play** sunan açık kaynaklı 3D futbol oyunudur.

### Öne Çıkan Sistemler ve Güncellemeler (`v0.8.2` → `v0.8.47`)
- **🌐 Çoklu Altyapılı Online Cross-Play (Web ↔ PC ↔ Android ↔ TV ↔ macOS):**
  - **Cloudflare Worker WebSocket Signaling + Durable Objects** + **Firebase (Üyelik, Misafir Girişi ve Yedek Oda/Sinyal)** + **WebRTC P2P (`libdatachannel` / Tarayıcı `RTCDataChannel`)** + **Metered TURN Relay** (4G/5G CGNAT bağlantıları için).
  - Host-otoriter durum senkronizasyonu (geç katılma/yeniden bağlanma `rejoin`, host devri `host migration`, bağlantı kopunca otomatik duraklatma).
  - Oda kurucu kilidi (oyun hızı gibi oda kurallarını yalnızca host değiştirebilir) ve iki oyuncu aynı anda **Başla** dediğinde takılmadan Takım Seçimine geçiş.
- **🎮 Evrensel Oyun Kolu & PES 2013 `config.exe` Tarzı Eşleme:**
  - Tüm platformlarda **SDL3 native donanım kol profili** (`Xbox`, `PlayStation DualShock/DualSense`, `Nintendo Switch`, `USB Joystick` DirectInput & Bluetooth kollar).
  - Oyun içi **Fiziksel Tuş Eşleme** ekranında gerçek koldan basılan tuşun canlı yanması, anında kayıt, **Varsayılana Sıfırla** butonu ve yön eksenleriyle takılmayan gezinme.
  - Maç sırasında `B`/`A` tuşlarının yanlışlıkla duraklatma açması engellendi: yalnızca **Kol `Start`** veya **Klavye `Esc`** duraklatma menüsünü açar ve gol sevinçlerini atlar.
- **📱 Akıllı Dokunmatik Kontroller & Android Lite (`~97 MB` APK):**
  - Bağlama duyarlı sanal butonlar: Hücumda (kalecide top, kale vuruşu, santra, taç, frikik, korner dâhil) **4'lü Pas / Ara Pas / Orta Aç / Şut + Koşu**; savunmada **Koşarak Baskı / Baskı / Kayma / Adam Değiştir**. Bluetooth/USB kol bağlanınca otomatik gizlenir (ayarlardan aç/kapa).
  - **Android Lite (`arm64` & `armv7`):** Yalnızca Maç + Online odaklı hafif sürüm; **60 FPS** bloklamasız EGL VSync zamanlaması, **720p** GPU ölçekleme, **1024px** sıcak RAM doku önbelleği, kamera görüş alanı frustum culling ve GPU vertex skinning (`minSdk 21`, Android 5.0+).
- **🎨 `sokol_gfx` + RmlUi 6.1 HUD & Performans İzleme:**
  - Platformun kendi GPU API'si: Windows'ta **Direct3D 11**, macOS/iOS'ta **Metal**, Android & Web'de **OpenGL ES 3.0 / WebGL 2**, Linux'ta **OpenGL 3.3 Core**.
  - Şuta özel film ağır çekimi & kale odaklı kamera, takım renkli örgülü 3D kale ağları, İngilizce spiker & yorumcu + kulüp marşları, tam ekran/yerel max çözünürlük varsayılanı ve canlı **FPS / CPU / GPU / RAM** + Web **`Debug / Sys`** tanılama paneli.

---

## 🇬🇧 English — Overview & Features (`v0.8.47`)

**League-Soccer (PES 2013 Edition)** is an open-source **C++20** 3D football game modernized from [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) and [Google Research Football](https://github.com/google-research/football), powered by **SDL3, `sokol_gfx`, RmlUi 6.1, `miniaudio`, SQLite3, WebRTC, and Emscripten WebAssembly** with live **Cross-Play between Browser, PC, Android, Android TV, and macOS**.

### Key Systems & Updates (`v0.8.2` → `v0.8.47`)
- **🌐 Cross-Platform Online Multiplayer (Web ↔ PC ↔ Android ↔ TV ↔ macOS):**
  - Powered by **Cloudflare Worker WebSocket Signaling (Durable Objects)** + **Firebase (Accounts, Guest Login & Fallback Lobby)** + **WebRTC P2P (`libdatachannel` / Browser `RTCDataChannel`)** + **Metered TURN Relay** for mobile CGNAT traversal.
  - Host-authoritative match state snapshots supporting late-join/rejoin recovery, automatic disconnect pause, host migration, host-only match speed control, and race-free simultaneous ready transitions.
- **🎮 Universal Gamepad & PES 2013-Style Live Mapping:**
  - Native **SDL3** per-controller hardware mapping across USB, Bluetooth, XInput, PlayStation (`DualShock`/`DualSense`), Nintendo Switch, and DirectInput gamepads on all platforms.
  - Interactive **Physical Button Mapping** UI with live controller diagram highlighting, instant persistence, **Reset to Defaults**, and conflict-free axis navigation.
  - Match-safe controls: pressing `B`/`A` during live play never triggers pause accidentally; **Gamepad `Start`** and **Keyboard `Esc`** open the pause menu and skip goal celebrations.
- **📱 Contextual Touch Controls & Android Lite (`~97 MB` APK):**
  - Context-aware touch arc: automatically switches to the **4-button Attack/Pass layout** (`Pass`, `Through`, `Cross`, `Shoot` + `Sprint`) whenever you gain possession or take set pieces (including GK possession, goal kick, kickoff, throw-in, free kick, corner), and to Defense (`Sprint Press`, `Press`, `Slide`, `Switch`) out of possession. Auto-hides when a physical gamepad is connected.
  - **Android Lite (`arm64-v8a` & `armeabi-v7a`):** Streamlined Match + Online edition with non-blocking 60 FPS EGL VSync pacing, 720p GPU rendering, 1024px warm RAM texture caching, GPU vertex skinning, and camera-view frustum culling (`minSdk 21`, Android 5.0+).
- **🎨 Native `sokol_gfx` Backends + RmlUi 6.1 HUD & Browser Diagnostics:**
  - Native graphics per OS: **Direct3D 11** (Windows), **Metal** (macOS / iOS), **OpenGL ES 3.0 / WebGL 2** (Android / WebAssembly), and **OpenGL 3.3 Core** (Linux).
  - Shot-specific slow-motion & centered goal framing, woven 3D team-colored goal nets, English commentary & stadium chants, native max fullscreen defaults, live **FPS / CPU / GPU / RAM** HUD, WebAssembly SQLite `MEMORY` journal fix, and **`Debug / Sys`** diagnostics.

---

## 🎮 Kontroller / Controls

| Eylem / Action | Klavye / Keyboard | Gamepad (PES 2013 Tip 1) | Dokunmatik / Touch |
|---|---|---|---|
| Hareket / Move & Aim | Arrow Keys (`↑ ↓ ← →`) | Sol Analog / D-Pad | Sanal Analog / Virtual Stick |
| Kısa Pas / Baskı (`Short Pass / Press`) | **S** | **A** / ✕ | **PAS** / **BASKI** |
| Orta, Uzun Pas / Kayma (`Cross / Slide`) | **A** | **B** / ○ | **ORTA AÇ** / **KAY** |
| Ara Pas / Kaleci Çıkışı (`Through / GK Rush`) | **W** | **Y** / △ | **ARA PAS** / **KALECİ** |
| Şut / İkinci Baskı (`Shoot / Team Press`) | **D** | **X** / □ | **ŞUT** / **KOŞARAK BASKI** |
| Oyuncu Değiştir (`Switch Player`) | **Q** | **LB** / L1 | **AD. DEĞ** |
| Hızlı Koşu / Depar (`Sprint`) | **E** | **RB** / R1 | **KOŞU** |
| Plase / İnce Kontrol / Jockey | **C** *(Savunma: L2 / R2+A)* | **RT** / R2 / L2 | — |
| Plase Şut (`Finesse Shot`) | **C + D** | **RT + X** / **R2 + □** | Şut + Kaydır |
| Duraklat & Golü Geç (`Pause / Skip Goal`) | **Esc** | **Start** | **⏸** (Sağ Üst / Top Right) |

---

## 🧱 Çapraz Platform Mimarisi / Cross-Platform Architecture (`v0.8.47`)

| Platform | Yayın Paketleri (`v0.8.47` Releases / Pages) | `sokol_gfx` Backend | Ağ & P2P / Networking | Özellikler / Highlights |
|---|---|---|---|---|
| **Windows (`x64` / `x86` `/MT`)** | `win64-MT.zip`, `win32-x86-MT.zip` | **Direct3D 11** | `WinHTTP` + `libdatachannel` + WS + TURN | Statik CRT (`/MT`), kurulum gerektirmez |
| **Linux (`x64`)** | `linux-x64.tar.gz` | **OpenGL 3.3 Core** | `libcurl` + `libdatachannel` + WS + TURN | Wayland/X11 SDL3 |
| **macOS (`arm64`) / iOS (`arm64`)** | `macos-arm64.zip` *(iOS kaynak koddan)* | **Metal** | `NSURLSession` + `libdatachannel` (`MbedTLS`) | Apple Silicon Metal & Xcode iOS desteği |
| **Android Full & Lite (`arm64` / `armv7`)** | `android-arm64/armv7.apk`, `*-lite.apk` | **OpenGL ES 3.0** | JNI HTTPS + `libdatachannel` (`MbedTLS`) + WS + TURN | `minSdk 21`, çentik/20:9 HUD, 60 FPS VSync |
| **Android TV / Google TV** | `android-tv-google-tv.apk` | **OpenGL ES 3.0** | JNI HTTPS + `libdatachannel` (`MbedTLS`) + WS + TURN | `LEANBACK_LAUNCHER`, TV kumanda D-Pad (`arm64`+`armv7`+`x86_64`) |
| **WebAssembly (Browser / Pages)** | **[GitHub Pages](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)** + `web-wasm.zip` | **WebGL 2** | `emscripten_fetch` + JS `RTCDataChannel` + WS + TURN | BasisLZ `.ktx2`, tembel HTTP `audio/`, `Debug / Sys` |

---

## 🛠️ Kaynak Koddan Derleme / Building from Source

```bash
git clone https://github.com/said19605353gemini-cell/League-Soccer-PES2013.git
cd League-Soccer-PES2013
```

### Windows (MSVC 2022 Static `/MT`, Direct3D 11)
```powershell
cmake -S . -B build-win-mt `
  -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static `
  -DGAMEPLAYFOOTBALL_STATIC_CRT=ON `
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON `
  -DGAMEPLAYFOOTBALL_USE_RMLUI=ON `
  -DGAMEPLAYFOOTBALL_USE_WEBRTC=ON `
  -DGAMEPLAYFOOTBALL_USE_CURL=OFF
cmake --build build-win-mt --config Release --target gameplayfootball --parallel 4
```

### WebAssembly (Emscripten + BasisLZ `.ktx2`)
```bash
python3 tools/stage_web_assets.py --out build-wasm/web_assets --lazy-audio-out build-wasm/web_lazy_audio
emcmake cmake -S . -B build-wasm -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DGAMEPLAYFOOTBALL_USE_RMLUI=ON \
  -DGAMEPLAYFOOTBALL_WEB_ASSETS_DIR="$PWD/build-wasm/web_assets"
cmake --build build-wasm --target gameplayfootball
```

### Android (`phone`, `lite`, `tv` — `minSdk 21`, NDK `27.2.12479018`)
```bash
cd android
./gradlew :app:assemblePhoneRelease   # Full (arm64-v8a / armeabi-v7a)
./gradlew :app:assembleLiteRelease    # Lite (-DGAMEPLAYFOOTBALL_ANDROID_LITE=ON)
./gradlew :app:assembleTvRelease      # Android TV / Google TV
```

### Linux (`x64`) & macOS (`arm64`)
```bash
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DGAMEPLAYFOOTBALL_USE_SOKOL_GFX=ON -DGAMEPLAYFOOTBALL_USE_WEBRTC=ON \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build-rel --target gameplayfootball
```

---

## 📄 Teşekkürler & Lisans / Acknowledgements & License
- **[Bastiaan Konings Schuiling](http://www.properlydecent.com/)** — Original author of GameplayFootball.
- **[Google Brain / Google Research Football](https://github.com/google-research/football)** — Upstream RL physics & engine work.
- **[awest813/League-Soccer](https://github.com/awest813/League-Soccer)** — CMake, career/league systems, and Google Test suites.
- Licensed under the **[Apache License 2.0](LICENSE)**.
