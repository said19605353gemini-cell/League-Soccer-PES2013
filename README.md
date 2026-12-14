# ⚽ League-Soccer — PES 2013 Edition (`v0.8.1`)

[![Deploy Playable Web Site](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/pages.yml/badge.svg)](https://github.com/said19605353gemini-cell.github.io/League-Soccer-PES2013/actions/workflows/pages.yml)
[![Cross-Platform Release Builds](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml/badge.svg)](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/actions/workflows/release.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue)](CMakeLists.txt)
[![CMake](https://img.shields.io/badge/CMake-3.14%2B-blue)](CMakeLists.txt)
[![License](https://img.shields.io/badge/License-Apache--2.0-blue)](LICENSE)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20D3D11%20%7C%20Android%20Phone%20%7C%20Android%20TV%20%7C%20WebGL2-success)](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)

> ### 🌐 Siteden Hemen Oyna / Play Live in Browser
>
> | Mod / Mode | Bağlantı / Link | Açıklama / Description |
> |---|---|---|
> | **🎮 3D WebAssembly (Tarayıcıdan Oyna)** | **[▶️ Hemen Oyna / Play 3D Now](https://said19605353gemini-cell.github.io/League-Soccer-PES2013/)** | Hafifletilmiş BasisLZ `.ktx2` paket (~54 MiB) + maç anında indirilen spiker/tezahürat sesleri (`WebGL2` + `WebRTC` Cross-Play) |
> | **📦 İndirilebilir Sürümler (`v0.8.1`)** | **[GitHub Releases](https://github.com/said19605353gemini-cell/League-Soccer-PES2013/releases)** | Android Telefon (`arm64` `.apk`), Android TV / Google TV (`arm64` + `armeabi-v7a` Leanback `.apk`), WebAssembly paketi (Yerel PC: Windows `/MT` `D3D11`) |

---

## 🇹🇷 Türkçe Yenilikler ve Özellikler (`v0.8.1`)

**League-Soccer (PES 2013 Edition)**, [GameplayFootball](https://github.com/BazkieBumpercar/GameplayFootball) ve [Google Research Football](https://github.com/google-research/football) tabanı üzerine sıfırdan modernize edilmiş, **tamamen açık kaynaklı**, çapraz platform (Yerel Windows PC + GitHub Actions: Android Telefon, Android TV / Google TV, WebAssembly) 3D futbol oyunudur.

### `v0.8.1` Düzeltmeleri ve Hedef Platformlar
- **🛡️ Online Çift Maç Başlatma (`Duplicate key 'pitch gridGeomData'`) Çökmesi Giderildi:**
  - `StartMatch` aktif maç varken ikinci kez çağrıldığında önceki maçı temizleyerek güvenli yeniden başlatma sağlar.
  - `SplitGeometry` her sahne parçalama geçişinde benzersiz üretim anahtarı kullanarak kaynak çakışmasını kalıcı olarak önler.
  - `MatchOptionsPage`, `TeamSelectPage` ve maç içi `ControllerSelectPage` üzerinde tek seferlik fırlatma kilidi eklendi.
- **📺 Android TV & Google TV Desteği (`tv` Flavor + Leanback):**
  - TV başlatıcı (`LEANBACK_LAUNCHER`) ve 320×180 banner desteği, `touchscreen` zorunluluğunun kaldırılması (`required="false"`), kumanda `Back` / `Select` (`D-Pad Center`) tuş eşlemesi ve TV cihazlarda sanal dokunmatik butonların otomatik gizlenmesi (`!SDL_IsTV()`).
  - Hem `arm64-v8a` hem 32-bit Android TV kutuları için `armeabi-v7a` ikili derlemesi.
- **🎯 Hedefe Odaklı GitHub Actions Dağıtımı:**
  - **Yerel PC:** Windows Statik `/MT` + Direct3D 11 (`gameplayfootball.exe`).
  - **GitHub Actions:** Android Telefon (`.apk`), Android TV / Google TV (`.apk`) ve WebAssembly (`GitHub Pages` + Release `.zip`).

### `v0.8.0` Çekirdek Özellikler
- **🎙️ Sıfırdan 4 Dev Kulübe Özel İngilizce Spiker & Yorumcu İkilisi:** **Fenerbahçe, Real Madrid, FC Barcelona ve Galatasaray** kadrolarındaki 72 oyuncunun bireysel isim seslendirmeleri, gol anonsları, kulübe özel atmosfer replikleri ve yorumcu tepkileri sıfırdan üretildi (sadece İngilizce anlatım).
- **🥅 Gerçekçi Örgülü Takım Renkli Kale Ağları:** Düz beyaz yüzey yerine `discard` derinlik kesimli gerçekçi baklava/ip örgülü 3D ağ dokusu ve ev/deplasman takım renkli şeritler.
- **🎬 Şuta Özel Ağır Çekim & Kale Odaklı Kamera (30 FPS Limiti Yok):** Ağır çekim yalnızca kaleye yakın tehlikeli şutlarda ve şut kurtarışlarında tetiklenir; yapay `30 FPS` sınırı yoktur ve kamera kale + kaleci + topu merkeze alır. Uzun ara pas taşması ve orta saha debug çubuğu düzeltildi.
- **⚡ Yerel Direct3D 11 & Hafif Web Sürümü:** Windows'ta Direct3D 11 (`SOKOL_D3D11`), WebAssembly'de BasisLZ `.ktx2` + tembel HTTP ses yükleme.

---

## 🇬🇧 English Overview (`v0.8.1`)

**League-Soccer (PES 2013 Edition)** is an open-source C++20 3D football engine built with SDL3, `sokol_gfx`, `miniaudio`, SQLite3, WebRTC, and Emscripten WebAssembly — compiled locally on **Windows (`/MT`, Direct3D 11)** and via GitHub Actions for **Android Phone**, **Android TV / Google TV**, and **WebAssembly**.

### What's New in `v0.8.1` & Core `v0.8.0` Features
- **🛡️ Fixed Online Double `StartMatch` / `Duplicate key 'pitch gridGeomData'` Crash:** Added a one-shot launch guard in `MatchOptionsPage`, in-game guard in `ControllerSelectPage` / `TeamSelectPage`, active-match teardown guard in `GameTask`, and monotonic generation keys in `SplitGeometry`.
- **📺 Dedicated Android TV & Google TV Flavor (`tv`):** Added Leanback launcher category + `tv_banner` drawable, optional touchscreen/gamepad manifest declarations, TV remote `Back`/`Select` key mapping, automatic touch-overlay suppression via `SDL_IsTV()`, and dual `arm64-v8a` + `armeabi-v7a` TV packaging.
- **🎙️ Fresh English-Only Broadcast Commentary (4 Featured Clubs):** 72-player name/goal callouts and commentary for **Fenerbahçe, Real Madrid, FC Barcelona, and Galatasaray**.
- **🥅 Woven 3D Team-Colored Goal Nets, Shot-Only Slow-Mo & Centered Goal Framing:** Real perforated nets, uncapped smooth FPS during dangerous shot/save slow-mo, centered goal framing, tightened through-passes, and compact WebAssembly startup (~54 MiB BasisLZ `.ktx2` + lazy HTTP `audio/`).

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

## 🧱 Hedef Platform Mimarisi (`v0.8.1`)

| Platform | Üretim Yeri | `sokol_gfx` Backend | Ağ / P2P | Ses, Kontroller & Doku |
|---|---|---|---|---|
| **Windows (`x64` `/MT`)** | **Yerel PC** | **Direct3D 11** (`Hardware` + `WARP`) | `WinHTTP` + `libdatachannel` | `miniaudio` + `.ktx2` |
| **Android Telefon (`arm64-v8a`)** | **GitHub Actions** (`phone` flavor) | **OpenGL ES 3.0** | JNI HTTPS + `libdatachannel` (`MbedTLS`) | `miniaudio` + çentik/20:9 dokunmatik (kol takılınca gizlenir) |
| **Android TV / Google TV (`arm64-v8a` + `armeabi-v7a`)** | **GitHub Actions** (`tv` flavor) | **OpenGL ES 3.0** | JNI HTTPS + `libdatachannel` (`MbedTLS`) | `LEANBACK_LAUNCHER` + TV banner + kumanda D-Pad (`Back`/`Select`) |
| **WebAssembly (Browser / Pages)** | **GitHub Actions** | **WebGL 2** | `emscripten_fetch` + JS `RTCDataChannel` | **BasisLZ `.ktx2`** + **tembel HTTP ses** (`audio/`) |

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

### Android Telefon & Android TV / Google TV (`minSdk 24`, NDK r27)
```bash
cd android
./gradlew :app:assemblePhoneDebug   # Android Telefon (arm64-v8a)
./gradlew :app:assembleTvDebug      # Android TV / Google TV (arm64-v8a + armeabi-v7a, Leanback)
```

---

## 📄 Acknowledgements & License
- **[Bastiaan Konings Schuiling](http://www.properlydecent.com/)** — Original author of GameplayFootball.
- **[Google Brain / Google Research Football](https://github.com/google-research/football)** — Upstream RL physics & engine work.
- **[awest813/League-Soccer](https://github.com/awest813/League-Soccer)** — CMake, career/league systems, and Google Test suites.
- Licensed under the **[Apache License 2.0](LICENSE)**.
